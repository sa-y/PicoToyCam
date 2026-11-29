#include "web_server.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_config.h"
#include "ff.h"
#include "lwip/tcp.h"
#include "photo_storage.h"
#include "rtc_pcf8523.h"
#include "web_ui.h"

#define HTTP_REQ_LINE_BUF_SIZE 256u
#define HTTP_TX_BUF_SIZE 3584u
#define HTTP_MAX_FOLDERS_RESP 128u
#define HTTP_MAX_PHOTOS_LIMIT 32u
#define HTTP_DEFAULT_PHOTOS_LIMIT 20u
#define HTTP_POLL_INTERVAL_2S 4 /* lwIP poll runs every ~500ms * 4 = ~2s */
#define HTTP_IDLE_TIMEOUT_TICKS 5 /* ~10 seconds idle timeout */

typedef enum {
  HTTP_STATE_RECV_REQ = 0,
  HTTP_STATE_SEND_STATIC,
  HTTP_STATE_SEND_BUF,
  HTTP_STATE_SEND_FILE,
  HTTP_STATE_CLOSING,
} http_conn_state_t;

typedef struct {
  bool in_use;
  struct tcp_pcb *pcb;
  http_conn_state_t state;
  uint8_t idle_ticks;

  /* First request line buffer + streaming CRLFCRLF detector */
  char req_line[HTTP_REQ_LINE_BUF_SIZE];
  size_t req_line_len;
  bool req_line_done;
  bool req_line_overflow;
  uint8_t crlf_state;

  /* Header / small body RAM buffer */
  char tx_buf[HTTP_TX_BUF_SIZE];
  size_t tx_len;
  size_t tx_sent;

  /* Static Flash payload pointer */
  const uint8_t *static_ptr;
  size_t static_len;
  size_t static_sent;

  /* File streaming state */
  bool file_open;
  FIL fil;
  uint32_t file_remaining;
  uint8_t chunk_buf[WEB_FILE_CHUNK_SIZE];
  size_t chunk_len;
  size_t chunk_sent;
} http_conn_t;

static struct tcp_pcb *g_listen_pcb = NULL;
static http_conn_t g_conns[WEB_MAX_CONNECTIONS];

static void conn_close_file(http_conn_t *c) {
  if (c->file_open) {
    f_close(&c->fil);
    c->file_open = false;
  }
}

static void conn_release(http_conn_t *c) {
  conn_close_file(c);
  if (c->pcb != NULL) {
    tcp_arg(c->pcb, NULL);
    tcp_recv(c->pcb, NULL);
    tcp_sent(c->pcb, NULL);
    tcp_err(c->pcb, NULL);
    tcp_poll(c->pcb, NULL, 0);
    c->pcb = NULL;
  }
  c->in_use = false;
}

static void conn_abort(http_conn_t *c) {
  struct tcp_pcb *pcb = c->pcb;
  conn_close_file(c);
  if (pcb != NULL) {
    tcp_arg(pcb, NULL);
    tcp_recv(pcb, NULL);
    tcp_sent(pcb, NULL);
    tcp_err(pcb, NULL);
    tcp_poll(pcb, NULL, 0);
    c->pcb = NULL;
    tcp_abort(pcb);
  }
  c->in_use = false;
}

static void conn_try_close(http_conn_t *c) {
  c->state = HTTP_STATE_CLOSING;
  conn_close_file(c);
  if (c->pcb == NULL) {
    c->in_use = false;
    return;
  }
  struct tcp_pcb *pcb = c->pcb;
  err_t err = tcp_close(pcb);
  if (err == ERR_OK) {
    tcp_arg(pcb, NULL);
    tcp_recv(pcb, NULL);
    tcp_sent(pcb, NULL);
    tcp_err(pcb, NULL);
    tcp_poll(pcb, NULL, 0);
    c->pcb = NULL;
    c->in_use = false;
  }
}

static bool buf_appendf(char *buf, size_t buf_size, size_t *pos,
                        const char *fmt, ...) __attribute__((format(printf, 4, 5)));

