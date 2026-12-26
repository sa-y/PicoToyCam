---
id: network-index
type: convention
tags: [network, wifi, dhcp, lwip, index]
status: active
source_files: [src/wifi_manager.h, src/dhcp_server.h, src/lwipopts.h]
---

# network ドメイン

ハイブリッド Wi-Fi（STA 接続 → SoftAP フォールバック）の状態遷移、`/wifi.cfg` 設定ファイル仕様、SoftAP 用簡易 DHCP サーバ、および lwIP スタック設定を管理する。

## ドキュメント一覧

- [hybrid-wifi-connection-flow.md](hybrid-wifi-connection-flow.md) — `wifi_state_t` 状態遷移、STA 接続・中断、SoftAP フォールバック、mDNS 登録
- [wifi-config-file-format.md](wifi-config-file-format.md) — `/wifi.cfg` の構文、キー制約、空文字列・不正長時の既定値フォールバック
- [softap-dhcp-server.md](softap-dhcp-server.md) — UDP 67/68 簡易 DHCP サーバ、IP プール、Option 3/6 省略の設計判断
- [lwip-stack-configuration.md](lwip-stack-configuration.md) — `NO_SYS=1` 単一スレッド構成、メモリ・TCP チューニング、mDNS 有効化
