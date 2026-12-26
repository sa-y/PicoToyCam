---
id: http-api-spec
type: api-spec
tags: [web, http, rest-api, json]
status: active
source_files: [src/web_server.c, src/photo_storage.c, src/rtc_pcf8523.c]
---

# HTTP API 仕様

ベース URL: `http://<device-ip>/` または `http://<hostname>.local/`（ポート `80`）。すべての応答は `Connection: close` を付与する。

## エンドポイント一覧

### `GET /`, `GET /index.html`
- **応答**: `200 OK`, `Content-Type: text/html; charset=utf-8`
- **ボディ**: Flash 内蔵の `WEB_UI_HTML`。

### `GET /api/folders`
- **応答**: `200 OK`, `Content-Type: application/json`, `Cache-Control: no-store`
- **ボディ**: `{"folders":["20261223_02","20261223",...]}`（日付降順・パート降順）
- **制約**: 最大 `HTTP_MAX_FOLDERS_RESP`（`128`）件。JSON スクラッチバッファ（`2304` バイト）の上限を超えるエントリは末尾で切り捨てられる。SD 読み込み失敗時は `500 Internal Server Error`。

### `GET /api/folders/<folder>/photos`
- **クエリパラメータ**:
  - `offset`: 非負整数（既定 `0`）。不正値、または `1000000` を超える値の場合は `400 Bad Request`。
  - `limit`: 非負整数（既定 `20`、`1..32` にクランプ、`HTTP_MAX_PHOTOS_LIMIT = 32`）。不正値は `400 Bad Request`。
  - `order`: `"asc"` または `"desc"`（既定 `"desc"`）。
- **応答**: `200 OK`, `Content-Type: application/json`, `Cache-Control: no-store`
- **ボディ**:
  ```json
  {"folder":"20261223","total":42,"offset":0,"limit":12,"photos":[{"name":"IMG_0042.JPG","size":123456,"mtime":"2026-12-23 12:34:00"}]}
  ```
- **制約**: JSON スクラッチバッファは `3072` バイト。不正フォルダ名は `400`、存在しないフォルダは `404`。

### `GET /photos/<folder>/<filename>`
- **クエリパラメータ**: `download=1` を指定すると `Content-Disposition: attachment; filename="<filename>"` を付与する。
- **応答**: `200 OK`, `Content-Type: image/jpeg`, `Cache-Control: public, max-age=86400`
- **エラー**: `photo_storage_build_photo_path()` 検証失敗は `400`、ファイルが存在しない場合は `404`。

### `GET /api/rtc`
- **応答**: `200 OK`, `Content-Type: application/json`, `Cache-Control: no-store`
- **ボディ**:
  - 取得成功時: `{"available":true,"time":"YYYY-MM-DD HH:MM:SS"}`
  - 未検出 / 無効時: `{"available":false,"time":""}`

### `POST /api/rtc?time=<datetime>`
- **注意**: サーバはリクエストボディを読まないため、日時は **クエリパラメータ `time`** で渡す。
- **形式 (`parse_iso_datetime`)**: ちょうど `19` 文字の `YYYY-MM-DDTHH:MM:SS` または `YYYY-MM-DD HH:MM:SS`。`pcf8523_is_valid_time()` でうるう年を含む妥当性検証を実施する。
- **処理**: `pcf8523_set_time()` 成功後、`pcf8523_sync_aon_timer()` を呼び FatFs タイムスタンプ供給元も同期する。
- **応答**:
  - `200 OK`: `{"ok":true,"time":"YYYY-MM-DD HH:MM:SS"}`
  - `400 Bad Request`: `{"ok":false,"error":"Missing time parameter"}` または `{"ok":false,"error":"Invalid time"}`
  - `503 Service Unavailable`: `{"ok":false,"error":"RTC write failed"}`

## 共通エラー規則

- 未許可メソッド: `POST` は `/api/rtc` のみ許可。その他への `POST` および `GET`/`POST` 以外のメソッドは `405 Method Not Allowed`。
- リクエスト行欠落・書式不正・255 バイト超過: `400 Bad Request`。
- 一致しないルート: `404 Not Found`。
