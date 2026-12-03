#include "ControlServer.h"

#include <ESPmDNS.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "App.h"
#include "DisplayUI.h"
#include "WebUI.h"
#include "config.h"

// Wi-Fi は AP を常時起動し、設定があれば STA (既存のWi-Fiへの参加) も併用する。
// - 自宅など: STA 経由 (http://auralforge.local または STA 側 IP)
// - 学校・屋外など: AP 経由 (SSID: WIFI_AP_SSID / http://192.168.4.1)
// どちらの経路でも同じ Web UI が使える。

namespace {

WebServer server(80);
bool server_started = false;
bool server_initialization_pending = false;

constexpr int PRESET_SLOTS = 4;
constexpr size_t SERIAL_COMMAND_BUFFER_SIZE = 128;
char serial_command_buffer[SERIAL_COMMAND_BUFFER_SIZE];
size_t serial_command_length = 0;
bool serial_command_overflow = false;

struct PresetData {
  uint8_t used;
  uint8_t mode;
  uint8_t multi;
  uint8_t reserved;
  int16_t std_amount;
  int16_t filter_amount;
  int16_t rev_mix;
  int16_t rev_decay;
  int16_t multi_amounts[MODE_COUNT];
};

bool presetExists(int slot) {
  Preferences prefs;
  if (!prefs.begin("auralforge", true)) return false;
  char key[16];
  snprintf(key, sizeof(key), "preset%d", slot);
  bool exists = prefs.isKey(key);
  prefs.end();
  return exists;
}

void jsonEscape(const char *in, char *out, size_t out_size) {
  size_t o = 0;
  for (const char *p = in; *p && o + 2 < out_size; p++) {
    if (*p == '"' || *p == '\\') {
      out[o++] = '\\';
      out[o++] = *p;
    } else if ((uint8_t)*p < 0x20) {
      out[o++] = '?';
    } else {
      out[o++] = *p;
    }
  }
  out[o] = 0;
}

void buildStateJson(char *body, size_t body_size) {
  char title_raw[129];
  copyCurrentTitleUtf8(title_raw, sizeof(title_raw));
  char title[sizeof(title_raw) * 2];
  jsonEscape(title_raw, title, sizeof(title));

  char multi_amounts[160];
  size_t o = 0;
  for (int m = 0; m < MODE_COUNT; m++) {
    o += snprintf(multi_amounts + o, sizeof(multi_amounts) - o, "%s%d",
                  m ? "," : "", multiEffect.multiAmount(m));
  }

  char presets[32];
  o = 0;
  for (int s = 0; s < PRESET_SLOTS; s++) {
    o += snprintf(presets + o, sizeof(presets) - o, "%s%s", s ? "," : "",
                  presetExists(s) ? "true" : "false");
  }

  snprintf(body, body_size,
           "{"
           "\"bt\":%s,\"playing\":%s,\"title\":\"%s\",\"volume\":%d,"
           "\"multi\":%s,\"multiAvailable\":%s,"
           "\"mode\":%d,\"selected\":%d,"
           "\"std\":%d,\"filter\":%d,\"revMix\":%d,\"revDecay\":%d,"
           "\"revDecaySel\":%s,"
           "\"multiAmounts\":[%s],\"presets\":[%s],"
           "\"wifiMode\":\"%s\",\"ip\":\"%s\""
           "}",
           a2dp_sink.is_connected() ? "true" : "false",
           a2dp_sink.get_audio_state() == ESP_A2D_AUDIO_STATE_STARTED
               ? "true"
               : "false",
           title, (int)a2dp_sink.get_volume(),
           multiEffect.isMultiMode() ? "true" : "false",
           multiEffect.isMultiModeAvailable() ? "true" : "false",
           multiEffect.rawMode(), multiEffect.multiSelectedEffect(),
           multiEffect.stdAmount(), multiEffect.filterAmount(),
           multiEffect.reverbMixAmount(), multiEffect.reverbDecayAmount(),
           multiEffect.isReverbDecaySelected() ? "true" : "false",
           multi_amounts, presets, "USB Serial", "");
}

void sendState() {
  char body[1024];
  buildStateJson(body, sizeof(body));
  server.send(200, "application/json", body);
}

int argInt(const char *name, int fallback) {
  if (!server.hasArg(name)) return fallback;
  return server.arg(name).toInt();
}

bool parseIntInRange(const char *text, int min_value, int max_value,
                     int &value) {
  if (text == nullptr || *text == 0) return false;
  char *end = nullptr;
  long parsed = strtol(text, &end, 10);
  if (*end != 0 || parsed < min_value || parsed > max_value) return false;
  value = (int)parsed;
  return true;
}

void applyMode(int mode) {
  if (multiEffect.isMultiMode()) {
    multiEffect.setMultiSelectedEffect(mode);
  } else {
    multiEffect.setMode(mode);
  }
  updateDisplay();
}

bool applySet(const char *target, int value, int effect = FX_OFF) {
  if (strcmp(target, "std") == 0) {
    multiEffect.setStdAmount(value);
  } else if (strcmp(target, "filter") == 0) {
    multiEffect.setFilterAmount(value);
  } else if (strcmp(target, "revmix") == 0) {
    multiEffect.setReverbMixAmount(value);
  } else if (strcmp(target, "revdecay") == 0) {
    multiEffect.setReverbDecayAmount(value);
  } else if (strcmp(target, "multi") == 0 && effect >= FX_OFF &&
             effect < MODE_COUNT) {
    multiEffect.setMultiAmount(effect, value);
  } else {
    return false;
  }
  updateDisplay();
  return true;
}

void applyMultiToggle(bool enabled) {
  multiEffect.setMultiMode(enabled);
  updateDisplay();
}

void applyVolume(int volume) { setVolumeAbsolute(volume); }

bool applyTransport(const char *command) {
  if (strcmp(command, "playpause") == 0) {
    togglePlayPause();
  } else if (strcmp(command, "play") == 0 ||
             strcmp(command, "pause") == 0) {
    if (!a2dp_sink.is_connected()) {
      Serial.println("Transport ignored: no Bluetooth device connected");
    } else if (!a2dp_sink.is_avrc_connected()) {
      Serial.println("Transport unavailable: AVRCP is not connected");
    } else if (strcmp(command, "play") == 0) {
      a2dp_sink.play();
    } else {
      a2dp_sink.pause();
    }
  } else if (strcmp(command, "next") == 0) {
    skipTrack(true);
  } else if (strcmp(command, "prev") == 0) {
    skipTrack(false);
  } else {
    return false;
  }
  return true;
}

void applyReset(bool all) {
  if (all) {
    if (multiEffect.isMultiMode())
      multiEffect.resetMultiAmounts();
    else
      multiEffect.resetAmounts();
  } else {
    multiEffect.resetAmount();
  }
  updateDisplay();
}

void handleSet() {
  String target = server.arg("target");
  applySet(target.c_str(), argInt("v", 0), argInt("m", FX_OFF));
  sendState();
}

void handleMode() {
  applyMode(argInt("m", FX_OFF));
  sendState();
}

void handleMulti() {
  applyMultiToggle(argInt("on", 0) != 0);
  sendState();
}

void handleReset() {
  String scope = server.arg("scope");
  applyReset(scope == "all");
  sendState();
}

void handleVolume() {
  applyVolume(argInt("v", 0));
  sendState();
}

void handleTransport() {
  String cmd = server.arg("cmd");
  applyTransport(cmd.c_str());
  sendState();
}

bool loadPreset(int slot, PresetData &data) {
  Preferences prefs;
  if (!prefs.begin("auralforge", true)) return false;
  char key[16];
  snprintf(key, sizeof(key), "preset%d", slot);
  size_t n = prefs.getBytes(key, &data, sizeof(data));
  prefs.end();
  return n == sizeof(data) && data.used;
}

bool applyPreset(const char *operation, int slot) {
  if (slot < 0 || slot >= PRESET_SLOTS) return false;

  char key[16];
  snprintf(key, sizeof(key), "preset%d", slot);
  if (strcmp(operation, "save") == 0) {
    PresetData data = {};
    data.used = 1;
    data.mode = (uint8_t)multiEffect.rawMode();
    data.multi = multiEffect.isMultiMode() ? 1 : 0;
    data.std_amount = (int16_t)multiEffect.stdAmount();
    data.filter_amount = (int16_t)multiEffect.filterAmount();
    data.rev_mix = (int16_t)multiEffect.reverbMixAmount();
    data.rev_decay = (int16_t)multiEffect.reverbDecayAmount();
    for (int m = 0; m < MODE_COUNT; m++)
      data.multi_amounts[m] = (int16_t)multiEffect.multiAmount(m);

    Preferences prefs;
    if (!prefs.begin("auralforge", false)) return false;
    size_t written = prefs.putBytes(key, &data, sizeof(data));
    prefs.end();
    if (written != sizeof(data)) {
      Serial.println("[Control] Failed to save preset");
      return false;
    }
    Serial.printf("[Control] Preset %d saved\n", slot + 1);
    return true;
  }

  if (strcmp(operation, "load") == 0) {
    PresetData data;
    if (!loadPreset(slot, data)) return false;
    multiEffect.setStdAmount(data.std_amount);
    multiEffect.setFilterAmount(data.filter_amount);
    multiEffect.setReverbMixAmount(data.rev_mix);
    multiEffect.setReverbDecayAmount(data.rev_decay);
    for (int m = 0; m < MODE_COUNT; m++)
      multiEffect.setMultiAmount(m, data.multi_amounts[m]);
    multiEffect.setMode(data.mode);
    multiEffect.setMultiMode(data.multi != 0);
    updateDisplay();
    Serial.printf("[Control] Preset %d loaded\n", slot + 1);
    return true;
  }

  if (strcmp(operation, "del") == 0) {
    Preferences prefs;
    if (!prefs.begin("auralforge", false)) return false;
    prefs.remove(key);
    prefs.end();
    return true;
  }

  return false;
}

void handlePresetSave() {
  applyPreset("save", argInt("slot", -1));
  sendState();
}

void handlePresetLoad() {
  applyPreset("load", argInt("slot", -1));
  sendState();
}

void handlePresetDelete() {
  applyPreset("del", argInt("slot", -1));
  sendState();
}

void sendSerialState() {
  char body[1024];
  buildStateJson(body, sizeof(body));
  Serial.println(body);
}

void processSerialCommand(char *line) {
  char *tokens[4];
  int token_count = 0;
  for (char *token = strtok(line, " \t"); token != nullptr;
       token = strtok(nullptr, " \t")) {
    if (token_count == 4) return;
    tokens[token_count++] = token;
  }
  if (token_count == 0) return;

  bool handled = false;
  int first_value = 0;
  int second_value = 0;

  if (token_count == 1 && strcmp(tokens[0], "state") == 0) {
    sendSerialState();
    return;
  }

  if (token_count == 2 && strcmp(tokens[0], "mode") == 0) {
    if (strcmp(tokens[1], "single") == 0) {
      applyMultiToggle(false);
      handled = true;
    } else if (strcmp(tokens[1], "multi") == 0) {
      applyMultiToggle(true);
      handled = true;
    }
  } else if (token_count == 2 && strcmp(tokens[0], "effect") == 0 &&
             parseIntInRange(tokens[1], FX_OFF, MODE_COUNT - 1, first_value)) {
    applyMode(first_value);
    handled = true;
  } else if (token_count == 3 && strcmp(tokens[0], "set") == 0 &&
             parseIntInRange(tokens[2], 0, AMOUNT_MAX, first_value)) {
    handled = applySet(tokens[1], first_value);
  } else if (token_count == 3 && strcmp(tokens[0], "mset") == 0 &&
             parseIntInRange(tokens[1], FX_OFF, MODE_COUNT - 1, first_value) &&
             parseIntInRange(tokens[2], 0, AMOUNT_MAX, second_value)) {
    handled = applySet("multi", second_value, first_value);
  } else if (token_count == 2 && strcmp(tokens[0], "vol") == 0 &&
             parseIntInRange(tokens[1], 0, 127, first_value)) {
    applyVolume(first_value);
    handled = true;
  } else if (token_count == 2 && strcmp(tokens[0], "transport") == 0) {
    handled = applyTransport(tokens[1]);
  } else if (token_count == 2 && strcmp(tokens[0], "reset") == 0) {
    if (strcmp(tokens[1], "cur") == 0) {
      applyReset(false);
      handled = true;
    } else if (strcmp(tokens[1], "all") == 0) {
      applyReset(true);
      handled = true;
    }
  } else if (token_count == 3 && strcmp(tokens[0], "preset") == 0 &&
             parseIntInRange(tokens[2], 0, PRESET_SLOTS - 1, first_value) &&
             (strcmp(tokens[1], "save") == 0 ||
              strcmp(tokens[1], "load") == 0 ||
              strcmp(tokens[1], "del") == 0)) {
    applyPreset(tokens[1], first_value);
    handled = true;
  }

  if (handled) sendSerialState();
}

void registerRoutes() {
  server.on("/", HTTP_GET, []() {
    server.send_P(200, "text/html", WEB_UI_HTML);
  });
  server.on("/api/state", HTTP_GET, sendState);
  server.on("/api/set", HTTP_POST, handleSet);
  server.on("/api/mode", HTTP_POST, handleMode);
  server.on("/api/multi", HTTP_POST, handleMulti);
  server.on("/api/reset", HTTP_POST, handleReset);
  server.on("/api/volume", HTTP_POST, handleVolume);
  server.on("/api/transport", HTTP_POST, handleTransport);
  server.on("/api/preset/save", HTTP_POST, handlePresetSave);
  server.on("/api/preset/load", HTTP_POST, handlePresetLoad);
  server.on("/api/preset/delete", HTTP_POST, handlePresetDelete);
  server.onNotFound([]() { server.send(404, "text/plain", "not found"); });
}

void startControlServer() {
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(WIFI_AP_SSID, WIFI_AP_PASSWORD);
  WiFi.setSleep(true);  // Bluetooth との共存に modem sleep が必要

  if (WIFI_STA_SSID[0] != '\0') {
    uint32_t started_at = millis();
    WiFi.begin(WIFI_STA_SSID, WIFI_STA_PASSWORD);
    while (WiFi.status() != WL_CONNECTED &&
           millis() - started_at < 10000) {
      delay(250);
    }

    if (WiFi.status() == WL_CONNECTED) {
      Serial.printf("[WebUI] STA connected: IP=%s\n",
                    WiFi.localIP().toString().c_str());
    } else {
      WiFi.disconnect();
      WiFi.mode(WIFI_AP);
      Serial.println("[WebUI] STA not found, AP-only mode");
    }
  } else {
    WiFi.mode(WIFI_AP);
    Serial.println("[WebUI] STA not found, AP-only mode");
  }

  Serial.printf("[WebUI] AP: SSID=%s IP=%s\n", WIFI_AP_SSID,
                WiFi.softAPIP().toString().c_str());

  if (MDNS.begin(WEBUI_HOSTNAME)) {
    MDNS.addService("http", "tcp", 80);
    Serial.printf("[WebUI] http://%s.local\n", WEBUI_HOSTNAME);
  }

  registerRoutes();
  server.begin();
  server_started = true;
}

}  // namespace

void initControlServer() { server_initialization_pending = true; }

void handleControlServer() {
  if (server_initialization_pending) {
    server_initialization_pending = false;
    startControlServer();
  }
  if (!server_started) return;
  server.handleClient();
}

void handleSerialControl() {
  while (Serial.available() > 0) {
    int input = Serial.read();
    if (input < 0 || input == '\r') continue;

    if (input == '\n') {
      if (!serial_command_overflow && serial_command_length > 0) {
        serial_command_buffer[serial_command_length] = 0;
        processSerialCommand(serial_command_buffer);
      }
      serial_command_length = 0;
      serial_command_overflow = false;
      continue;
    }

    if (serial_command_overflow) continue;
    if (serial_command_length + 1 < SERIAL_COMMAND_BUFFER_SIZE) {
      serial_command_buffer[serial_command_length++] = (char)input;
    } else {
      serial_command_length = 0;
      serial_command_overflow = true;
    }
  }
}