static bool buf_appendf(char *buf, size_t buf_size, size_t *pos,
                        const char *fmt, ...) {
  if (*pos >= buf_size) {
    return false;
  }
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(buf + *pos, buf_size - *pos, fmt, ap);
  va_end(ap);
  if (n < 0 || (size_t)n >= (buf_size - *pos)) {
    return false;
  }
  *pos += (size_t)n;
  return true;
}

static void send_error_response(http_conn_t *c, int code, const char *reason,
                                const char *body) {
  size_t body_len = strlen(body);
  size_t pos = 0;
  buf_appendf(c->tx_buf, sizeof(c->tx_buf), &pos,
              "HTTP/1.1 %d %s\r\n"
              "Content-Type: text/plain; charset=utf-8\r\n"
              "Content-Length: %lu\r\n"
              "Connection: close\r\n"
              "\r\n%s",
              code, reason, (unsigned long)body_len, body);
  c->tx_len = pos;
  c->tx_sent = 0;
  c->state = HTTP_STATE_SEND_BUF;
}

static void send_json_response(http_conn_t *c, int code, const char *reason,
                               const char *json) {
  size_t body_len = strlen(json);
  size_t pos = 0;
  buf_appendf(c->tx_buf, sizeof(c->tx_buf), &pos,
              "HTTP/1.1 %d %s\r\n"
              "Content-Type: application/json\r\n"
              "Cache-Control: no-store\r\n"
              "Content-Length: %lu\r\n"
              "Connection: close\r\n"
              "\r\n%s",
              code, reason, (unsigned long)body_len, json);
  c->tx_len = pos;
  c->tx_sent = 0;
  c->state = HTTP_STATE_SEND_BUF;
}

static err_t pump_tx(http_conn_t *c) {
  struct tcp_pcb *pcb = c->pcb;
  if (pcb == NULL) {
    conn_release(c);
    return ERR_OK;
  }

  /* Phase 1: send RAM buffer (headers or JSON) */
  while (c->tx_sent < c->tx_len) {
    u16_t snd = tcp_sndbuf(pcb);
    if (snd == 0u) {
      tcp_output(pcb);
      return ERR_OK;
    }
    size_t rem = c->tx_len - c->tx_sent;
    u16_t chunk = (u16_t)(rem < snd ? rem : snd);
    err_t err = tcp_write(pcb, c->tx_buf + c->tx_sent, chunk,
                          TCP_WRITE_FLAG_COPY);
    if (err == ERR_OK) {
      c->tx_sent += chunk;
    } else if (err == ERR_MEM) {
      tcp_output(pcb);
      return ERR_OK;
    } else {
      conn_abort(c);
      return ERR_ABRT;
    }
  }

  if (c->state == HTTP_STATE_SEND_BUF) {
    tcp_output(pcb);
    conn_try_close(c);
    return ERR_OK;
  }

  /* Phase 2a: send static Flash payload */
  if (c->state == HTTP_STATE_SEND_STATIC) {
    while (c->static_sent < c->static_len) {
      u16_t snd = tcp_sndbuf(pcb);
      if (snd == 0u) {
        tcp_output(pcb);
        return ERR_OK;
      }
      size_t rem = c->static_len - c->static_sent;
      u16_t chunk = (u16_t)(rem < snd ? rem : snd);
      /* Flash content is immutable; no TCP_WRITE_FLAG_COPY needed */
      err_t err = tcp_write(pcb, c->static_ptr + c->static_sent, chunk, 0u);
      if (err == ERR_OK) {
        c->static_sent += chunk;
      } else if (err == ERR_MEM) {
        tcp_output(pcb);
        return ERR_OK;
      } else {
        conn_abort(c);
        return ERR_ABRT;
      }
    }
    tcp_output(pcb);
    conn_try_close(c);
    return ERR_OK;
  }

  /* Phase 2b: stream file chunks from microSD */
  if (c->state == HTTP_STATE_SEND_FILE) {
    while (true) {
      if (c->chunk_sent >= c->chunk_len) {
        if (c->file_remaining == 0u) {
          tcp_output(pcb);
          conn_try_close(c);
          return ERR_OK;
        }
        uint32_t to_read = c->file_remaining < WEB_FILE_CHUNK_SIZE
                               ? c->file_remaining
                               : WEB_FILE_CHUNK_SIZE;
        UINT br = 0;
        FRESULT fr = f_read(&c->fil, c->chunk_buf, (UINT)to_read, &br);
        if (fr != FR_OK || br == 0u) {
          conn_abort(c);
          return ERR_ABRT;
        }
        c->chunk_len = (size_t)br;
        c->chunk_sent = 0u;
        c->file_remaining -= (uint32_t)br;
      }

      u16_t snd = tcp_sndbuf(pcb);
      if (snd == 0u) {
        tcp_output(pcb);
        return ERR_OK;
      }
      size_t rem = c->chunk_len - c->chunk_sent;
      u16_t send_now = (u16_t)(rem < snd ? rem : snd);
      err_t err = tcp_write(pcb, c->chunk_buf + c->chunk_sent, send_now,
                            TCP_WRITE_FLAG_COPY);
      if (err == ERR_OK) {
        c->chunk_sent += send_now;
      } else if (err == ERR_MEM) {
        tcp_output(pcb);
        return ERR_OK;
      } else {
        conn_abort(c);
        return ERR_ABRT;
      }
    }
  }
  return ERR_OK;
}

