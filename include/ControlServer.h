#pragma once

// Wi-Fi + Web UI (エフェクト調整ページとREST API) を提供する。
void initControlServer();
void handleControlServer();

// USBシリアルの改行区切りコマンドを処理する。
void handleSerialControl();
