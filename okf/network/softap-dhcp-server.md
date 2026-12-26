---
id: softap-dhcp-server
type: architecture-decision
tags: [network, dhcp, softap, udp]
status: active
source_files: [src/dhcp_server.c, src/dhcp_server.h]
---

# SoftAP 用簡易 DHCP サーバ

## 設計判断: Option 3 (Router) / Option 6 (DNS) の意図的省略

応答パケットでは **Option 3（Default Gateway / Router）と Option 6（DNS Server）を意図的に送信しない**。これにより、スマートフォン OS（iOS / Android）が SoftAP をインターネット経路と誤認することを防ぎ、`192.168.4.0/24` へのローカル通信をセルラー回線へ逃がさず Wi-Fi 上に留める。

## プロトコル対応範囲

- UDP ポート `67`（`DHCP_SERVER_PORT`）で待ち受け、`cyw43_state.netif[CYW43_ITF_AP]` 上で UDP ポート `68`（`DHCP_CLIENT_PORT`）宛ブロードキャスト応答を送出する。
- 最小パケット長 `DHCP_MIN_SIZE = 240`、`op == DHCP_BOOTREQUEST (1)`、`hlen == 6`、マジッククッキー `99.130.83.99` を検証する。
- 対応メッセージタイプ: `DHCPDISCOVER` → `DHCPOFFER`、`DHCPREQUEST` → `DHCPACK` / `DHCPNAK` のみ。応答最小長は `DHCP_MIN_REPLY_LEN = 300` バイト。
- 付与オプション: `Msg Type (53)`, `Server ID (54)`、および NAK 以外のとき `Lease Time (51)` と `Subnet Mask (1)`。

## IP プール・リース管理

- プール範囲: AP の `/24` サブネット内、`DHCPS_BASE_IP = 16` から `DHCPS_MAX_IP = 8` 個（例: `192.168.4.16`〜`192.168.4.23`）。
- リース期間: `DHCPS_LEASE_TIME_SEC = 86400` 秒（24 時間）。期限は起動からの経過時間（分単位、`uint16_t`）で保持し、符号付き差分 `(int16_t)(expiry - now_min) <= 0` を用いることで、カウンタのラップアラウンド（桁あふれ）が発生しても安全に期限切れを判定する。
- `Option 50 (Requested IP)` がプール範囲内かつ空き/期限切れであれば優先的に割り当てる。`DHCPREQUEST` で要求 IP が割当 IP と不一致の場合は `DHCPNAK` を返す。
