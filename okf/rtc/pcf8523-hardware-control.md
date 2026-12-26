---
id: pcf8523-hardware-control
type: architecture-decision
tags: [rtc, pcf8523, i2c, aon-timer]
status: active
source_files: [src/rtc_pcf8523.c, src/rtc_pcf8523.h, src/app_config.h]
---

# PCF8523 ハードウェア制御と AON Timer 同期

## I2C 通信設定

`i2c0`（SDA=GP4, SCL=GP5, 内部プルアップ有効）を使用し、スレーブアドレス `0x68`（`PCF8523_I2C_ADDR`）、ボーレート `100` kHz、タイムアウト `PCF8523_I2C_TIMEOUT_US`（`10000` us）で通信する。

## 初期化シーケンス (`pcf8523_init`)

1. `Control_1`（`0x00`）を読み出し、`STOP`（bit5）または `12_24`（bit3）が立っていればクリアし、24 時間モードで計時が動作中であることを保証する。
2. `Control_3`（`0x02`）の上位 3 bit（`PM[2:0]`, マスク `0xE0`）を `000` に設定し、標準バッテリー切替モードを有効化する。
3. `Seconds`（`0x03`）の `OS`（bit7: Oscillator Stop）フラグを確認する。立っている場合は `*clock_integrity_lost = true` を設定して時刻未初期化の可能性を通知し、フラグをクリアして書き戻す。

## アトミック時刻設定 (`pcf8523_set_time`)

1. `wday` を自動計算して `pcf8523_is_valid_time()` で検証する。
2. `Control_1` に `STOP` ビットを立て（同時に `12_24` ビットをクリア）て計時を一時停止する。
3. `0x03` から 7 バイト連続でカレンダーレジスタを一括書き込みする（`Seconds` の `OS` ビットは `0`）。
4. `pcf8523_enable_battery_switchover()` でバッテリー切替モードを再確認する。
5. **書き込みの成否にかかわらず** `STOP` ビットを解除して計時を再開する。

## RP2040 Always-On Timer 同期 (`pcf8523_sync_aon_timer`)

FatFs のファイルタイムスタンプ供給元として RP2040 内蔵 Always-On Timer を利用するため、有効な `pcf8523_time_t` を `struct tm`（`tm_mon = month - 1`, `tm_year = year - 1900`, `tm_isdst = 0`）へ変換する。`aon_timer_is_running()` が `true` なら `aon_timer_set_time_calendar()`、`false` なら `aon_timer_start_calendar()` を呼ぶ。
