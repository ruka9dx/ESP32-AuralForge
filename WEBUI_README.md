# AuralForge Web UI プロトタイプ

ESP32 自身が Wi-Fi でコントロール用 Web ページを配信し、Windows / iPhone の
ブラウザからエフェクトを調整できるようにする追加モジュール。
USB データ接続は不要なので、外部電源で駆動している場合でも操作できる。

ベース: GitHub `ruka9dx/ESP32-AuralForge` (2026-12-03 時点) のコピーに
追加・変更を入れたもの。ビルド確認済みかどうかは納品メッセージ参照。

## 追加・変更ファイル

| ファイル | 内容 |
| --- | --- |
| `firmware/include/ControlServer.h` / `firmware/src/ControlServer.cpp` | 新規。Wi-Fi 管理、HTTP サーバー、REST API、プリセット (NVS) |
| `firmware/include/WebUI.h` | 新規。単一 HTML のコントロールページ (PROGMEM 埋め込み、外部リソースなし) |
| `firmware/include/config.h` | Wi-Fi 設定ブロックを追加 |
| `firmware/include/MultiEffectStream.h` / `firmware/src/MultiEffectStream.cpp` | Web UI 用の明示的な getter / setter を追加 (既存動作は不変) |
| `firmware/include/App.h` / `firmware/src/main.cpp` | `setVolumeAbsolute()` 追加、`initControlServer()` / `handleControlServer()` の呼び出しを追加 |
| `firmware/include/DisplayUI.h` / `firmware/src/DisplayUI.cpp` | `copyCurrentTitle()` を追加 (状態表示用) |

platformio.ini は2点だけ変更:
- `lib_deps` にコア付属ライブラリ (WiFi / Networking / WebServer / ESPmDNS /
  Preferences) を明示追加。外部からの新規インストールはなし
- `build_flags` に Networking の include パスを1行追加。Arduino-ESP32 4.x の
  WiFi は Network.h に依存するが、library.properties に depends 宣言がなく
  LDF が WiFi 自体のコンパイルへパスを通さないための回避策

## 使い方

1. Wi-Fi のパスワード類を設定する
   - `firmware/include/wifi_secrets.h.example` を `wifi_secrets.h` という
     名前でコピーし、自宅 Wi-Fi の SSID / パスワードと AP パスワードを書く
   - `wifi_secrets.h` は .gitignore で除外され **GitHub には上がらない**。
     このリポジトリは公開なので、config.h など管理対象ファイルに
     パスワードを直接書いて push すると誰でも見られてしまう
2. いつも通りビルド・書き込みする (`pio run --target upload`)
3. スマホ / PC を接続する
   - STA: 同じ Wi-Fi 上から `http://auralforge.local` (だめなら ESP32 の STA 側 IP)
   - AP: Wi-Fi 一覧から `AuralForge` に接続し `http://192.168.4.1`
     (iPhone はこのとき「インターネットなし」と表示されるが、そのまま使える)
4. ページが開けば、エフェクト選択・強度・音量・再生操作・プリセットが触れる。
   本体ボタン / エンコーダの操作も 1 秒ごとの状態取得でページへ反映される

## 接続形態

- AP は常時起動 (WIFI_AP_STA)。STA の設定がある場合は自宅 Wi-Fi にも参加し、
  切断時は 30 秒ごとに再接続を試みる。AP 経路は常時使えるため、
  学校など STA がない環境でもそのまま使える
- A2DP との共存のため `WiFi.setSleep(false)` で Wi-Fi 省電力を切っている

## REST API

| メソッド / パス | 動作 |
| --- | --- |
| `GET /` | Web UI ページ |
| `GET /api/state` | 状態を JSON で返す (BT接続、曲名、音量、モード、全パラメーター、プリセット有無、Wi-Fi) |
| `POST /api/mode?m=N` | 単体: エフェクト切替 / マルチ: 調整対象の切替 |
| `POST /api/set?target=std\|filter\|revmix\|revdecay&v=0..1000` | 単体モード側の各値を直接設定 |
| `POST /api/set?target=multi&m=N&v=0..1000` | マルチモードの各エフェクト量を設定 |
| `POST /api/multi?on=0\|1` | マルチモード切替 |
| `POST /api/reset?scope=current\|all` | 現在の設定 / 全設定のリセット (本体操作と同じ意味) |
| `POST /api/volume?v=0..127` | 音量を直接設定 (NVS へも保存、本体と同じ) |
| `POST /api/transport?cmd=playpause\|next\|prev` | AVRCP 操作 |
| `POST /api/preset/save?slot=0..3` | 現在の全設定を NVS へ保存 |
| `POST /api/preset/load?slot=0..3` | プリセットを適用 |
| `POST /api/preset/delete?slot=0..3` | プリセットを削除 |

すべての POST は適用後の状態 JSON を返す。

## 注意点・既知の制限

- **認証なし**。同じ Wi-Fi / AP に入れる人は誰でも操作できる。
  AP パスワードの変更は必須。学校で使う場合は特に
- **パスワードは `wifi_secrets.h` にだけ書く**。リポジトリが公開のため、
  config.h 等に書いて push すると漏れる。万一 push してしまったら、
  履歴にも残るのでパスワード自体を変更すること
- **A2DP + Wi-Fi 同時使用の影響は実機で要検証**。制御通信は軽いが、
  環境によっては音声に影響が出る可能性がある。まず短時間で試すこと
- HTTP サーバーはコア付属の同期型 WebServer。loop() 内で処理するため、
  リクエスト処理中はボタン走査が一瞬止まる (通常は数 ms 程度)
- 曲名は本体のメタデータ処理と同じく ASCII 化されたものが表示される
- プリセット名は付けられない (Preset 1〜4 の固定)。名前対応は今後の課題
