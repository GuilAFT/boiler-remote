#include "history.h"

#include <stdlib.h>
#include <string.h>

#include "config.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#define MAGIC 0xB0113D1Eu
#define INTERVAL_US ((int64_t)SAMPLE_INTERVAL_S * 1000000)
#define DUE_SLACK_US (5 * 1000000LL)

typedef struct {
  uint32_t magic;
  uint32_t interval_s;
  uint32_t len;
  uint32_t total;
  int64_t t0_us;
  dht11_reading_t buf[HISTORY_LEN];
} store_t;

static RTC_NOINIT_ATTR store_t store;

static SemaphoreHandle_t lock;
static StaticSemaphore_t lock_buf;

static const char *TAG = "history";

static int64_t slot_time_us(uint32_t slot) {
  return store.t0_us + (int64_t)slot * INTERVAL_US;
}

void history_init(void) {
  lock = xSemaphoreCreateMutexStatic(&lock_buf);

  esp_reset_reason_t reason = esp_reset_reason();
  bool valid = reason != ESP_RST_POWERON && store.magic == MAGIC &&
               store.interval_s == SAMPLE_INTERVAL_S &&
               store.len == HISTORY_LEN;

  if (valid && store.total > 0)
    valid = slot_time_us(store.total - 1) <= clock_now_us() + DUE_SLACK_US;

  if (valid) {
    ESP_LOGI(TAG, "%lu readings in RTC RAM", (unsigned long)store.total);
    return;
  }

  memset(&store, 0, sizeof(store));
  store.magic = MAGIC;
  store.interval_s = SAMPLE_INTERVAL_S;
  store.len = HISTORY_LEN;
  ESP_LOGW(TAG, "history cleared (reset reason %d)", reason);
}

int64_t history_next_due_us(void) {
  return store.total == 0 ? clock_now_us() : slot_time_us(store.total);
}

bool history_sample_due(int64_t now_us) {
  return now_us >= history_next_due_us() - DUE_SLACK_US;
}

void history_record(int64_t now_us, const dht11_reading_t *reading) {
  const dht11_reading_t failed = {.temp = HISTORY_INVALID_TEMP, .hum = 0};

  xSemaphoreTake(lock, portMAX_DELAY);

  uint32_t slot = 0;
  if (store.total == 0) {
    store.t0_us = now_us;
  } else {
    int64_t s = (now_us - store.t0_us + INTERVAL_US / 2) / INTERVAL_US;
    slot = s < store.total ? store.total : (uint32_t)s;

    uint32_t from = store.total;
    if (slot - from > HISTORY_LEN)
      from = slot - HISTORY_LEN;
    for (uint32_t i = from; i < slot; i++)
      store.buf[i % HISTORY_LEN] = failed;
  }

  store.buf[slot % HISTORY_LEN] = reading ? *reading : failed;
  store.total = slot + 1;

  xSemaphoreGive(lock);

  if (reading)
    ESP_LOGI(TAG, "slot %lu: %d C, %u %%", (unsigned long)slot, reading->temp,
             reading->hum);
  else
    ESP_LOGW(TAG, "slot %lu: failed", (unsigned long)slot);
}

bool history_snapshot(history_snapshot_t *out) {
  xSemaphoreTake(lock, portMAX_DELAY);

  uint32_t n = store.total < HISTORY_LEN ? store.total : HISTORY_LEN;
  uint32_t first = store.total - n;

  out->count = n;
  out->newest_us = n ? slot_time_us(store.total - 1) : 0;
  out->readings = malloc((n ? n : 1) * sizeof(dht11_reading_t));

  if (out->readings) {
    for (uint32_t i = 0; i < n; i++)
      out->readings[i] = store.buf[(first + i) % HISTORY_LEN];
  }

  xSemaphoreGive(lock);
  return out->readings != NULL;
}
