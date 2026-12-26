---
id: operation-modes-and-transitions
type: domain-rule
tags: [system, state-machine, modes]
status: active
source_files: [src/main.c, src/mode_switch.h, src/app_config.h]
---

# 動作モードと状態遷移

## 動作モード定義

`app_mode_t` は `src/app_config.h` のモード定数をそのまま値として持つ 3 値列挙型である。既定モードは `APP_DEFAULT_MODE`（既定値 `APP_MODE_CAPTURE`）。

| 列挙値 | 定数 / 数値 | 名称 | 責務 |
| :--- | :--- | :--- | :--- |
| `APP_MODE_VAL_CAPTURE` | `APP_MODE_CAPTURE` (`0`) | `"CAPTURE"` | タイマー撮影モード（毎分 `:00` 秒に `CAM_TIMER_*` 設定で自動撮影） |
| `APP_MODE_VAL_SHUTTER` | `APP_MODE_SHUTTER` (`1`) | `"SHUTTER"` | 通常撮影モード（シャッターボタンまたはシリアルキーで `CAM_SHUTTER_*` 単写） |
| `APP_MODE_VAL_VIEWER` | `APP_MODE_VIEWER` (`2`) | `"VIEWER"` | 閲覧モード（撮影停止、ハイブリッド Wi-Fi + HTTP サーバ稼働） |

## 起動シーケンス

1. `stdio_init_all()` の後、`USB_ENUM_DELAY_MS`（`1500` ms）待機して USB CDC の列挙（エニュメレーション）完了を待つ。
2. `cyw43_arch_init_with_country(WIFI_COUNTRY_CODE)` を実行して Wi-Fi を初期化する（失敗時は警告ログを出力。`STATUS_LED_GPIO < 0` の場合のみその結果を `g_led_available` に反映する）。続いて `led_init()` で外付け状態表示 LED GPIO（`STATUS_LED_GPIO >= 0` 時）を初期化し、`STARTUP_BLINK_MS`（`200` ms）の起動点滅を 1 回行う。
3. `mode_switch_init()` と `shutter_init()` で入力ピンを初期化する。
4. `scheduler_init()` で PCF8523 RTC の検出・AON Timer 同期・初回日付取得を行う。
5. `photo_storage_mount()` が成功するまで、`LED_ERR_SD_MOUNT` 点滅と `INIT_RETRY_DELAY_MS`（`5000` ms）待機でリトライする。
6. `photo_storage_prepare_date()` で初回保存先フォルダ・連番をスキャンする。失敗しても起動は継続し、撮影時に再試行する。
7. フォールバックタイマーを `CAPTURE_INTERVAL_MS`（`60000` ms）でリセットし、メインループへ入る。

## モード遷移と開始・終了時の処理

- **`VIEWER` モード (`run_viewer_mode`)**:
  - 開始時に `wifi_manager_start(viewer_abort_check)` を実行し、成功したら `web_server_start()` で Web サーバを開始する。
  - ループ内は `wifi_manager_poll()`、`update_viewer_led()`、`mode_switch_poll()` を回し、`cyw43_arch_wait_for_work_until(5 ms)` で待機する。
  - 終了時は `web_server_stop()`、`wifi_manager_stop()`、LED 消灯を実行し、呼び出し元で `scheduler_resync()` と `photo_storage_state_init()` を実行する（Web UI での RTC 更新やファイル閲覧後の不整合防止）。
- **`SHUTTER` モード (`run_shutter_mode`)**:
  - 開始時に `ensure_camera_ready(APP_MODE_VAL_SHUTTER, &cam_ready)` でカメラ設定を切り替え、`shutter_flush()` と `serial_input_flush_shutter()` で準備前の入力を破棄する。
  - 撮影完了後も毎回 `shutter_flush()` と `serial_input_flush_shutter()` を呼び、撮影中の入力を破棄する。
  - 終了時は `scheduler_resync()` を実行し、タイマー撮影復帰直後の意図しない即時撮影を防ぐ。
- **`CAPTURE` モード（メインループ既定経路）**:
  - `ensure_camera_ready(cur, &cam_ready)` で `CAM_TIMER_*` 設定を保証してから `scheduler_wait_next_shot()` で待機し、撮影する。
- **リトライ中のモード変更応答性**:
  - `ensure_camera_ready()` でのカメラ初期化失敗時は `INIT_RETRY_DELAY_MS`（`5000` ms）待機するが、`sleep_ms_check_mode()` が `MODE_POLL_STEP_MS`（`50` ms）刻みで `mode_switch_poll()` を監視するため、モード変更時に即座に中断して遷移できる。