static bool query_get_param(const char *query, const char *key, char *out,
                            size_t out_size) {
  if (query == NULL || key == NULL || out == NULL || out_size == 0u) {
    return false;
  }
  size_t key_len = strlen(key);
  const char *p = query;
  while (*p != '\0') {
    const char *amp = strchr(p, '&');
    size_t seg_len = (amp != NULL) ? (size_t)(amp - p) : strlen(p);
    if (seg_len > key_len && strncmp(p, key, key_len) == 0 &&
        p[key_len] == '=') {
      size_t val_len = seg_len - key_len - 1u;
      if (val_len >= out_size) {
        val_len = out_size - 1u;
      }
      memcpy(out, p + key_len + 1u, val_len);
      out[val_len] = '\0';
      return true;
    }
    if (amp == NULL) {
      break;
    }
    p = amp + 1;
  }
  return false;
}

static bool parse_u32_param(const char *s, uint32_t *out) {
  if (s == NULL || s[0] == '\0') {
    return false;
  }
  uint32_t val = 0u;
  for (const char *p = s; *p != '\0'; p++) {
    if (!isdigit((unsigned char)*p)) {
      return false;
    }
    if (val > 1000000u) {
      return false;
    }
    val = val * 10u + (uint32_t)(*p - '0');
  }
  *out = val;
  return true;
}

static void handle_api_folders(http_conn_t *c) {
  static photo_folder_info_t folders[HTTP_MAX_FOLDERS_RESP];
  size_t count = 0u;
  if (!photo_storage_list_folders(folders, HTTP_MAX_FOLDERS_RESP, &count)) {
    send_error_response(c, 500, "Internal Server Error",
                        "Failed to read DCIM folders\n");
    return;
  }

  /* Leave header headroom at the start by building body directly after header,
   * or measure body in second half; simpler: build JSON body in static scratch.
   */
  static char json_body[2304];
  size_t jpos = 0u;
  buf_appendf(json_body, sizeof(json_body), &jpos, "{\"folders\":[");
  for (size_t i = 0u; i < count; i++) {
    size_t prev = jpos;
    if (!buf_appendf(json_body, sizeof(json_body), &jpos, "%s\"%s\"",
                     (i > 0u) ? "," : "", folders[i].name)) {
      jpos = prev;
      break;
    }
  }
  if (!buf_appendf(json_body, sizeof(json_body), &jpos, "]}")) {
    send_error_response(c, 500, "Internal Server Error", "JSON overflow\n");
    return;
  }

  size_t hpos = 0u;
  buf_appendf(c->tx_buf, sizeof(c->tx_buf), &hpos,
              "HTTP/1.1 200 OK\r\n"
              "Content-Type: application/json\r\n"
              "Cache-Control: no-store\r\n"
              "Content-Length: %lu\r\n"
              "Connection: close\r\n"
              "\r\n",
              (unsigned long)jpos);

  if (hpos + jpos <= sizeof(c->tx_buf)) {
    memcpy(c->tx_buf + hpos, json_body, jpos);
    c->tx_len = hpos + jpos;
    c->tx_sent = 0u;
    c->state = HTTP_STATE_SEND_BUF;
  } else {
    send_error_response(c, 500, "Internal Server Error", "Buffer overflow\n");
  }
}

