#include "dhcp_server.h"

#include <stdio.h>
#include <string.h>

#include "lwip/pbuf.h"
#include "lwip/udp.h"
#include "pico/cyw43_arch.h"
#include "pico/time.h"

#define DHCP_SERVER_PORT 67
#define DHCP_CLIENT_PORT 68
#define DHCPS_BASE_IP 16
#define DHCPS_LEASE_TIME_SEC (24u * 60u * 60u)

#define DHCP_BOOTREQUEST 1
#define DHCP_BOOTREPLY 2

#define DHCPDISCOVER 1
#define DHCPOFFER 2
#define DHCPREQUEST 3
#define DHCPDECLINE 4
#define DHCPACK 5
#define DHCPNAK 6
#define DHCPRELEASE 7

#define DHCP_OPT_PAD 0
#define DHCP_OPT_SUBNET_MASK 1
#define DHCP_OPT_REQUESTED_IP 50
#define DHCP_OPT_LEASE_TIME 51
#define DHCP_OPT_MSG_TYPE 53
#define DHCP_OPT_SERVER_ID 54
#define DHCP_OPT_END 255

#define DHCP_MIN_SIZE 240u
#define DHCP_MIN_REPLY_LEN 300u

typedef struct {
  uint8_t op;
  uint8_t htype;
  uint8_t hlen;
  uint8_t hops;
  uint32_t xid;
  uint16_t secs;
  uint16_t flags;
  uint8_t ciaddr[4];
  uint8_t yiaddr[4];
  uint8_t siaddr[4];
  uint8_t giaddr[4];
  uint8_t chaddr[16];
  uint8_t sname[64];
  uint8_t file[128];
  uint8_t options[312];
} dhcp_msg_t;

static uint16_t get_current_min(void) {
  return (uint16_t)(to_ms_since_boot(get_absolute_time()) / 60000u);
}

static uint8_t *opt_find(uint8_t *opts, size_t max_len, uint8_t target) {
  size_t i = 4; /* Skip 4-byte magic cookie */
  while (i < max_len) {
    uint8_t code = opts[i];
    if (code == DHCP_OPT_END) {
      break;
    }
    if (code == DHCP_OPT_PAD) {
      i++;
      continue;
    }
    if (i + 1u >= max_len) {
      break;
    }
    uint8_t len = opts[i + 1u];
    if (i + 2u + len > max_len) {
      break;
    }
    if (code == target) {
      return &opts[i];
    }
    i += 2u + len;
  }
  return NULL;
}

static void opt_write_u8(uint8_t **opt, uint8_t code, uint8_t val) {
  uint8_t *p = *opt;
  p[0] = code;
  p[1] = 1u;
  p[2] = val;
  *opt = p + 3;
}

static void opt_write_u32(uint8_t **opt, uint8_t code, uint32_t val) {
  uint8_t *p = *opt;
  p[0] = code;
  p[1] = 4u;
  p[2] = (uint8_t)(val >> 24);
  p[3] = (uint8_t)(val >> 16);
  p[4] = (uint8_t)(val >> 8);
  p[5] = (uint8_t)val;
  *opt = p + 6;
}

static void opt_write_ip(uint8_t **opt, uint8_t code, const ip_addr_t *ip) {
  uint8_t *p = *opt;
  uint32_t addr = ip4_addr_get_u32(ip_2_ip4(ip));
  p[0] = code;
  p[1] = 4u;
  memcpy(&p[2], &addr, 4u);
  *opt = p + 6;
}

