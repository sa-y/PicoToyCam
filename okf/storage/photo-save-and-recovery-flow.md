---
id: photo-save-and-recovery-flow
type: domain-rule
tags: [storage, fatfs, sd, recovery, pagination]
status: active
source_files: [src/photo_storage.c, src/photo_storage.h, src/sd_hw_config.c]
---

# 写真保存・リカバリ・一覧取得フロー

## マウントとリマウント

- `photo_storage_mount()` は静的 `FATFS g_fs` に対し `f_mount(&g_fs, "", 1)`（即時マウント）を実行する。
- ストレージ系 I/O エラー発生時は `photo_storage_remount()` でアンマウント（`f_mount(NULL, "", 0)`）→ `SD_REMOUNT_DELAY_MS`（`50` ms）待機 → 再マウントを実施し、`state->initialized = false` にリセットして次回撮影時に再スキャンさせる。

## 次回保存番号の探索 (`photo_storage_prepare_date`)

1. `/DCIM` が存在しない（`FR_NO_PATH` / `FR_NO_FILE`）か、対象日付のフォルダが無い場合は `dir_part = 1, photo_index = 1` とする。
2. 対象日付に一致するフォルダ群から最大パート番号 `max_part` を求める。
3. `/DCIM/<date_base>[_<max_part>]` 内の正規写真ファイル（`parse_photo_index()` 合格）から最大連番 `max_idx` を求める。
4. `max_idx < PHOTO_MAX_FILES_PER_DIR` なら `dir_part = max_part, photo_index = max_idx + 1`。上限到達済みなら `max_part < PHOTO_MAX_DIR_PARTS` の範囲で `dir_part = max_part + 1, photo_index = 1` とする。

## 保存とロールバック (`photo_storage_save_capture`)

1. `state` が未初期化、日付が変化した、または `dir_part` / `photo_index` が範囲外なら `photo_storage_prepare_date()` を実行する。
2. `/DCIM` および日付ディレクトリを `ensure_directory()`（既存時は `f_stat()` で `AM_DIR` を確認）で確保する。
3. `f_open(&fil, filepath, FA_CREATE_NEW | FA_WRITE)` で新規作成する。`FR_EXIST` の場合は再スキャンして最大 1 回だけリトライする。
4. `arducam_ov5642_capture(fatfs_write_cb, &fil, &bytes_written)` でストリーミング書き込みし、完了後に `f_close(&fil)` を呼び出す。
5. **失敗時ロールバック**: `cap_status != ARDUCAM_CAPTURE_OK` または `f_close()` 失敗時は `f_unlink(filepath)` で不完全ファイルを削除する。書き込みまたはクローズ失敗時はリマウントして `PHOTO_SAVE_ERR_STORAGE`、それ以外の撮影失敗時は `PHOTO_SAVE_ERR_CAMERA` を返す。
6. 成功時は `photo_index` をインクリメントし、フォルダ上限到達時は次パートの `1` へ進める（最終パートも上限なら `initialized = false`）。

## 閲覧用一覧スキャンと制約

- スタック消費を抑えるため静的スキャンバッファを使用する: フォルダ一覧 `g_folder_scan_buf[PHOTO_MAX_FOLDERS_SCAN (256)]`、写真一覧 `g_photo_scan_buf[PHOTO_MAX_FILES_PER_DIR]`。
- `photo_storage_list_folders()` は有効フォルダ名を日付降順・同一日付内はパート降順（例: `20261223_02` が `20261223` より先）に `qsort()` でソートして返す。`/DCIM` 未作成時は空一覧で成功扱いとする。
- `photo_storage_list_photos()` はインデックス昇順または降順（`desc`）にソートし、`[offset, offset + limit)` の範囲だけを出力バッファへコピーし、`*out_total` にフォルダ内総枚数を返す。
