---
id: led-status-patterns
type: convention
tags: [system, led, diagnostics]
status: active
source_files: [src/main.c, src/app_config.h]
---

# 状態表示 LED パターン

状態表示 LED は `STATUS_LED_GPIO`（既定値 `2`）で選択される。

- `STATUS_LED_GPIO >= 0`（既定）の場合、外付け GPIO を `led_init()` で出力ピンとして初期化し（初期状態として消灯レベルを先に出力してから出力方向に設定）、`gpio_put()` で制御する。極性は `STATUS_LED_ACTIVE_LOW`（既定値 `0`、High 点灯）で指定する。
- `STATUS_LED_GPIO < 0`（例: `-1`）の場合、Pico W 内蔵 LED（`CYW43_WL_GPIO_LED_PIN`）を使用し、`cyw43_arch_init_with_country()` が `0` を返した場合のみ `g_led_available = true` となり制御される。

## 状態別パターン

| 状態 | 点滅 / 点灯仕様 | 定数・実装詳細 |
| :--- | :--- | :--- |
| 起動完了合図 | 1 回点灯（200 ms） | `STARTUP_BLINK_MS = 200` |
| 撮影・SD 保存中 | 連続点灯（`take_photo()` 中） | `set_led(true)` 〜 `set_led(false)` |
| 通常撮影待機中 | 消灯 | 撮影時以外は点灯しない |
| 閲覧モード（Wi-Fi 接続待機中） | 150 ms ごとに点灯/消灯トグル | `VIEWER_CONNECT_BLINK_MS = 150`（`viewer_abort_check()` 内） |
| 閲覧モード（STA 接続済み） | 1 秒ごとに 1 回短く点灯 | `ms % 1000 < 100`（`WIFI_STATE_STA_READY`） |
| 閲覧モード（SoftAP 稼働中） | 1.5 秒ごとに 2 回短く点灯 | `phase = ms % 1500` で `< 100` または `250..349`（`WIFI_STATE_AP_READY`） |
| 閲覧モード終了時 | 消灯 | `set_led(false)` |

## エラー点滅パターン (`led_error_pattern_t`)

`blink_error()` は指定回数だけ `ERROR_BLINK_MS`（`120` ms）点灯 + `120` ms 消灯を繰り返す。

| 列挙値 | 回数 | 発生契機 | リトライ挙動 |
| :--- | :--- | :--- | :--- |
| `LED_ERR_CAPTURE` | 2 回 | 撮影または SD 保存失敗 | `PHOTO_SAVE_ERR_CAMERA` が 3 回連続した場合はカメラ再初期化を試行 |
| `LED_ERR_SD_MOUNT` | 3 回 | 起動時 microSD マウント失敗 | `INIT_RETRY_DELAY_MS`（`5000` ms）後に再試行 |
| `LED_ERR_CAM_INIT` | 5 回 | カメラ初期化失敗 | `INIT_RETRY_DELAY_MS`（`5000` ms）後に再試行（モード変更で中断可能） |