static int find_or_alloc_lease(dhcp_server_t *d, const uint8_t mac[6],
                               int preferred_slot) {
  uint16_t now_min = get_current_min();
  int free_slot = -1;

  for (int i = 0; i < DHCPS_MAX_IP; i++) {
    if (memcmp(d->lease[i].mac, mac, 6u) == 0) {
      d->lease[i].expiry = (uint16_t)(now_min + (DHCPS_LEASE_TIME_SEC / 60u));
      return i;
    }
    bool empty = true;
    for (int j = 0; j < 6; j++) {
      if (d->lease[i].mac[j] != 0u) {
        empty = false;
        break;
      }
    }
    bool expired = !empty && ((int16_t)(d->lease[i].expiry - now_min) <= 0);
    if ((empty || expired) && free_slot < 0) {
      free_slot = i;
    }
  }

  if (preferred_slot >= 0 && preferred_slot < DHCPS_MAX_IP) {
    bool slot_free = true;
    for (int j = 0; j < 6; j++) {
      if (d->lease[preferred_slot].mac[j] != 0u) {
        slot_free = false;
        break;
      }
    }
    if (slot_free ||
        ((int16_t)(d->lease[preferred_slot].expiry - now_min) <= 0)) {
      free_slot = preferred_slot;
    }
  }

  if (free_slot >= 0) {
    memcpy(d->lease[free_slot].mac, mac, 6u);
    d->lease[free_slot].expiry =
        (uint16_t)(now_min + (DHCPS_LEASE_TIME_SEC / 60u));
    return free_slot;
  }

  return -1;
}