static void handle_api_folder_photos(http_conn_t *c, const char *folder,
                                     const char *query) {
  if (!photo_storage_is_valid_folder_name(folder)) {
    send_error_response(c, 400, "Bad Request", "Invalid folder name\n");
    return;
  }

  uint32_t offset = 0u;
  uint32_t limit = HTTP_DEFAULT_PHOTOS_LIMIT;
  bool desc = true;

  char pval[16];
  if (query_get_param(query, "offset", pval, sizeof(pval))) {
    if (!parse_u32_param(pval, &offset)) {
      send_error_response(c, 400, "Bad Request", "Invalid offset\n");
      return;
    }
  }
  if (query_get_param(query, "limit", pval, sizeof(pval))) {
    if (!parse_u32_param(pval, &limit)) {
      send_error_response(c, 400, "Bad Request", "Invalid limit\n");
      return;
    }
    if (limit < 1u) {
      limit = 1u;
    } else if (limit > HTTP_MAX_PHOTOS_LIMIT) {
      limit = HTTP_MAX_PHOTOS_LIMIT;
    }
  }
  if (query_get_param(query, "order", pval, sizeof(pval))) {
    if (strcmp(pval, "asc") == 0) {
      desc = false;
    } else if (strcmp(pval, "desc") == 0) {
      desc = true;
    }
  }

  static photo_file_info_t items[HTTP_MAX_PHOTOS_LIMIT];
  size_t count = 0u;
  uint32_t total = 0u;
  if (!photo_storage_list_photos(folder, offset, limit, desc, items, &count,
                                 &total)) {
    send_error_response(c, 404, "Not Found", "Folder not found\n");
    return;
  }

  static char json_body[3072];
  size_t jpos = 0u;
  buf_appendf(json_body, sizeof(json_body), &jpos,
              "{\"folder\":\"%s\",\"total\":%lu,\"offset\":%lu,\"limit\":%lu,"
              "\"photos\":[",
              folder, (unsigned long)total, (unsigned long)offset,
              (unsigned long)limit);

  for (size_t i = 0u; i < count; i++) {
    char fname[PHOTO_FILE_NAME_MAX];
    char mtime[24];
    photo_storage_format_photo_name(items[i].index, fname, sizeof(fname));
    photo_storage_format_fat_datetime(items[i].fdate, items[i].ftime, mtime,
                                      sizeof(mtime));
    size_t prev = jpos;
    if (!buf_appendf(json_body, sizeof(json_body), &jpos,
                     "%s{\"name\":\"%s\",\"size\":%lu,\"mtime\":\"%s\"}",
                     (i > 0u) ? "," : "", fname, (unsigned long)items[i].size,
                     mtime)) {
      jpos = prev;
      break;
    }
  }
  if (!buf_appendf(json_body, sizeof(json_body), &jpos, "]}")) {
    send_error_response(c, 500, "Internal Server Error", "JSON overflow\n");
    return;
  }

  size_t hpos = 0u;
  buf_appendf(c->tx_buf, sizeof(c->tx_buf), &hpos,
              "HTTP/1.1 200 OK\r\n"
              "Content-Type: application/json\r\n"
              "Cache-Control: no-store\r\n"
              "Content-Length: %lu\r\n"
              "Connection: close\r\n"
              "\r\n",
              (unsigned long)jpos);

  if (hpos + jpos <= sizeof(c->tx_buf)) {
    memcpy(c->tx_buf + hpos, json_body, jpos);
    c->tx_len = hpos + jpos;
    c->tx_sent = 0u;
    c->state = HTTP_STATE_SEND_BUF;
  } else {
    send_error_response(c, 500, "Internal Server Error", "Buffer overflow\n");
  }
}

