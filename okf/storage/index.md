---
id: storage-index
type: convention
tags: [storage, sd, fatfs, index]
status: active
source_files: [src/photo_storage.h, src/photo_storage.c, src/sd_hw_config.c]
---

# storage ドメイン

microSD カード（FatFs）上の DCIM フォルダ構造・命名規則・パス検証、データモデル、および保存・エラーリカバリ・一覧取得仕様を管理する。

## ドキュメント一覧

- [photo-directory-and-naming-rule.md](photo-directory-and-naming-rule.md) — パス構造、日付不明フォールバック、フォルダ分割、トラバーサル防止検証
- [photo-storage-data-models.md](photo-storage-data-models.md) — ストレージ状態・一覧・結果列挙型、FAT 日時フォーマット変換
- [photo-save-and-recovery-flow.md](photo-save-and-recovery-flow.md) — マウント/リマウント、連番探索、保存ロールバック、一覧ソート制約