static void dhcp_server_recv(void *arg, struct udp_pcb *upcb, struct pbuf *p,
                             const ip_addr_t *src_addr, u16_t src_port) {
  (void)upcb;
  (void)src_addr;
  (void)src_port;

  dhcp_server_t *d = (dhcp_server_t *)arg;
  if (p == NULL) {
    return;
  }
  if (p->tot_len < DHCP_MIN_SIZE) {
    pbuf_free(p);
    return;
  }

  dhcp_msg_t msg;
  memset(&msg, 0, sizeof(msg));
  uint16_t copied =
      pbuf_copy_partial(p, &msg, (u16_t)sizeof(msg), 0u);
  pbuf_free(p);

  if (copied < DHCP_MIN_SIZE || msg.op != DHCP_BOOTREQUEST || msg.hlen != 6u) {
    return;
  }

  /* Verify DHCP magic cookie (99.130.83.99) */
  if (msg.options[0] != 99u || msg.options[1] != 130u ||
      msg.options[2] != 83u || msg.options[3] != 99u) {
    return;
  }

  size_t opts_len = copied - offsetof(dhcp_msg_t, options);
  uint8_t *msg_type_opt = opt_find(msg.options, opts_len, DHCP_OPT_MSG_TYPE);
  if (msg_type_opt == NULL || msg_type_opt[1] < 1u) {
    return;
  }

  uint8_t msg_type = msg_type_opt[2];
  uint8_t reply_type = 0u;

  uint32_t base_ip_host = ntohl(ip4_addr_get_u32(ip_2_ip4(&d->ip)));
  uint32_t net_prefix = base_ip_host & 0xFFFFFF00u;

  int preferred_slot = -1;
  uint8_t *req_ip_opt = opt_find(msg.options, opts_len, DHCP_OPT_REQUESTED_IP);
  uint32_t req_ip_be = 0u;
  bool has_req_ip = false;
  if (req_ip_opt != NULL && req_ip_opt[1] == 4u) {
    memcpy(&req_ip_be, &req_ip_opt[2], 4u);
    has_req_ip = true;
    uint32_t req_host = ntohl(req_ip_be);
    if ((req_host & 0xFFFFFF00u) == net_prefix) {
      int candidate = (int)(req_host & 0xFFu) - DHCPS_BASE_IP;
      if (candidate >= 0 && candidate < DHCPS_MAX_IP) {
        preferred_slot = candidate;
      }
    }
  }

  int slot = -1;
  if (msg_type == DHCPDISCOVER) {
    slot = find_or_alloc_lease(d, msg.chaddr, preferred_slot);
    if (slot < 0) {
      return;
    }
    reply_type = DHCPOFFER;
  } else if (msg_type == DHCPREQUEST) {
    slot = find_or_alloc_lease(d, msg.chaddr, preferred_slot);
    if (slot < 0) {
      return;
    }
    uint32_t assigned_be = htonl(net_prefix | (uint32_t)(DHCPS_BASE_IP + slot));
    if (has_req_ip && req_ip_be != assigned_be) {
      reply_type = DHCPNAK;
    } else {
      reply_type = DHCPACK;
    }
  } else {
    return;
  }

  /* Build DHCP reply */
  msg.op = DHCP_BOOTREPLY;
  msg.hops = 0u;
  msg.secs = 0u;
  memset(msg.ciaddr, 0, sizeof(msg.ciaddr));
  if (reply_type == DHCPNAK) {
    memset(msg.yiaddr, 0, sizeof(msg.yiaddr));
  } else {
    uint32_t yiaddr_be = htonl(net_prefix | (uint32_t)(DHCPS_BASE_IP + slot));
    memcpy(msg.yiaddr, &yiaddr_be, 4u);
  }
  memset(msg.siaddr, 0, sizeof(msg.siaddr));
  memset(msg.giaddr, 0, sizeof(msg.giaddr));
  memset(msg.sname, 0, sizeof(msg.sname));
  memset(msg.file, 0, sizeof(msg.file));
  memset(msg.options + 4, 0, sizeof(msg.options) - 4u);

  uint8_t *opt = msg.options + 4; /* Keep magic cookie */
  opt_write_u8(&opt, DHCP_OPT_MSG_TYPE, reply_type);
  opt_write_ip(&opt, DHCP_OPT_SERVER_ID, &d->ip);
  if (reply_type != DHCPNAK) {
    opt_write_u32(&opt, DHCP_OPT_LEASE_TIME, DHCPS_LEASE_TIME_SEC);
    opt_write_ip(&opt, DHCP_OPT_SUBNET_MASK, &d->nm);
    /* Omit Option 3 (Router) and Option 6 (DNS) so mobile OSes keep
     * 192.168.4.0/24 local over Wi-Fi instead of routing via cellular data. */
  }
  *opt++ = DHCP_OPT_END;

  size_t reply_len = (size_t)(opt - (uint8_t *)&msg);
  if (reply_len < DHCP_MIN_REPLY_LEN) {
    reply_len = DHCP_MIN_REPLY_LEN;
  }
  struct pbuf *rp = pbuf_alloc(PBUF_TRANSPORT, (u16_t)reply_len, PBUF_RAM);
  if (rp == NULL) {
    return;
  }
  memcpy(rp->payload, &msg, reply_len);

  struct netif *ap_netif = &cyw43_state.netif[CYW43_ITF_AP];
  err_t send_err =
      udp_sendto_if(d->udp, rp, IP_ADDR_BROADCAST, DHCP_CLIENT_PORT, ap_netif);
  pbuf_free(rp);

  const char *type_str = (reply_type == DHCPOFFER)  ? "OFFER"
                         : (reply_type == DHCPACK)  ? "ACK"
                                                    : "NAK";
  if (send_err != ERR_OK) {
    printf("DHCP %s send failed (%d)\n", type_str, send_err);
  } else {
    printf("DHCP %s -> %u.%u.%u.%u (%02x:%02x:%02x:%02x:%02x:%02x)\n", type_str,
           msg.yiaddr[0], msg.yiaddr[1], msg.yiaddr[2], msg.yiaddr[3],
           msg.chaddr[0], msg.chaddr[1], msg.chaddr[2], msg.chaddr[3],
           msg.chaddr[4], msg.chaddr[5]);
  }
}

bool dhcp_server_init(dhcp_server_t *d, const ip_addr_t *ip,
                      const ip_addr_t *nm) {
  if (d == NULL || ip == NULL || nm == NULL) {
    return false;
  }
  memset(d, 0, sizeof(*d));
  ip_addr_copy(d->ip, *ip);
  ip_addr_copy(d->nm, *nm);

  d->udp = udp_new();
  if (d->udp == NULL) {
    return false;
  }

  err_t err = udp_bind(d->udp, IP_ADDR_ANY, DHCP_SERVER_PORT);
  if (err != ERR_OK) {
    udp_remove(d->udp);
    d->udp = NULL;
    return false;
  }

  udp_recv(d->udp, dhcp_server_recv, d);
  return true;
}

void dhcp_server_deinit(dhcp_server_t *d) {
  if (d != NULL && d->udp != NULL) {
    udp_remove(d->udp);
    d->udp = NULL;
  }
}
