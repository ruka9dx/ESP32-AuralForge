#include "DisplayUI.h"

#include <LiquidCrystal_I2C.h>
#include <Wire.h>
#include <stdio.h>
#include <string.h>

#include "App.h"
#include "config.h"

LiquidCrystal_I2C lcd(LCD_I2C_ADDR, LCD_COLS, LCD_ROWS);

namespace {

constexpr size_t UTF8_TITLE_MAX_BYTES = 128;

// --- 曲名 (Bluetoothタスクから受け取り、loop側で表示) ---
portMUX_TYPE titleMux = portMUX_INITIALIZER_UNLOCKED;
char pending_title[65];
volatile bool title_pending = false;
char pending_title_utf8[UTF8_TITLE_MAX_BYTES + 1];
bool title_utf8_pending = false;

char title[65] = "";
bool title_valid = false;
char title_utf8[UTF8_TITLE_MAX_BYTES + 1] = "";
int scroll_off = 0;
int scroll_dir = 1;
uint32_t scroll_last_step = 0;
uint32_t scroll_wait_until = 0;
char last_top[LCD_COLS + 1];

size_t completeUtf8Length(const uint8_t *text, size_t max_length) {
  if (text == nullptr) return 0;

  size_t length = 0;
  while (length < max_length && text[length] != 0) length++;
  if (length == 0) return 0;

  size_t lead_index = length - 1;
  while (lead_index > 0 && (text[lead_index] & 0xC0) == 0x80) lead_index--;

  uint8_t lead = text[lead_index];
  size_t sequence_length = 1;
  if ((lead & 0xE0) == 0xC0)
    sequence_length = 2;
  else if ((lead & 0xF0) == 0xE0)
    sequence_length = 3;
  else if ((lead & 0xF8) == 0xF0)
    sequence_length = 4;

  return length - lead_index < sequence_length ? lead_index : length;
}

}  // namespace

void initDisplay() {
  lcd.init();
  Wire.setClock(400000);  // LCD更新でエンコーダ読み取りが遅れないよう高速化
  lcd.backlight();
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("System Booting..");
}

void clearScreen() {
  lcd.clear();
  memset(last_top, ' ', LCD_COLS);
  last_top[LCD_COLS] = 0;
}

void resetTitle() {
  portENTER_CRITICAL(&titleMux);
  title[0] = 0;
  title_utf8[0] = 0;
  pending_title[0] = 0;
  pending_title_utf8[0] = 0;
  title_pending = false;
  title_utf8_pending = false;
  portEXIT_CRITICAL(&titleMux);

  title_valid = false;
  scroll_off = 0;
  scroll_dir = 1;
  scroll_wait_until = millis() + SCROLL_PAUSE_MS;
  scroll_last_step = millis();
}

void copyCurrentTitle(char *out, size_t out_size) {
  if (out_size == 0) return;
  portENTER_CRITICAL(&titleMux);
  strncpy(out, title, out_size - 1);
  out[out_size - 1] = 0;
  portEXIT_CRITICAL(&titleMux);
}

void copyCurrentTitleUtf8(char *out, size_t out_size) {
  if (out_size == 0) return;
  portENTER_CRITICAL(&titleMux);
  strncpy(out, title_utf8, out_size - 1);
  out[out_size - 1] = 0;
  portEXIT_CRITICAL(&titleMux);
}

void queueTitle(const char *ascii_title) {
  portENTER_CRITICAL(&titleMux);
  strncpy(pending_title, ascii_title, sizeof(pending_title) - 1);
  pending_title[sizeof(pending_title) - 1] = 0;
  title_pending = true;
  portEXIT_CRITICAL(&titleMux);
}

void queueTitleUtf8(const uint8_t *utf8_title) {
  portENTER_CRITICAL(&titleMux);
  size_t length = completeUtf8Length(utf8_title, UTF8_TITLE_MAX_BYTES);
  if (length > 0) memcpy(pending_title_utf8, utf8_title, length);
  pending_title_utf8[length] = 0;
  title_utf8_pending = true;
  portEXIT_CRITICAL(&titleMux);
}

// 下段: エフェクト名(左) + 強度%(右, 小数1桁)
void updateDisplay() {
  char line[LCD_COLS + 1];
  int amt = multiEffect.amount();
  int mode = multiEffect.mode();
  if (mode == FX_REVERB) {
    const char *parameter =
        multiEffect.isReverbDecaySelected() ? "REV DECAY" : "REV MIX";
    snprintf(line, sizeof(line), "%-10s%3d.%d%%", parameter, amt / 10,
             amt % 10);
  } else {
    snprintf(line, sizeof(line), "%-10s%3d.%d%%", MODE_NAMES[mode], amt / 10,
             amt % 10);
  }
  size_t line_length = strlen(line);
  while (line_length < LCD_COLS) line[line_length++] = ' ';
  line[LCD_COLS] = 0;
  lcd.setCursor(0, 1);
  lcd.print(line);

  Serial.printf("Effect: %s | %s: %d.%d%%\n", MODE_NAMES[mode],
                mode == FX_REVERB
                    ? (multiEffect.isReverbDecaySelected() ? "Decay" : "Mix")
                    : "Intensity",
                amt / 10, amt % 10);
}

// 上段: 曲名を左右にバウンススクロール (変化があった時だけ書き込む)
void updateTopLine(bool bluetooth_connected) {
  uint32_t now = millis();

  // 新しい曲名が届いていたら取り込む
  bool title_updated = false;
  portENTER_CRITICAL(&titleMux);
  if (title_pending) {
    strncpy(title, pending_title, sizeof(title) - 1);
    title[sizeof(title) - 1] = 0;
    title_pending = false;
    title_updated = true;
  }
  if (title_utf8_pending) {
    strncpy(title_utf8, pending_title_utf8, sizeof(title_utf8) - 1);
    title_utf8[sizeof(title_utf8) - 1] = 0;
    title_utf8_pending = false;
  }
  portEXIT_CRITICAL(&titleMux);

  if (title_updated) {
    title_valid = title[0] != 0;
    scroll_off = 0;
    scroll_dir = 1;
    scroll_last_step = now;
    scroll_wait_until = now + SCROLL_PAUSE_MS;
  }

  const char *text;
  if (multiEffect.isMultiMode())
    text = "MULTI EFFECT ON";
  else if (!bluetooth_connected)
    text = "Waiting BT...";
  else if (!title_valid)
    text = "BT Connected";
  else
    text = title;

  int len = strlen(text);

  if (len > LCD_COLS) {
    int max_off = len - LCD_COLS;
    if ((int32_t)(now - scroll_wait_until) >= 0 && now - scroll_last_step >= SCROLL_STEP_MS) {
      scroll_last_step = now;
      scroll_off += scroll_dir;
      if (scroll_off >= max_off) {
        scroll_off = max_off;
        scroll_dir = -1;
        scroll_wait_until = now + SCROLL_PAUSE_MS;
      } else if (scroll_off <= 0) {
        scroll_off = 0;
        scroll_dir = 1;
        scroll_wait_until = now + SCROLL_PAUSE_MS;
      }
    }
  } else {
    scroll_off = 0;
  }

  char win[LCD_COLS + 1];
  for (int i = 0; i < LCD_COLS; i++) {
    int p = scroll_off + i;
    win[i] = (p < len) ? text[p] : ' ';
  }
  win[LCD_COLS] = 0;

  if (memcmp(win, last_top, LCD_COLS) != 0) {
    lcd.setCursor(0, 0);
    lcd.print(win);
    memcpy(last_top, win, LCD_COLS + 1);
  }
}
