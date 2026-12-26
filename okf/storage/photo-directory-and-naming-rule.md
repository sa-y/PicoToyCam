---
id: photo-directory-and-naming-rule
type: domain-rule
tags: [storage, dcim, naming, security]
status: active
source_files: [src/photo_storage.c, src/photo_storage.h, src/app_config.h]
---

# 写真ディレクトリ構造・命名規則と検証

## パス構造

写真は microSD ルート以下の次のパスに保存される。

- パート 1: `/DCIM/<YYYYMMDD>/IMG_<NNNN>.JPG`
- パート 2〜99: `/DCIM/<YYYYMMDD>_<PP>/IMG_<NNNN>.JPG`（`PP` は `02`〜`99` の 2 桁ゼロ埋め）

定数: `PHOTO_DCIM_DIR = "DCIM"`, `PHOTO_PREFIX = "IMG_"`, `PHOTO_INDEX_DIGITS = 4u`, `PHOTO_EXT = ".JPG"`, `PHOTO_MAX_INDEX = 9999u`。

## 日付不明時フォールバック

`date == NULL`、`date->valid == false`、または条件（`year <= 9999`、`month` が `1..12`、`day` が `1..31`）のいずれかを満たさない場合は、`PHOTO_FALLBACK_DATE_DIR`（`"00000000"`）を使用する。

## フォルダ分割（ロールオーバー）

- 1 フォルダあたりの上限枚数は `PHOTO_MAX_FILES_PER_DIR`（既定 `1000u`、`_Static_assert` により `1..9999`）。
- 同一日付の最新パートで `max_idx >= PHOTO_MAX_FILES_PER_DIR` になった場合、次のパート（`YYYYMMDD_02` .. `YYYYMMDD_99`）へ連番 `1` から保存を継続する。
- 最大パート数 `PHOTO_MAX_DIR_PARTS`（`99u`）も上限に達した場合は `PHOTO_INDEX_FULL` / `PHOTO_SAVE_ERR_FULL` を返し、保存を中止する。

## 入力検証とディレクトリトラバーサル防止

Web サーバ等から渡されるパス要素は以下の厳格な検証を通過した場合のみ受け入れる。

- **`photo_storage_is_valid_folder_name(name)`**:
  - 長さ `8` の全数字（`YYYYMMDD`）、または長さ `11` の `YYYYMMDD_NN`（`NN` は `02`〜`PHOTO_MAX_DIR_PARTS`）のみ許可する。
- **`photo_storage_is_valid_photo_name(name)`**:
  - `parse_photo_index()` を用い、大文字・小文字を区別せず、ちょうど `12` 文字（`IMG_NNNN.JPG`、番号 `1..9999`）のもののみ許可する。
- **`photo_storage_build_photo_path(folder, filename, out_path, size)`**:
  - 両検証に合格した場合のみ `/DCIM/<folder>/<filename>` を生成する。`..` や `/` を含む不正入力はすべて拒否される。