static void handle_photo_file(http_conn_t *c, const char *folder,
                              const char *filename, const char *query) {
  char path[64];
  if (!photo_storage_build_photo_path(folder, filename, path, sizeof(path))) {
    send_error_response(c, 400, "Bad Request", "Invalid photo path\n");
    return;
  }

  FRESULT fr = f_open(&c->fil, path, FA_READ);
  if (fr != FR_OK) {
    send_error_response(c, 404, "Not Found", "Photo not found\n");
    return;
  }
  c->file_open = true;
  c->file_remaining = (uint32_t)f_size(&c->fil);
  c->chunk_len = 0u;
  c->chunk_sent = 0u;

  bool download = false;
  char dl_val[8];
  if (query_get_param(query, "download", dl_val, sizeof(dl_val)) &&
      strcmp(dl_val, "1") == 0) {
    download = true;
  }

  size_t hpos = 0u;
  buf_appendf(c->tx_buf, sizeof(c->tx_buf), &hpos,
              "HTTP/1.1 200 OK\r\n"
              "Content-Type: image/jpeg\r\n"
              "Content-Length: %lu\r\n"
              "Cache-Control: public, max-age=86400\r\n",
              (unsigned long)c->file_remaining);
  if (download) {
    buf_appendf(c->tx_buf, sizeof(c->tx_buf), &hpos,
                "Content-Disposition: attachment; filename=\"%s\"\r\n",
                filename);
  }
  buf_appendf(c->tx_buf, sizeof(c->tx_buf), &hpos, "Connection: close\r\n\r\n");

  c->tx_len = hpos;
  c->tx_sent = 0u;
  c->state = HTTP_STATE_SEND_FILE;
}

static bool parse_2digits(const char *s, uint8_t *out) {
  if (!isdigit((unsigned char)s[0]) || !isdigit((unsigned char)s[1])) {
    return false;
  }
  *out = (uint8_t)((s[0] - '0') * 10 + (s[1] - '0'));
  return true;
}

static bool parse_iso_datetime(const char *s, pcf8523_time_t *out) {
  if (s == NULL || out == NULL || strlen(s) != 19u) {
    return false;
  }
  if (s[4] != '-' || s[7] != '-' || (s[10] != 'T' && s[10] != ' ') ||
      s[13] != ':' || s[16] != ':') {
    return false;
  }

  uint8_t yh = 0u, yl = 0u, mon = 0u, day = 0u, hr = 0u, min = 0u, sec = 0u;
  if (!parse_2digits(s, &yh) || !parse_2digits(s + 2, &yl) ||
      !parse_2digits(s + 5, &mon) || !parse_2digits(s + 8, &day) ||
      !parse_2digits(s + 11, &hr) || !parse_2digits(s + 14, &min) ||
      !parse_2digits(s + 17, &sec)) {
    return false;
  }

  pcf8523_time_t t = {
      .sec = sec,
      .min = min,
      .hour = hr,
      .day = day,
      .wday = 0u,
      .month = mon,
      .year = (uint16_t)(yh * 100u + yl),
  };
  if (!pcf8523_is_valid_time(&t)) {
    return false;
  }
  *out = t;
  return true;
}

static void handle_api_rtc_get(http_conn_t *c) {
  pcf8523_time_t t;
  char json[96];
  if (pcf8523_read_time(&t)) {
    snprintf(json, sizeof(json),
             "{\"available\":true,\"time\":\"%04u-%02u-%02u %02u:%02u:%02u\"}",
             t.year, t.month, t.day, t.hour, t.min, t.sec);
  } else {
    snprintf(json, sizeof(json), "{\"available\":false,\"time\":\"\"}");
  }
  send_json_response(c, 200, "OK", json);
}

