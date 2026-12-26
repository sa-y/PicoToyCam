---
id: photo-storage-data-models
type: data-model
tags: [storage, data-model, fatfs]
status: active
source_files: [src/photo_storage.h, src/photo_storage.c]
---

# 写真ストレージデータモデル

## 構造体定義

### `photo_date_t`
| フィールド | 型 | 説明 |
| :--- | :--- | :--- |
| `year` | `uint16_t` | 西暦年 |
| `month` | `uint8_t` | 月（`1..12`） |
| `day` | `uint8_t` | 日（`1..31`） |
| `valid` | `bool` | RTC から有効な日付を取得できたか |

### `photo_storage_state_t`
| フィールド | 型 | 説明 |
| :--- | :--- | :--- |
| `date` | `photo_date_t` | 現在管理中の日付 |
| `dir_part` | `uint32_t` | フォルダパート番号（`1` → `YYYYMMDD`, `2..99` → `YYYYMMDD_02..`） |
| `photo_index` | `uint32_t` | 次回保存する連番（`1..PHOTO_MAX_FILES_PER_DIR`） |
| `initialized` | `bool` | スキャン済みで有効な状態か |

### 一覧取得モデル
- `photo_folder_info_t`: `char name[PHOTO_FOLDER_NAME_MAX]`（`16` バイト）
- `photo_file_info_t`: `uint16_t index`, `uint32_t size`, `uint16_t fdate`, `uint16_t ftime`

## 結果列挙型

- `photo_index_result_t`: `PHOTO_INDEX_OK`, `PHOTO_INDEX_FULL`, `PHOTO_INDEX_IO_ERROR`
- `photo_save_result_t`: `PHOTO_SAVE_OK`, `PHOTO_SAVE_ERR_STORAGE`, `PHOTO_SAVE_ERR_CAMERA`, `PHOTO_SAVE_ERR_FULL`

## FAT 日時フォーマット変換

`photo_storage_format_fat_datetime()` は FatFs の `fdate` / `ftime` ビットフィールドを `"YYYY-MM-DD HH:MM:SS"` 形式へ変換する。

- `year = ((fdate >> 9) & 0x7F) + 1980`
- `month = (fdate >> 5) & 0x0F`, `day = fdate & 0x1F`
- `hour = (ftime >> 11) & 0x1F`, `min = (ftime >> 5) & 0x3F`, `sec = (ftime & 0x1F) * 2`（FAT 仕様の 2 秒分解能）
- `fdate == 0` または各フィールドが有効範囲（`month`: 1..12, `day`: 1..31, `hour`: 0..23, `min`: 0..59, `sec`: 0..59）外の場合は空文字列を返す。
