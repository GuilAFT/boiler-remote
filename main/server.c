#include "server.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"
#include "esp_http_server.h"
#include "history.h"
#include "servo.h"
#include "wifi.h"

extern const char dashboard_html[] asm("_binary_dashboard_html_start");

static void touch(void) { wifi_stay_awake(AWAKE_AFTER_REQUEST_S * 1000); }

static struct {
  httpd_req_t *req;
  size_t len;
  esp_err_t err;
  char buf[1024];
} out;

static void out_flush(void) {
  if (out.err == ESP_OK && out.len > 0)
    out.err = httpd_resp_send_chunk(out.req, out.buf, out.len);
  out.len = 0;
}

static void out_printf(const char *fmt, ...) {
  if (sizeof(out.buf) - out.len < 128)
    out_flush();

  va_list args;
  va_start(args, fmt);
  int n = vsnprintf(out.buf + out.len, sizeof(out.buf) - out.len, fmt, args);
  va_end(args);

  if (n > 0)
    out.len += (size_t)n < sizeof(out.buf) - out.len
                   ? (size_t)n
                   : sizeof(out.buf) - out.len - 1;
}

static bool out_begin(httpd_req_t *req, const char *type,
                      history_snapshot_t *snap) {
  touch();
  if (!history_snapshot(snap)) {
    httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "out of memory");
    return false;
  }

  out.req = req;
  out.len = 0;
  out.err = ESP_OK;
  httpd_resp_set_type(req, type);
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return true;
}

static esp_err_t out_end(history_snapshot_t *snap) {
  free(snap->readings);
  out_flush();
  if (out.err == ESP_OK)
    out.err = httpd_resp_send_chunk(out.req, NULL, 0);
  return out.err;
}

static int64_t newest_age_s(const history_snapshot_t *snap) {
  return (clock_now_us() - snap->newest_us) / 1000000;
}

static esp_err_t data_json_get(httpd_req_t *req) {
  history_snapshot_t snap;
  if (!out_begin(req, "application/json", &snap))
    return ESP_OK;

  out_printf("{\"interval_s\":%d,\"capacity\":%d,", SAMPLE_INTERVAL_S,
             HISTORY_LEN);
  if (snap.count)
    out_printf("\"newest_age_s\":%lld,", (long long)newest_age_s(&snap));
  else
    out_printf("\"newest_age_s\":null,");

  out_printf("\"temp\":[");
  for (uint32_t i = 0; i < snap.count; i++) {
    const char *sep = i ? "," : "";
    if (snap.readings[i].temp == HISTORY_INVALID_TEMP)
      out_printf("%snull", sep);
    else
      out_printf("%s%d", sep, snap.readings[i].temp);
  }

  out_printf("],\"hum\":[");
  for (uint32_t i = 0; i < snap.count; i++) {
    const char *sep = i ? "," : "";
    if (snap.readings[i].temp == HISTORY_INVALID_TEMP)
      out_printf("%snull", sep);
    else
      out_printf("%s%u", sep, snap.readings[i].hum);
  }
  out_printf("]}");

  return out_end(&snap);
}

static esp_err_t data_csv_get(httpd_req_t *req) {
  history_snapshot_t snap;
  if (!out_begin(req, "text/csv", &snap))
    return ESP_OK;

  httpd_resp_set_hdr(req, "Content-Disposition",
                     "attachment; filename=\"boiler.csv\"");

  out_printf("seconds_ago,temp_c,humidity_pct\n");
  int64_t newest_age = snap.count ? newest_age_s(&snap) : 0;
  for (uint32_t i = 0; i < snap.count; i++) {
    long long age =
        newest_age + (long long)(snap.count - 1 - i) * SAMPLE_INTERVAL_S;
    if (snap.readings[i].temp == HISTORY_INVALID_TEMP)
      out_printf("%lld,,\n", age);
    else
      out_printf("%lld,%d,%u\n", age, snap.readings[i].temp,
                 snap.readings[i].hum);
  }

  return out_end(&snap);
}

static esp_err_t index_get(httpd_req_t *req) {
  touch();
  httpd_resp_set_type(req, "text/html; charset=utf-8");
  return httpd_resp_send(req, dashboard_html, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t boiler_send(httpd_req_t *req) {
  char json[64];
  int pos = servo_pos(), us = servo_us();
  const char *moving = servo_busy() ? "true" : "false";
  if (pos < 0)
    snprintf(json, sizeof(json), "{\"pos\":null,\"us\":null,\"moving\":%s}",
             moving);
  else
    snprintf(json, sizeof(json), "{\"pos\":%d,\"us\":%d,\"moving\":%s}", pos,
             us, moving);

  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_sendstr(req, json);
}

static esp_err_t boiler_get(httpd_req_t *req) {
  touch();
  return boiler_send(req);
}

static bool query_int(const char *query, const char *key, int *out) {
  char val[8], *end;
  if (httpd_query_key_value(query, key, val, sizeof(val)) != ESP_OK)
    return false;
  long v = strtol(val, &end, 10);
  if (end == val || *end)
    return false;
  *out = (int)v;
  return true;
}

static esp_err_t boiler_post(httpd_req_t *req) {
  touch();
  char query[32] = "";
  httpd_req_get_url_query_str(req, query, sizeof(query));

  int v;
  if (query_int(query, "pos", &v))
    servo_set_pos(v);
  else if (query_int(query, "us", &v))
    servo_set_us(v);
  else
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
                               "use ?pos=0..100 or ?us=500..2500");

  return boiler_send(req);
}

void server_start(void) {
  httpd_handle_t httpd;
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.stack_size = 6144;
  config.lru_purge_enable = true;
  ESP_ERROR_CHECK(httpd_start(&httpd, &config));

  const httpd_uri_t routes[] = {
      {.uri = "/", .method = HTTP_GET, .handler = index_get},
      {.uri = "/data.json", .method = HTTP_GET, .handler = data_json_get},
      {.uri = "/data.csv", .method = HTTP_GET, .handler = data_csv_get},
      {.uri = "/boiler", .method = HTTP_GET, .handler = boiler_get},
      {.uri = "/boiler", .method = HTTP_POST, .handler = boiler_post},
  };
  for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); i++)
    ESP_ERROR_CHECK(httpd_register_uri_handler(httpd, &routes[i]));
}
