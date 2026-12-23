---
id: wifi-config-file-format
type: data-model
tags: [network, wifi, config, sd]
status: active
source_files: [src/wifi_manager.c, src/app_config.h]
---

# Wi-Fi 設定ファイル仕様 (`/wifi.cfg`)

## ファイル配置と構文

- 配置パス: `WIFI_CONFIG_PATH`（`"/wifi.cfg"`、microSD ルート直下）。存在しない場合は `app_config.h` の既定値のみで動作する。
- 行バッファ長: `WIFI_CFG_LINE_MAX = 160`（実効最大 159 文字）。
- 形式: `key=value`。キーおよび値の前後の空白文字（`isspace`）はトリムされる。
- 空行、先頭が `#` のコメント行、`=` を含まない行は無視される。未知のキーも無視される。

## サポートキー一覧

| キー | 格納バッファ長（実効最大文字数） | 既定値（`app_config.h`） | 空値の扱い・制約 |
| :--- | :--- | :--- | :--- |
| `ssid` | `WIFI_SSID_MAX_LEN = 33`（32） | `WIFI_STA_SSID` (`""`) | 上書き許容。空なら STA 接続をスキップし SoftAP 直行 |
| `password` | `WIFI_PASS_MAX_LEN = 65`（64） | `WIFI_STA_PASSWORD` (`""`) | 上書き許容。空なら STA は `CYW43_AUTH_OPEN` |
| `ap_ssid` | `WIFI_SSID_MAX_LEN = 33`（32） | `WIFI_AP_SSID` (`"PicoToyCam"`) | 空値は無視し既定値を維持 |
| `ap_password` | `WIFI_PASS_MAX_LEN = 65`（64） | `WIFI_AP_PASSWORD` (`"picotoycam"`) | 空値はオープン AP。`1〜7` 文字は起動時に既定値へフォールバック |
| `hostname` | `WIFI_HOST_MAX_LEN = 33`（32） | `WIFI_HOSTNAME` (`"picotoycam"`) | 空値は無視し既定値を維持。mDNS は `<hostname>.local` |
