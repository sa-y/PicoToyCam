---
id: camera-fifo-jpeg-streaming
type: domain-rule
tags: [capture, ov5642, jpeg, fifo, streaming]
status: active
source_files: [src/cam_ov5642.c, src/cam_ov5642.h]
---

# FIFO キャプチャと JPEG ストリーミング抽出

RP2040 の RAM を節約するため、ArduChip FIFO 内の画像データを一括保持せず、`4096` バイト（`FIFO_CHUNK_SIZE`）単位で読み出してコールバックへ逐次書き出す。

## 撮影トリガと完了待機

1. `ARDUCHIP_FIFO`（`0x04`）へ `FIFO_CLEAR_MASK`（`0x01`）を書き込んで完了フラグをクリアする。
2. `ARDUCHIP_FIFO` へ `FIFO_START_MASK`（`0x02`）を書き込んで 1 フレーム撮影を開始する。
3. `ARDUCHIP_TRIG`（`0x41`）の `CAP_DONE_MASK`（`0x08`）を `CAPTURE_POLL_INTERVAL_MS`（`5` ms）間隔で監視し、`CAPTURE_TIMEOUT_MS`（`5000` ms）超過時は FIFO をクリアして `ARDUCAM_CAPTURE_ERR_TIMEOUT` を返す。

## FIFO サイズガード

`FIFO_SIZE1..3`（`0x42..0x44`）から 23 bit カウンタ（マスク `0x07FFFFF`）を読み出す。Arducam Mini 5MP Plus の内蔵 FIFO 容量を 512 KB として扱うため、`length == 0 || length >= OV5642_MAX_FIFO_SIZE`（`0x7FFFFu` = 524,287 バイト）の場合は破損・オーバーフローと判定し、FIFO をクリアしたうえで `ARDUCAM_CAPTURE_ERR_FIFO` を返す。

## SOI..EOI ストリーミング抽出 (`jpeg_stream_filter_t`)

`BURST_FIFO_READ`（`0x3C`）コマンド送出後、`FIFO_CHUNK_SIZE` バイト単位で SPI による連続リードを行い、以下を適用する。

- **SOI 以前を破棄**: `0xFF 0xD8`（`JPEG_MARKER_PREFIX` + `JPEG_MARKER_SOI`）を検出するまでのゴミバイトは `write_cb` へ渡さない。
- **EOI で終了**: `0xFF 0xD9`（`JPEG_MARKER_PREFIX` + `JPEG_MARKER_EOI`）を検出した時点で出力を打ち切り、以後の FIFO 読み出しも停止する。
- **チャンク境界またぎ対応**: `prev_byte` と `has_prev_byte` で直前の状態を保持し、`0xFF` が直前チャンク末尾、`0xD8` または `0xD9` が現チャンク先頭（`i == 0`）に来るケースにも対応する（SOI 検出時は先頭の `0xFF` を単独で書き出してから続行する）。

## 終了処理とステータス (`arducam_capture_status_t`)

読み出し終了・エラーにかかわらず最後に必ず `ARDUCHIP_FIFO` をクリアする。`write_cb == NULL` の場合は開始前に `ARDUCAM_CAPTURE_ERR_WRITE` を返す。

| ステータス | 意味 |
| :--- | :--- |
| `ARDUCAM_CAPTURE_OK` | SOI・EOI ともに検出し全バイト書き出し完了 |
| `ARDUCAM_CAPTURE_ERR_TIMEOUT` | 5000 ms 以内に `CAP_DONE_MASK` が立たなかった |
| `ARDUCAM_CAPTURE_ERR_FIFO` | FIFO 長が `0` または `>= 0x7FFFFu` |
| `ARDUCAM_CAPTURE_ERR_JPEG_INVALID` | 読み出し完了後に SOI または EOI が未検出 |
| `ARDUCAM_CAPTURE_ERR_WRITE` | `write_cb` が `NULL`、または `write_cb` が `false` を返却 |
