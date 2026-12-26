---
id: http-server-architecture
type: architecture-decision
tags: [web, http, tcp, lwip, streaming]
status: active
source_files: [src/web_server.c, src/web_server.h, src/app_config.h]
---

# 軽量 HTTP サーバアーキテクチャ

lwIP Raw API（`tcp_pcb`）上で直接動作する単一スレッド HTTP/1.1 サーバであり、すべての応答で `Connection: close` を返す 1 リクエスト 1 接続モデルを採用する。

## 接続プールとリソース制約

- 待受ポート: `WEB_SERVER_PORT = 80`（`SOF_REUSEADDR` 有効、`TCP_PRIO_MIN`）。
- 最大同時接続数: `WEB_MAX_CONNECTIONS = 4`（静的配列 `g_conns[4]`）。満杯時は新規接続を即座に `tcp_abort()` する。
- 1 接続あたり RAM 送信バッファ `HTTP_TX_BUF_SIZE = 3584` バイト、ファイル読み込みチャンク `WEB_FILE_CHUNK_SIZE = 2048` バイト。

## コネクション状態機械 (`http_conn_state_t`)

`HTTP_STATE_RECV_REQ` → （`HTTP_STATE_SEND_STATIC` | `HTTP_STATE_SEND_BUF` | `HTTP_STATE_SEND_FILE`） → `HTTP_STATE_CLOSING`

- **`HTTP_STATE_SEND_BUF`**: ヘッダおよび JSON / エラー応答を `tx_buf` から `TCP_WRITE_FLAG_COPY` で送信後にクローズ。
- **`HTTP_STATE_SEND_STATIC`**: ヘッダ送信後、Flash 上の不変データ `WEB_UI_HTML` を `tcp_write` フラグ `0u` でゼロコピー送信する。
- **`HTTP_STATE_SEND_FILE`**: ヘッダ送信後、microSD 上の FatFs ファイルから `WEB_FILE_CHUNK_SIZE`（2048 B）単位で読み出し、`tcp_sndbuf()` に収まる分ずつストリーミング送信する。

## リクエスト解析制約

- `feed_request_bytes()` は**先頭リクエスト行のみ**を最大 `HTTP_REQ_LINE_BUF_SIZE - 1`（`255`）バイトまでバッファリングする。超過時は `req_line_overflow = true` となり `400 Bad Request` を返す。
- ヘッダ終端（`\r\n\r\n` または `\n\n`）を検出した時点で `dispatch_request()` を実行する。HTTP ヘッダ内容およびリクエストボディは解析せず破棄される。

## タイムアウトと停止時クリーンアップ

- `tcp_poll()` 間隔は `HTTP_POLL_INTERVAL_2S = 4`（約 2 秒）。受信・送信進捗がないまま `HTTP_IDLE_TIMEOUT_TICKS = 5` 回（約 10 秒）経過すると `conn_abort()` で切断する。
- `web_server_stop()` はリスン PCB を閉じた後、使用中の全スロットに対して `conn_abort()` を実行し、開いている FatFs `FIL` ハンドルを確実に解放する。
