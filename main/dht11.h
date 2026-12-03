#pragma once

#include <stdint.h>

#include "driver/gpio.h"
#include "esp_err.h"

typedef struct dht11 *dht11_handle_t;

typedef struct {
  int8_t temp; // °C
  uint8_t hum; // %
} dht11_reading_t;

// Runs in the esp_timer task, so don't block in here.
// reading is NULL when err != ESP_OK (ESP_ERR_TIMEOUT, ESP_ERR_INVALID_SIZE or
// ESP_ERR_INVALID_CRC).
typedef void (*dht11_cb_t)(esp_err_t err, const dht11_reading_t *reading,
                           void *arg);

esp_err_t dht11_new(gpio_num_t gpio, dht11_handle_t *ret);
void dht11_del(dht11_handle_t dht); // not while a read is running

// Returns right away, cb gets the result ~40 ms later. One read at a time
// (ESP_ERR_INVALID_STATE if one is already running). The sensor needs ~1 s
// between reads.
esp_err_t dht11_read(dht11_handle_t dht, dht11_cb_t cb, void *arg);
