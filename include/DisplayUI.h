#pragma once

#include <Arduino.h>

// --- LCD 表示 ---
void initDisplay();  // LCD初期化 + 起動メッセージ
void clearScreen();  // 画面消去 + 上段キャッシュ初期化
void resetTitle();   // 曲名状態をリセット
void queueTitle(const char *ascii_title);  // BTタスクから曲名を渡す
void copyCurrentTitle(char *out, size_t out_size);  // 現在の曲名をコピー (Web UI用)
void updateTopLine(bool bluetooth_connected);  // 上段: 曲名スクロール
void updateDisplay();  // 下段: エフェクト名 + 強度 / ReverbのMIX・DECAY
