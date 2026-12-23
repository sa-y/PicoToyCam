---
id: capture-index
type: convention
tags: [capture, camera, index]
status: active
source_files: [src/cam_ov5642.h, src/cam_ov5642_regs.h, src/main.c]
---

# capture ドメイン

タイマー撮影スケジューリング、Arducam Mini 5MP Plus（OV5642）の設定・初期化シーケンス、および FIFO からの JPEG ストリーミング抽出仕様を管理する。

## ドキュメント一覧

- [timer-capture-schedule.md](timer-capture-schedule.md) — 毎分 `:00` 撮影スケジューラ、RTC 未検出フォールバック、再同期ルール
- [camera-ov5642-config-and-init.md](camera-ov5642-config-and-init.md) — 解像度・JPEG 品質設定、初期化シーケンス、再初期化ポリシー
- [camera-fifo-jpeg-streaming.md](camera-fifo-jpeg-streaming.md) — 単一フレーム撮影、512 KB FIFO ガード、SOI..EOI ストリーミング抽出
