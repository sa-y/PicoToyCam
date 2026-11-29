#include "wifi_manager.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "app_config.h"
#include "dhcp_server.h"
#include "ff.h"
#include "lwip/apps/mdns.h"
#include "lwip/ip4_addr.h"
#include "lwip/netif.h"
#include "pico/cyw43_arch.h"
#include "pico/stdlib.h"

#define WIFI_SSID_MAX_LEN 33
#define WIFI_PASS_MAX_LEN 65
#define WIFI_HOST_MAX_LEN 33
#define WIFI_CFG_LINE_MAX 160
#define WIFI_POLL_STEP_MS 10

typedef struct {
  char sta_ssid[WIFI_SSID_MAX_LEN];
  char sta_pass[WIFI_PASS_MAX_LEN];
  char ap_ssid[WIFI_SSID_MAX_LEN];
  char ap_pass[WIFI_PASS_MAX_LEN];
  char hostname[WIFI_HOST_MAX_LEN];
} wifi_cfg_t;

static wifi_state_t g_state = WIFI_STATE_OFF;
static wifi_cfg_t g_cfg;
static dhcp_server_t g_dhcp_server;
static bool g_dhcp_running = false;
static bool g_sta_enabled = false;
static bool g_ap_enabled = false;
static bool g_mdns_initialized = false;
static struct netif *g_mdns_netif = NULL;

static void copy_str_safe(char *dst, size_t dst_size, const char *src) {
  if (dst_size == 0u) {
    return;
  }
  if (src == NULL) {
    dst[0] = '\0';
    return;
  }
  snprintf(dst, dst_size, "%s", src);
}

static char *trim_whitespace(char *s) {
  while (*s != '\0' && isspace((unsigned char)*s)) {
    s++;
  }
  size_t len = strlen(s);
  while (len > 0u && isspace((unsigned char)s[len - 1u])) {
    s[--len] = '\0';
  }
  return s;
}

static void load_wifi_config(wifi_cfg_t *cfg) {
  memset(cfg, 0, sizeof(*cfg));
  copy_str_safe(cfg->sta_ssid, sizeof(cfg->sta_ssid), WIFI_STA_SSID);
  copy_str_safe(cfg->sta_pass, sizeof(cfg->sta_pass), WIFI_STA_PASSWORD);
  copy_str_safe(cfg->ap_ssid, sizeof(cfg->ap_ssid), WIFI_AP_SSID);
  copy_str_safe(cfg->ap_pass, sizeof(cfg->ap_pass), WIFI_AP_PASSWORD);
  copy_str_safe(cfg->hostname, sizeof(cfg->hostname), WIFI_HOSTNAME);

  FIL fil;
  FRESULT fr = f_open(&fil, WIFI_CONFIG_PATH, FA_READ);
  if (fr != FR_OK) {
    return;
  }

  printf("Loading Wi-Fi config from %s...\n", WIFI_CONFIG_PATH);
  char line[WIFI_CFG_LINE_MAX];
  while (f_gets(line, sizeof(line), &fil) != NULL) {
    char *trimmed = trim_whitespace(line);
    if (trimmed[0] == '\0' || trimmed[0] == '#') {
      continue;
    }

    char *eq = strchr(trimmed, '=');
    if (eq == NULL) {
      continue;
    }
    *eq = '\0';
    char *key = trim_whitespace(trimmed);
    char *val = trim_whitespace(eq + 1);

    if (strcmp(key, "ssid") == 0) {
      copy_str_safe(cfg->sta_ssid, sizeof(cfg->sta_ssid), val);
    } else if (strcmp(key, "password") == 0) {
      copy_str_safe(cfg->sta_pass, sizeof(cfg->sta_pass), val);
    } else if (strcmp(key, "ap_ssid") == 0) {
      if (val[0] != '\0') {
        copy_str_safe(cfg->ap_ssid, sizeof(cfg->ap_ssid), val);
      }
    } else if (strcmp(key, "ap_password") == 0) {
      copy_str_safe(cfg->ap_pass, sizeof(cfg->ap_pass), val);
    } else if (strcmp(key, "hostname") == 0) {
      if (val[0] != '\0') {
        copy_str_safe(cfg->hostname, sizeof(cfg->hostname), val);
      }
    }
  }
  f_close(&fil);
}

static void start_mdns(struct netif *netif, const char *hostname) {
  if (netif == NULL || hostname == NULL || hostname[0] == '\0') {
    return;
  }
  if (!g_mdns_initialized) {
    mdns_resp_init();
    g_mdns_initialized = true;
  }
  if (mdns_resp_add_netif(netif, hostname) == ERR_OK) {
    g_mdns_netif = netif;
    mdns_resp_add_service(netif, "PicoToyCam", "_http", DNSSD_PROTO_TCP,
                          WEB_SERVER_PORT, NULL, NULL);
  } else {
    printf("Warning: mDNS failed to attach to netif.\n");
  }
}

static void stop_mdns(void) {
  if (g_mdns_netif != NULL) {
    mdns_resp_remove_netif(g_mdns_netif);
    g_mdns_netif = NULL;
  }
}

