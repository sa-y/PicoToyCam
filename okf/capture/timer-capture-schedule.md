---
id: timer-capture-schedule
type: domain-rule
tags: [capture, scheduler, rtc, timer]
status: active
source_files: [src/main.c, src/app_config.h]
---

# タイマー撮影スケジュール

`capture_scheduler_t`（`rtc_ok`, `last_shot_min`, `next_fallback_shot`）により、`APP_MODE_VAL_CAPTURE` モードで毎分 `:00` 秒に撮影を実行する。

## 初期化 (`scheduler_init`)

- `pcf8523_init(&clock_integrity_lost)` が成功すれば `rtc_ok = true` とし、`pcf8523_read_time()` が成功すれば `pcf8523_sync_aon_timer()` を実行する。
- 初回起動時の秒が `0` でない場合は `last_shot_min = (int)t.min` に設定し、次の `:00` 秒まで待機させる。
- RTC 未検出時は `rtc_ok = false` とし、`CAPTURE_INTERVAL_MS`（`60000` ms）のフォールバックタイマーを使用する。

## 待機・発火条件 (`scheduler_wait_next_shot`)

### RTC 有効時 (`rtc_ok == true`)
- タイムアウト上限 `RTC_WAIT_TIMEOUT_MS`（`65000` ms）まで、`MODE_POLL_STEP_MS`（`50` ms）刻みで `mode_switch_poll()` を監視する。モードが `APP_MODE_VAL_CAPTURE` 以外になれば即座に `false` を返す。
- `RTC_POLL_INTERVAL_MS`（`200` ms）間隔で `pcf8523_read_time(&now)` を照会する。
- 発火条件: `(int)now.min != sched->last_shot_min && (now.sec == 0 || sched->last_shot_min != -1)`
  - 初回（`last_shot_min == -1`）は厳密に `now.sec == 0` を待つ。
  - 2 回目以降は分が変われば発火するため、処理遅延等で `:00` 秒を跨いでも撮影を取りこぼさない。
- 発火時は `last_shot_min` を更新し、`pcf8523_sync_aon_timer(&now)` を呼んで FatFs 用時刻を同期する。
- 65 秒以内に発火しない場合は警告ログを出し、現在時刻（取得できた場合）を返してフォールバック撮影を実行する。

### RTC 未検出時 (`rtc_ok == false`)
- `next_fallback_shot` に達するまで `MODE_POLL_STEP_MS`（`50` ms）刻みでモード切替を監視する。
- 到達時は `delayed_by_ms(next_fallback_shot, CAPTURE_INTERVAL_MS)` で次回時刻を進め、`out_date` は無効（`valid = false` → `/DCIM/00000000/`）のまま `true` を返す。

## 再同期ルール (`scheduler_resync`)

`VIEWER` または `SHUTTER` モードから復帰した際、`last_shot_min` を `-1` にリセットしてから RTC を読み直す。読み出し成功かつ `t.sec != 0` なら `last_shot_min = (int)t.min` とし、モード復帰直後の意図しない即時撮影を防ぐ。あわせて `next_fallback_shot` も現在時刻から `CAPTURE_INTERVAL_MS` 先へ再設定する。