static void handle_api_rtc_post(http_conn_t *c, const char *query) {
  char time_param[32];
  if (!query_get_param(query, "time", time_param, sizeof(time_param))) {
    send_json_response(c, 400, "Bad Request",
                       "{\"ok\":false,\"error\":\"Missing time parameter\"}");
    return;
  }

  pcf8523_time_t t;
  if (!parse_iso_datetime(time_param, &t)) {
    send_json_response(c, 400, "Bad Request",
                       "{\"ok\":false,\"error\":\"Invalid time\"}");
    return;
  }

  if (!pcf8523_set_time(&t)) {
    send_json_response(c, 503, "Service Unavailable",
                       "{\"ok\":false,\"error\":\"RTC write failed\"}");
    return;
  }

  pcf8523_sync_aon_timer(&t);
  printf("RTC synced via Web UI: %04u-%02u-%02u %02u:%02u:%02u\n", t.year,
         t.month, t.day, t.hour, t.min, t.sec);

  char json[96];
  snprintf(json, sizeof(json),
           "{\"ok\":true,\"time\":\"%04u-%02u-%02u %02u:%02u:%02u\"}", t.year,
           t.month, t.day, t.hour, t.min, t.sec);
  send_json_response(c, 200, "OK", json);
}

static void dispatch_request(http_conn_t *c) {
  if (c->req_line_overflow || c->req_line_len == 0u) {
    send_error_response(c, 400, "Bad Request", "Malformed request\n");
    return;
  }

  char *sp1 = strchr(c->req_line, ' ');
  if (sp1 == NULL) {
    send_error_response(c, 400, "Bad Request", "Malformed request line\n");
    return;
  }
  *sp1 = '\0';
  const char *method = c->req_line;
  char *target = sp1 + 1;
  char *sp2 = strchr(target, ' ');
  if (sp2 != NULL) {
    *sp2 = '\0';
  }

  char *query = strchr(target, '?');
  if (query != NULL) {
    *query = '\0';
    query++;
  } else {
    query = "";
  }

  if (strcmp(method, "POST") == 0) {
    if (strcmp(target, "/api/rtc") == 0) {
      handle_api_rtc_post(c, query);
      return;
    }
    send_error_response(c, 405, "Method Not Allowed", "Method not allowed\n");
    return;
  }

  if (strcmp(method, "GET") != 0) {
    send_error_response(c, 405, "Method Not Allowed", "Only GET supported\n");
    return;
  }

  if (strcmp(target, "/api/rtc") == 0) {
    handle_api_rtc_get(c);
    return;
  }

  if (strcmp(target, "/") == 0 || strcmp(target, "/index.html") == 0) {
    size_t body_len = sizeof(WEB_UI_HTML) - 1u;
    size_t hpos = 0u;
    buf_appendf(c->tx_buf, sizeof(c->tx_buf), &hpos,
                "HTTP/1.1 200 OK\r\n"
                "Content-Type: text/html; charset=utf-8\r\n"
                "Content-Length: %lu\r\n"
                "Connection: close\r\n"
                "\r\n",
                (unsigned long)body_len);
    c->tx_len = hpos;
    c->tx_sent = 0u;
    c->static_ptr = (const uint8_t *)WEB_UI_HTML;
    c->static_len = body_len;
    c->static_sent = 0u;
    c->state = HTTP_STATE_SEND_STATIC;
    return;
  }

  if (strcmp(target, "/api/folders") == 0) {
    handle_api_folders(c);
    return;
  }

  /* Match /api/folders/<folder>/photos */
  const char *api_prefix = "/api/folders/";
  size_t api_prefix_len = strlen(api_prefix);
  if (strncmp(target, api_prefix, api_prefix_len) == 0) {
    const char *rest = target + api_prefix_len;
    const char *slash = strchr(rest, '/');
    if (slash != NULL && strcmp(slash, "/photos") == 0) {
      size_t flen = (size_t)(slash - rest);
      if (flen > 0u && flen < PHOTO_FOLDER_NAME_MAX) {
        char folder[PHOTO_FOLDER_NAME_MAX];
        memcpy(folder, rest, flen);
        folder[flen] = '\0';
        handle_api_folder_photos(c, folder, query);
        return;
      }
      send_error_response(c, 400, "Bad Request", "Invalid folder name\n");
      return;
    }
  }

  /* Match /photos/<folder>/<filename> */
  const char *photo_prefix = "/photos/";
  size_t photo_prefix_len = strlen(photo_prefix);
  if (strncmp(target, photo_prefix, photo_prefix_len) == 0) {
    const char *rest = target + photo_prefix_len;
    const char *slash = strchr(rest, '/');
    if (slash != NULL && strchr(slash + 1, '/') == NULL) {
      size_t flen = (size_t)(slash - rest);
      const char *fname = slash + 1;
      if (flen > 0u && flen < PHOTO_FOLDER_NAME_MAX && fname[0] != '\0') {
        char folder[PHOTO_FOLDER_NAME_MAX];
        memcpy(folder, rest, flen);
        folder[flen] = '\0';
        handle_photo_file(c, folder, fname, query);
        return;
      }
      send_error_response(c, 400, "Bad Request", "Invalid photo path\n");
      return;
    }
  }

  send_error_response(c, 404, "Not Found", "Not found\n");
}

