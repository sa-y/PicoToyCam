---
id: serial-console-commands
type: api-spec
tags: [input, serial, usb-cdc, cli]
status: active
source_files: [src/serial_input.c, src/serial_input.h, src/mode_switch.c, src/main.c, src/app_config.h]
---

# USB シリアルコンソールコマンド仕様

USB CDC 標準入力から `getchar_timeout_us(0)` による非ブロッキング読み出しを行い、モード切替および通常撮影トリガを受け付ける。

## コマンド一覧

| 入力文字 | 列挙値 / マクロ | 有効条件 | 動作 |
| :--- | :--- | :--- | :--- |
| `'m'` | `SERIAL_MODE_CMD_CYCLE` | 常時 | モードを順送り（`CAPTURE` → `SHUTTER` → `VIEWER` → `CAPTURE`） |
| `'c'` | `SERIAL_MODE_CMD_CAPTURE` | 常時 | `APP_MODE_VAL_CAPTURE` を直接指定 |
| `'s'` | `SERIAL_MODE_CMD_SHUTTER` | 常時 | `APP_MODE_VAL_SHUTTER` を直接指定 |
| `'v'` | `SERIAL_MODE_CMD_VIEWER` | 常時 | `APP_MODE_VAL_VIEWER` を直接指定 |
| `'p'` | `SHUTTER_SERIAL_KEY` | `SHUTTER` モード中 | 1 枚撮影をトリガ（クールダウン経過時のみ） |
| その他（`\r`, `\n` 含む） | — | — | 無視して破棄 |

## バッファリング・ドレイン制約

- `serial_input_poll()` は 1 回の呼び出しあたり最大 `SERIAL_INPUT_POLL_MAX_BYTES`（`64` バイト）を読み出す。
- モードコマンドは単一スロット `g_pending_mode_cmd` に保持され、複数届いた場合は最新のコマンドで上書きされる。
- `serial_input_take_mode_cmd()` は保持値を返すと同時に `SERIAL_MODE_CMD_NONE` にクリアする。

## シャッター連打抑止と競合回避

- `SHUTTER_SERIAL_KEY` は `shutter_cooldown_elapsed()` が `true` のときのみ `g_pending_shutter` が `true` にセットされる。
- `serial_input_take_shutter_cmd()` はフラグを消費し、クールダウン経過済みであれば新たに `SHUTTER_COOLDOWN_MS`（`300` ms）のクールダウンを開始して `true` を返す。
- `serial_input_flush_shutter()` は **先に `serial_input_poll()` で受信バイトをドレインしてから** `g_pending_shutter` を `false` にクリアし、クールダウンを再設定する。これにより、撮影中に送られたシャッター連打だけを破棄し、同時に送られたモード切替キー（`m`/`c`/`s`/`v`）は失わずに保持する。
