#pragma once

// Wi-Fi + Web UI (エフェクト調整ページとREST API) を提供する。
// setup() で initControlServer() を1回、loop() で handleControlServer() を毎回呼ぶ。
void initControlServer();
void handleControlServer();
