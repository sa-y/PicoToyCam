#ifndef LWIPOPTS_H
#define LWIPOPTS_H

/*
 * lwIP configuration for PicoToyCam (RP2040 + CYW43439, pico_cyw43_arch_lwip_poll)
 * Single-threaded raw API mode (NO_SYS=1) with IPv4, DHCP, IGMP, and mDNS.
 */

#define NO_SYS 1
#define LWIP_SOCKET 0
#define LWIP_NETCONN 0

/* Memory configuration */
#define MEM_LIBC_MALLOC 0
#define MEM_ALIGNMENT 4
#define MEM_SIZE 12288

#define MEMP_NUM_TCP_SEG 32
#define MEMP_NUM_TCP_PCB 8
#define MEMP_NUM_TCP_PCB_LISTEN 2
#define MEMP_NUM_UDP_PCB 6
#define MEMP_NUM_ARP_QUEUE 10
#define PBUF_POOL_SIZE 24

/* TCP tuning */
#define TCP_MSS 1460
#define TCP_WND (4 * TCP_MSS)
#define TCP_SND_BUF (4 * TCP_MSS)
#define TCP_SND_QUEUELEN ((4 * (TCP_SND_BUF) + (TCP_MSS - 1)) / (TCP_MSS))

/* Protocols */
#define LWIP_ARP 1
#define LWIP_ETHERNET 1
#define LWIP_ICMP 1
#define LWIP_RAW 1
#define LWIP_DHCP 1
#define LWIP_IPV4 1
#define LWIP_TCP 1
#define LWIP_UDP 1
#define LWIP_DNS 1
#define LWIP_TCP_KEEPALIVE 1
#define SO_REUSE 1

#define LWIP_NETIF_TX_SINGLE_PBUF 1
#define DHCP_DOES_ARP_CHECK 0
#define LWIP_DHCP_DOES_ACD_CHECK 0

/* IGMP & mDNS responder */
#define LWIP_IGMP 1
#define LWIP_MDNS_RESPONDER 1
#define LWIP_NUM_NETIF_CLIENT_DATA 1
#define MDNS_MAX_SERVICES 1

/* Netif callbacks and hostname */
#define LWIP_NETIF_HOSTNAME 1
#define LWIP_NETIF_STATUS_CALLBACK 1
#define LWIP_NETIF_LINK_CALLBACK 1
#define LWIP_NETIF_EXT_STATUS_CALLBACK 1

/* Extra timeout slots for mDNS and DHCP */
#define MEMP_NUM_SYS_TIMEOUT (LWIP_NUM_SYS_TIMEOUT_INTERNAL + 6)

#define LWIP_CHKSUM_ALGORITHM 3
#define LWIP_STATS 0
#define LWIP_DEBUG 0

#endif /* LWIPOPTS_H */
