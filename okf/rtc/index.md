---
id: rtc-index
type: convention
tags: [rtc, index]
status: active
source_files: [src/rtc_pcf8523.h, src/rtc_pcf8523.c]
---

# rtc ドメイン

PCF8523 リアルタイムクロックの日時データモデル、妥当性検証、I2C ハードウェア制御、および RP2040 Always-On Timer 同期仕様を管理する。

## ドキュメント一覧

- [rtc-time-model-and-validation.md](rtc-time-model-and-validation.md) — `pcf8523_time_t` 構造体、カレンダー検証ルール、曜日算出、BCD 変換
- [pcf8523-hardware-control.md](pcf8523-hardware-control.md) — I2C 通信設定、初期化・OS フラグ処理、アトミック書き込み、AON Timer 同期
