---
id: hybrid-wifi-connection-flow
type: domain-rule
tags: [network, wifi, sta, softap, mdns]
status: active
source_files: [src/wifi_manager.c, src/wifi_manager.h, src/app_config.h]
---

# ハイブリッド Wi-Fi 接続フロー

## 状態定義 (`wifi_state_t`)

`WIFI_STATE_OFF` → `WIFI_STATE_CONNECTING` → `WIFI_STATE_STA_READY` / `WIFI_STATE_AP_READY` / `WIFI_STATE_ERROR` → `WIFI_STATE_OFF`

## 起動フロー (`wifi_manager_start`)

1. `wifi_manager_stop()` で既存の接続やリソースを確実に解放し、`load_wifi_config()` で `/wifi.cfg`（未設定項目は `app_config.h` 既定値）を読み込む。
2. **STA 接続試行 (`try_connect_sta`)**:
   - `g_cfg.sta_ssid` が空文字列ならスキップし、直ちに SoftAP へ進む。
   - `g_cfg.sta_pass` が空でなければ `CYW43_AUTH_WPA2_AES_PSK`、空なら `CYW43_AUTH_OPEN` で `cyw43_arch_wifi_connect_async()` を開始する。
   - `WIFI_STA_CONNECT_TIMEOUT_MS`（`15000` ms）まで `WIFI_POLL_STEP_MS`（`10` ms）間隔で `cyw43_arch_poll()` を呼ぶ。
   - 各周期で `abort_cb()` を評価し、`true`（モード切替等）なら即座に STA を無効化して `WIFI_STATE_OFF` に戻る。
   - `CYW43_LINK_UP` となり、ゼロ以外の IPv4 アドレスを取得すると `WIFI_STATE_STA_READY` へ遷移し、ホスト名と mDNS を登録する。
   - `CYW43_LINK_FAIL` / `CYW43_LINK_NONET` / `CYW43_LINK_BADAUTH` 検出時はタイムアウトを待たず即失敗とする。
3. **SoftAP フォールバック (`start_softap`)**:
   - `abort_cb()` による中断でなければ SoftAP を起動する。
   - `ap_pass` が `8` 文字以上なら `CYW43_AUTH_WPA2_AES_PSK`、空文字列なら `CYW43_AUTH_OPEN`（パスワード `NULL`）を使用する。
   - `1〜7` 文字の場合は警告ログを出して既定値 `WIFI_AP_PASSWORD`（`"picotoycam"`）へ差し替える。
   - `dhcp_server_init()` に失敗した場合は SoftAP を無効化して `WIFI_STATE_ERROR` を返す。成功すれば `WIFI_STATE_AP_READY` となり mDNS を登録する。

## mDNS サービス登録

`start_mdns()` は初回のみ `mdns_resp_init()` を実行し、アクティブな `netif` に `<hostname>.local` と `_http._tcp` サービス（名前 `"PicoToyCam"`, ポート `WEB_SERVER_PORT = 80`）を登録する。

## 停止フロー (`wifi_manager_stop`)

1. `stop_mdns()` で netif 登録を解除する。
2. DHCP サーバが稼働中なら `dhcp_server_deinit()` を呼ぶ。
3. STA / AP インタフェースが有効なら無効化する。
4. `cyw43_arch_poll()` と `sleep_ms(10)` を `5` 回繰り返してドライバ状態をフラッシュし、`WIFI_STATE_OFF` へ戻す。