static bool feed_request_bytes(http_conn_t *c, struct pbuf *p) {
  for (struct pbuf *q = p; q != NULL; q = q->next) {
    const char *data = (const char *)q->payload;
    for (u16_t i = 0u; i < q->len; i++) {
      char ch = data[i];

      /* Capture first request line only */
      if (!c->req_line_done) {
        if (ch == '\r') {
          /* ignore CR in line */
        } else if (ch == '\n') {
          c->req_line[c->req_line_len] = '\0';
          c->req_line_done = true;
        } else if (c->req_line_len + 1u < sizeof(c->req_line)) {
          c->req_line[c->req_line_len++] = ch;
        } else {
          c->req_line_overflow = true;
        }
      }

      /* Detect end of HTTP headers (\r\n\r\n or \n\n) */
      if (ch == '\r') {
        if (c->crlf_state == 0u || c->crlf_state == 2u) {
          c->crlf_state++;
        } else {
          c->crlf_state = 1u;
        }
      } else if (ch == '\n') {
        if (c->crlf_state == 1u || c->crlf_state == 3u) {
          c->crlf_state++;
        } else {
          c->crlf_state = (c->crlf_state == 0u) ? 2u : 4u;
        }
        if (c->crlf_state >= 4u) {
          return true;
        }
      } else {
        c->crlf_state = 0u;
      }
    }
  }
  return false;
}

static err_t http_recv_cb(void *arg, struct tcp_pcb *pcb, struct pbuf *p,
                          err_t err) {
  http_conn_t *c = (http_conn_t *)arg;
  if (c == NULL || !c->in_use) {
    if (p != NULL) {
      pbuf_free(p);
    }
    if (pcb != NULL) {
      tcp_abort(pcb);
    }
    return ERR_ABRT;
  }

  if (err != ERR_OK || p == NULL) {
    if (p != NULL) {
      pbuf_free(p);
    }
    conn_try_close(c);
    return ERR_OK;
  }

  c->idle_ticks = 0u;
  tcp_recved(pcb, p->tot_len);

  if (c->state != HTTP_STATE_RECV_REQ) {
    pbuf_free(p);
    return ERR_OK;
  }

  bool headers_done = feed_request_bytes(c, p);
  pbuf_free(p);

  if (headers_done) {
    dispatch_request(c);
    return pump_tx(c);
  }
  return ERR_OK;
}

static err_t http_sent_cb(void *arg, struct tcp_pcb *pcb, u16_t len) {
  (void)pcb;
  (void)len;
  http_conn_t *c = (http_conn_t *)arg;
  if (c == NULL || !c->in_use) {
    return ERR_OK;
  }
  c->idle_ticks = 0u;
  if (c->state == HTTP_STATE_SEND_STATIC || c->state == HTTP_STATE_SEND_BUF ||
      c->state == HTTP_STATE_SEND_FILE) {
    return pump_tx(c);
  }
  return ERR_OK;
}

