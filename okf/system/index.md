---
id: system-index
type: convention
tags: [system, index]
status: active
source_files: [src/main.c, src/app_config.h, src/sd_hw_config.c]
---

# system ドメイン

システム全体のハードウェア構成、起動シーケンス、動作モード遷移、LED 診断表示、およびコンパイル時設定規約を管理する。

## ドキュメント一覧

- [hardware-pinout-and-buses.md](hardware-pinout-and-buses.md) — GPIO ピン配置、SPI/I2C バス分離の設計判断、ハードウェア共有制約
- [operation-modes-and-transitions.md](operation-modes-and-transitions.md) — 3 動作モードの責務、起動シーケンス、モード遷移ルール
- [led-status-patterns.md](led-status-patterns.md) — 状態表示 LED（外付け GPIO / 内蔵 LED 切替）による状態・エラー点滅パターン仕様
- [compile-time-config-convention.md](compile-time-config-convention.md) — `app_config.h` 集約規約、`#ifndef` 上書き、`_Static_assert` 制約
