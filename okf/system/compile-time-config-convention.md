---
id: compile-time-config-convention
type: convention
tags: [system, configuration, build]
status: active
source_files: [src/app_config.h, src/photo_storage.c]
---

# コンパイル時設定規約

ハードウェアピン配置、カメラ設定、ファイル保存規則、スイッチ・シャッター定数、Wi-Fi 既定値は `src/app_config.h` に一元管理される。

## `#ifndef` 上書き規約

カスタマイズ対象として想定されるマクロは `#ifndef` で保護されており、コンパイラオプション（`-D...`）によるビルド時の上書きが可能である。

| カテゴリ | 主な上書き可能マクロ | 既定値 |
| :--- | :--- | :--- |
| カメラ共通 | `CAM_DEFAULT_RESOLUTION`, `CAM_DEFAULT_JPEG_QUALITY` | `OV5642_RES_1600x1200`, `0x04u` |
| タイマー撮影 | `CAM_TIMER_RESOLUTION`, `CAM_TIMER_JPEG_QUALITY` | `CAM_DEFAULT_*` を継承 |
| 通常撮影 | `CAM_SHUTTER_RESOLUTION`, `CAM_SHUTTER_JPEG_QUALITY` | `OV5642_RES_2592x1944`, `0x08u` |
| フォルダ上限 | `PHOTO_MAX_FILES_PER_DIR` | `1000u` |
| モード・スイッチ | `APP_DEFAULT_MODE`, `MODE_SWITCH_TYPE`, `MODE_SWITCH_GPIO`, `MODE_SHUTTER_SWITCH_GPIO` | `APP_MODE_CAPTURE`, `MODE_SWITCH_LEVEL`, `15`, `21` |
| シャッター | `SHUTTER_GPIO`, `SHUTTER_SERIAL_KEY` | `20`, `'p'` |
| 状態表示 LED | `STATUS_LED_GPIO`, `STATUS_LED_ACTIVE_LOW` | `2`（`-1` で内蔵 LED）, `0` |
| Wi-Fi 既定値 | `WIFI_COUNTRY_CODE`, `WIFI_STA_SSID`, `WIFI_STA_PASSWORD`, `WIFI_STA_CONNECT_TIMEOUT_MS`, `WIFI_AP_SSID`, `WIFI_AP_PASSWORD`, `WIFI_HOSTNAME` | `CYW43_COUNTRY_JAPAN`, `""`, `""`, `15000`, `"PicoToyCam"`, `"picotoycam"`, `"picotoycam"` |

固定ハードウェア配線（SPI0/I2C0/SPI1/I2C1 ピン番号・アドレス・ボーレート）や内部プロトコル定数（`WEB_SERVER_PORT=80`, `WEB_MAX_CONNECTIONS=4`, `WEB_FILE_CHUNK_SIZE=2048` など）は `#ifndef` なしで直接定義されている。

## コンパイル時検証制約

`src/photo_storage.c` は `_Static_assert` により以下をビルド時に強制する。

- `PHOTO_MAX_FILES_PER_DIR` は `1u` 以上かつ `PHOTO_MAX_INDEX`（`9999u`）以下であること。
- `PHOTO_MAX_DIR_PARTS` は `1u` 以上かつ `99u` 以下であること。
