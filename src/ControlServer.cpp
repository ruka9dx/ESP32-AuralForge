#include "ControlServer.h"

#include <ESPmDNS.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>
#include <stdio.h>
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
uint32_t last_sta_retry = 0;

constexpr int PRESET_SLOTS = 4;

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

void sendState() {
  char title_raw[65];
  copyCurrentTitle(title_raw, sizeof(title_raw));
  char title[160];
  jsonEscape(title_raw, title, sizeof(title));

  bool sta_connected = WiFi.status() == WL_CONNECTED;
  IPAddress ip = sta_connected ? WiFi.localIP() : WiFi.softAPIP();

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

  char body[1024];
  snprintf(body, sizeof(body),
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
           multi_amounts, presets, sta_connected ? "AP+STA" : "AP",
           ip.toString().c_str());
  server.send(200, "application/json", body);
}

int argInt(const char *name, int fallback) {
  if (!server.hasArg(name)) return fallback;
  return server.arg(name).toInt();
}

void handleSet() {
  String target = server.arg("target");
  int v = argInt("v", 0);
  if (target == "std") {
    multiEffect.setStdAmount(v);
  } else if (target == "filter") {
    multiEffect.setFilterAmount(v);
  } else if (target == "revmix") {
    multiEffect.setReverbMixAmount(v);
  } else if (target == "revdecay") {
    multiEffect.setReverbDecayAmount(v);
  } else if (target == "multi") {
    multiEffect.setMultiAmount(argInt("m", FX_OFF), v);
  }
  updateDisplay();
  sendState();
}

void handleMode() {
  int m = argInt("m", FX_OFF);
  if (multiEffect.isMultiMode()) {
    multiEffect.setMultiSelectedEffect(m);
  } else {
    multiEffect.setMode(m);
  }
  updateDisplay();
  sendState();
}

void handleMulti() {
  multiEffect.setMultiMode(argInt("on", 0) != 0);
  updateDisplay();
  sendState();
}

void handleReset() {
  String scope = server.arg("scope");
  if (scope == "all") {
    if (multiEffect.isMultiMode())
      multiEffect.resetMultiAmounts();
    else
      multiEffect.resetAmounts();
  } else {
    multiEffect.resetAmount();
  }
  updateDisplay();
  sendState();
}

void handleVolume() {
  setVolumeAbsolute(argInt("v", 0));
  sendState();
}

void handleTransport() {
  String cmd = server.arg("cmd");
  if (cmd == "playpause")
    togglePlayPause();
  else if (cmd == "next")
    skipTrack(true);
  else if (cmd == "prev")
    skipTrack(false);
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

void handlePresetSave() {
  int slot = argInt("slot", -1);
  if (slot < 0 || slot >= PRESET_SLOTS) {
    sendState();
    return;
  }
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
  if (prefs.begin("auralforge", false)) {
    char key[16];
    snprintf(key, sizeof(key), "preset%d", slot);
    prefs.putBytes(key, &data, sizeof(data));
    prefs.end();
    Serial.printf("[WebUI] Preset %d saved\n", slot + 1);
  }
  sendState();
}

void handlePresetLoad() {
  int slot = argInt("slot", -1);
  PresetData data;
  if (slot >= 0 && slot < PRESET_SLOTS && loadPreset(slot, data)) {
    multiEffect.setStdAmount(data.std_amount);
    multiEffect.setFilterAmount(data.filter_amount);
    multiEffect.setReverbMixAmount(data.rev_mix);
    multiEffect.setReverbDecayAmount(data.rev_decay);
    for (int m = 0; m < MODE_COUNT; m++)
      multiEffect.setMultiAmount(m, data.multi_amounts[m]);
    multiEffect.setMode(data.mode);
    multiEffect.setMultiMode(data.multi != 0);
    updateDisplay();
    Serial.printf("[WebUI] Preset %d loaded\n", slot + 1);
  }
  sendState();
}

void handlePresetDelete() {
  int slot = argInt("slot", -1);
  if (slot >= 0 && slot < PRESET_SLOTS) {
    Preferences prefs;
    if (prefs.begin("auralforge", false)) {
      char key[16];
      snprintf(key, sizeof(key), "preset%d", slot);
      prefs.remove(key);
      prefs.end();
    }
  }
  sendState();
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

}  // namespace

void initControlServer() {
  bool use_sta = WIFI_STA_SSID[0] != '\0';
  WiFi.mode(use_sta ? WIFI_AP_STA : WIFI_AP);
  if (!WiFi.softAP(WIFI_AP_SSID, WIFI_AP_PASSWORD)) {
    Serial.println("[WebUI] softAP FAILED (Wi-Fi driver not started?)");
  }
  WiFi.setSleep(false);  // A2DP との共存のため省電力を切る
  if (use_sta) {
    WiFi.begin(WIFI_STA_SSID, WIFI_STA_PASSWORD);
    Serial.printf("[WebUI] STA: connecting to %s ...\n", WIFI_STA_SSID);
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

void handleControlServer() {
  if (!server_started) return;
  server.handleClient();

  // STA が切れていたら定期的に再接続を試みる (AP は常時使える)
  if (WIFI_STA_SSID[0] != '\0' && WiFi.status() != WL_CONNECTED) {
    uint32_t now = millis();
    if (now - last_sta_retry >= 30000) {
      last_sta_retry = now;
      WiFi.reconnect();
    }
  }
}