static err_t http_poll_cb(void *arg, struct tcp_pcb *pcb) {
  (void)pcb;
  http_conn_t *c = (http_conn_t *)arg;
  if (c == NULL || !c->in_use) {
    return ERR_OK;
  }

  if (c->state == HTTP_STATE_CLOSING) {
    if (++c->idle_ticks >= HTTP_IDLE_TIMEOUT_TICKS) {
      conn_abort(c);
      return ERR_ABRT;
    }
    conn_try_close(c);
    return ERR_OK;
  }

  if (c->state == HTTP_STATE_SEND_STATIC || c->state == HTTP_STATE_SEND_BUF ||
      c->state == HTTP_STATE_SEND_FILE) {
    if (pump_tx(c) == ERR_ABRT) {
      return ERR_ABRT;
    }
    if (!c->in_use) {
      return ERR_OK;
    }
  }

  if (++c->idle_ticks >= HTTP_IDLE_TIMEOUT_TICKS) {
    conn_abort(c);
    return ERR_ABRT;
  }
  return ERR_OK;
}

static void http_err_cb(void *arg, err_t err) {
  (void)err;
  http_conn_t *c = (http_conn_t *)arg;
  if (c != NULL) {
    /* PCB is already freed by lwIP when err callback fires */
    c->pcb = NULL;
    conn_close_file(c);
    c->in_use = false;
  }
}

static err_t http_accept_cb(void *arg, struct tcp_pcb *newpcb, err_t err) {
  (void)arg;
  if (err != ERR_OK || newpcb == NULL) {
    return ERR_VAL;
  }

  http_conn_t *slot = NULL;
  for (size_t i = 0u; i < WEB_MAX_CONNECTIONS; i++) {
    if (!g_conns[i].in_use) {
      slot = &g_conns[i];
      break;
    }
  }

  if (slot == NULL) {
    tcp_abort(newpcb);
    return ERR_ABRT;
  }

  memset(slot, 0, sizeof(*slot));
  slot->in_use = true;
  slot->pcb = newpcb;
  slot->state = HTTP_STATE_RECV_REQ;

  tcp_setprio(newpcb, TCP_PRIO_MIN);
  tcp_arg(newpcb, slot);
  tcp_recv(newpcb, http_recv_cb);
  tcp_sent(newpcb, http_sent_cb);
  tcp_err(newpcb, http_err_cb);
  tcp_poll(newpcb, http_poll_cb, HTTP_POLL_INTERVAL_2S);

  return ERR_OK;
}

bool web_server_start(void) {
  if (g_listen_pcb != NULL) {
    return true;
  }

  memset(g_conns, 0, sizeof(g_conns));

  struct tcp_pcb *pcb = tcp_new();
  if (pcb == NULL) {
    printf("Error: tcp_new failed for HTTP server.\n");
    return false;
  }

  ip_set_option(pcb, SOF_REUSEADDR);
  err_t err = tcp_bind(pcb, IP_ADDR_ANY, WEB_SERVER_PORT);
  if (err != ERR_OK) {
    printf("Error: tcp_bind port %d failed (%d).\n", WEB_SERVER_PORT, err);
    tcp_close(pcb);
    return false;
  }

  g_listen_pcb = tcp_listen_with_backlog(pcb, WEB_MAX_CONNECTIONS);
  if (g_listen_pcb == NULL) {
    printf("Error: tcp_listen failed.\n");
    tcp_close(pcb);
    return false;
  }

  tcp_accept(g_listen_pcb, http_accept_cb);
  printf("HTTP server listening on port %d.\n", WEB_SERVER_PORT);
  return true;
}

void web_server_stop(void) {
  if (g_listen_pcb != NULL) {
    tcp_accept(g_listen_pcb, NULL);
    tcp_close(g_listen_pcb);
    g_listen_pcb = NULL;
  }

  for (size_t i = 0u; i < WEB_MAX_CONNECTIONS; i++) {
    if (g_conns[i].in_use) {
      conn_abort(&g_conns[i]);
    }
  }
}

bool web_server_is_running(void) { return g_listen_pcb != NULL; }
