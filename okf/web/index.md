---
id: web-index
type: convention
tags: [web, http, ui, index]
status: active
source_files: [src/web_server.h, src/web_server.c, src/web_ui.h]
---

# web ドメイン

閲覧モードで稼働する軽量 HTTP サーバの内部アーキテクチャ、REST/静的ファイル API 仕様、および Flash 内蔵 SPA Web UI の挙動を管理する。

## ドキュメント一覧

- [http-server-architecture.md](http-server-architecture.md) — 同時接続制御、状態機械、ゼロコピー/ストリーミング送信、タイムアウト
- [http-api-spec.md](http-api-spec.md) — 全 HTTP エンドポイント、クエリパラメータ、JSON スキーマ、エラー応答
- [web-ui-behavior.md](web-ui-behavior.md) — 自己完結 SPA、直列サムネイル読み込み、ライトボックス、RTC 時刻合わせ UI