static bool try_connect_sta(wifi_abort_cb_t abort_cb) {
  if (g_cfg.sta_ssid[0] == '\0') {
    return false;
  }

  printf("Connecting to Wi-Fi SSID \"%s\"...\n", g_cfg.sta_ssid);
  g_state = WIFI_STATE_CONNECTING;

  cyw43_arch_enable_sta_mode();
  g_sta_enabled = true;

  uint32_t auth = (g_cfg.sta_pass[0] != '\0') ? CYW43_AUTH_WPA2_AES_PSK
                                              : CYW43_AUTH_OPEN;
  const char *pw = (g_cfg.sta_pass[0] != '\0') ? g_cfg.sta_pass : NULL;

  int rc = cyw43_arch_wifi_connect_async(g_cfg.sta_ssid, pw, auth);
  if (rc != 0) {
    printf("Wi-Fi STA connect start failed (%d).\n", rc);
    cyw43_arch_disable_sta_mode();
    g_sta_enabled = false;
    return false;
  }

  absolute_time_t deadline = make_timeout_time_ms(WIFI_STA_CONNECT_TIMEOUT_MS);
  while (!time_reached(deadline)) {
    cyw43_arch_poll();
    if (abort_cb != NULL && abort_cb()) {
      printf("Wi-Fi STA connection aborted by mode switch.\n");
      cyw43_arch_disable_sta_mode();
      g_sta_enabled = false;
      g_state = WIFI_STATE_OFF;
      return false;
    }

    int link = cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA);
    if (link == CYW43_LINK_UP) {
      struct netif *sta_netif = &cyw43_state.netif[CYW43_ITF_STA];
      if (!ip4_addr_isany_val(*netif_ip4_addr(sta_netif))) {
        netif_set_hostname(sta_netif, g_cfg.hostname);
        g_state = WIFI_STATE_STA_READY;
        start_mdns(sta_netif, g_cfg.hostname);

        char ip_buf[20];
        wifi_manager_get_ip_str(ip_buf, sizeof(ip_buf));
        printf("Wi-Fi STA connected: http://%s/ (mDNS: http://%s.local/)\n",
               ip_buf, g_cfg.hostname);
        return true;
      }
    } else if (link == CYW43_LINK_FAIL || link == CYW43_LINK_NONET ||
               link == CYW43_LINK_BADAUTH) {
      printf("Wi-Fi STA connection failed (status=%d).\n", link);
      break;
    }

    sleep_ms(WIFI_POLL_STEP_MS);
  }

  printf("Wi-Fi STA failed or timed out; falling back to SoftAP.\n");
  cyw43_arch_disable_sta_mode();
  g_sta_enabled = false;
  return false;
}

static bool start_softap(void) {
  const char *ap_pw = g_cfg.ap_pass;
  uint32_t auth = CYW43_AUTH_OPEN;
  size_t pw_len = strlen(ap_pw);

  if (pw_len >= 8u) {
    auth = CYW43_AUTH_WPA2_AES_PSK;
  } else if (pw_len > 0u) {
    printf("Warning: ap_password shorter than 8 chars; using default.\n");
    ap_pw = WIFI_AP_PASSWORD;
    auth = (strlen(ap_pw) >= 8u) ? CYW43_AUTH_WPA2_AES_PSK : CYW43_AUTH_OPEN;
  }

  if (auth == CYW43_AUTH_OPEN) {
    ap_pw = NULL;
  }

  cyw43_arch_enable_ap_mode(g_cfg.ap_ssid, ap_pw, auth);
  g_ap_enabled = true;

  struct netif *ap_netif = &cyw43_state.netif[CYW43_ITF_AP];
  if (!dhcp_server_init(&g_dhcp_server, &ap_netif->ip_addr,
                        &ap_netif->netmask)) {
    printf("Error: Failed to start SoftAP DHCP server.\n");
    cyw43_arch_disable_ap_mode();
    g_ap_enabled = false;
    g_state = WIFI_STATE_ERROR;
    return false;
  }
  g_dhcp_running = true;
  g_state = WIFI_STATE_AP_READY;
  start_mdns(ap_netif, g_cfg.hostname);

  char ip_buf[20];
  wifi_manager_get_ip_str(ip_buf, sizeof(ip_buf));
  printf("SoftAP started: SSID=\"%s\", URL=http://%s/ (or http://%s.local/)\n",
         g_cfg.ap_ssid, ip_buf, g_cfg.hostname);
  return true;
}

bool wifi_manager_start(wifi_abort_cb_t abort_cb) {
  wifi_manager_stop();
  load_wifi_config(&g_cfg);

  if (try_connect_sta(abort_cb)) {
    return true;
  }
  if (abort_cb != NULL && abort_cb()) {
    g_state = WIFI_STATE_OFF;
    return false;
  }
  return start_softap();
}

void wifi_manager_stop(void) {
  stop_mdns();

  if (g_dhcp_running) {
    dhcp_server_deinit(&g_dhcp_server);
    g_dhcp_running = false;
  }
  if (g_sta_enabled) {
    cyw43_arch_disable_sta_mode();
    g_sta_enabled = false;
  }
  if (g_ap_enabled) {
    cyw43_arch_disable_ap_mode();
    g_ap_enabled = false;
  }
  for (int i = 0; i < 5; i++) {
    cyw43_arch_poll();
    sleep_ms(10);
  }
  g_state = WIFI_STATE_OFF;
}

void wifi_manager_poll(void) { cyw43_arch_poll(); }

wifi_state_t wifi_manager_get_state(void) { return g_state; }

void wifi_manager_get_ip_str(char *buf, size_t size) {
  if (buf == NULL || size == 0u) {
    return;
  }
  if (g_state == WIFI_STATE_STA_READY) {
    const ip4_addr_t *ip =
        netif_ip4_addr(&cyw43_state.netif[CYW43_ITF_STA]);
    snprintf(buf, size, "%s", ip4addr_ntoa(ip));
  } else if (g_state == WIFI_STATE_AP_READY) {
    const ip4_addr_t *ip =
        netif_ip4_addr(&cyw43_state.netif[CYW43_ITF_AP]);
    snprintf(buf, size, "%s", ip4addr_ntoa(ip));
  } else {
    snprintf(buf, size, "0.0.0.0");
  }
}

const char *wifi_manager_get_hostname(void) { return g_cfg.hostname; }
