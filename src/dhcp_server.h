#ifndef DHCP_SERVER_H
#define DHCP_SERVER_H

#include <stdbool.h>
#include <stdint.h>

#include "lwip/ip_addr.h"

#define DHCPS_MAX_IP 8

typedef struct {
  uint8_t mac[6];
  uint16_t expiry;
} dhcp_server_lease_t;

typedef struct {
  ip_addr_t ip;
  ip_addr_t nm;
  dhcp_server_lease_t lease[DHCPS_MAX_IP];
  struct udp_pcb *udp;
} dhcp_server_t;

/**
 * Initialize and bind the minimal SoftAP DHCP server on UDP port 67.
 */
bool dhcp_server_init(dhcp_server_t *d, const ip_addr_t *ip,
                      const ip_addr_t *nm);

/**
 * Stop and free the DHCP server UDP PCB.
 */
void dhcp_server_deinit(dhcp_server_t *d);

#endif /* DHCP_SERVER_H */
