---
id: lwip-stack-configuration
type: architecture-decision
tags: [network, lwip, memory, mdns]
status: active
source_files: [src/lwipopts.h]
---

# lwIP スタック設定

RP2040 + CYW43439（`pico_cyw43_arch_lwip_poll`）向けに、低メモリ消費の完全単一スレッド Raw API 構成を採用している。

## 実行モデル

- `NO_SYS = 1`, `LWIP_SOCKET = 0`, `LWIP_NETCONN = 0`（RTOS / ソケット API 不使用）
- メインループから `cyw43_arch_poll()` / `cyw43_arch_wait_for_work_until()` で駆動する。

## メモリ・TCP チューニング

| マクロ | 値 | 意図 |
| :--- | :--- | :--- |
| `MEM_LIBC_MALLOC` / `MEM_ALIGNMENT` | `0` / `4` | lwIP 独自ヒープを 4 バイト境界で使用 |
| `MEM_SIZE` | `12288` | ヒープ上限 12 KB |
| `MEMP_NUM_TCP_PCB` / `MEMP_NUM_TCP_PCB_LISTEN` | `8` / `2` | 同時接続・待受 PCB 制限 |
| `MEMP_NUM_TCP_SEG` | `32` | 送信セグメントプール |
| `MEMP_NUM_UDP_PCB` | `6` | DHCP・mDNS・DNS 用 UDP PCB |
| `MEMP_NUM_ARP_QUEUE` / `PBUF_POOL_SIZE` | `10` / `24` | パケットバッファ上限 |
| `TCP_MSS` | `1460` | 標準 Ethernet MSS |
| `TCP_WND` / `TCP_SND_BUF` | `4 * TCP_MSS` | 各 5,840 B |
| `LWIP_NETIF_TX_SINGLE_PBUF` | `1` | CYW43 送信要件に合わせた単一 pbuf 化 |

## 有効プロトコルと mDNS 制約

- 有効プロトコル: ARP, Ethernet, ICMP, RAW, DHCP, IPv4, TCP, UDP, DNS, Keepalive, `SO_REUSE`。
- `DHCP_DOES_ARP_CHECK = 0`, `LWIP_DHCP_DOES_ACD_CHECK = 0` により STA 接続時のアドレス取得を高速化している。
- mDNS 用設定: `LWIP_IGMP = 1`, `LWIP_MDNS_RESPONDER = 1`, `LWIP_NUM_NETIF_CLIENT_DATA = 1`, `MDNS_MAX_SERVICES = 1`, `LWIP_NETIF_HOSTNAME = 1`, `LWIP_NETIF_*_CALLBACK = 1`。
- `MEMP_NUM_SYS_TIMEOUT` は内部必要数に `+ 6` スロット追加して mDNS・DHCP タイマー枠を確保する。
- バイナリサイズ削減・性能重視のため `LWIP_STATS = 0`, `LWIP_DEBUG = 0`。チェックサムは `LWIP_CHKSUM_ALGORITHM = 3`。
