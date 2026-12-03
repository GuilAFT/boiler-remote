#include "dht11.h"

#include <stdatomic.h>
#include <stdlib.h>

#include "driver/rmt_rx.h"
#include "esp_log.h"
#include "esp_timer.h"

#define START_SIGNAL_US 30000
#define FRAME_US 10000

static const char *TAG = "dht11";

struct dht11 {
  gpio_num_t gpio;
  rmt_channel_handle_t rx_channel;
  esp_timer_handle_t timer;
  atomic_bool busy;
  bool receiving;
  volatile size_t num_symbols;
  dht11_cb_t cb;
  void *cb_arg;
  rmt_symbol_word_t symbols[48];
};

static bool IRAM_ATTR on_rmt_rx_done(rmt_channel_handle_t channel,
                                     const rmt_rx_done_event_data_t *edata,
                                     void *user_ctx) {
  dht11_handle_t dht = user_ctx;
  dht->num_symbols = edata->num_symbols;
  return false;
}

static esp_err_t decode(dht11_handle_t dht, dht11_reading_t *out) {
  if (dht->num_symbols == 0) {
    ESP_LOGW(TAG, "timeout");
    return ESP_ERR_TIMEOUT;
  }

  if (dht->num_symbols < 42) {
    ESP_LOGW(TAG, "short frame: %d symbols", (int)dht->num_symbols);
    return ESP_ERR_INVALID_SIZE;
  }

  uint8_t data[5] = {0};

  for (size_t i = 0; i < 40; i++) {
    data[i / 8] = (data[i / 8] << 1) | (dht->symbols[i + 2].duration0 > 50);
  }

  if ((uint8_t)(data[0] + data[1] + data[2] + data[3]) != data[4]) {
    ESP_LOGW(TAG, "bad checksum");
    return ESP_ERR_INVALID_CRC;
  }

  ESP_LOGD(TAG, "temp: %d.%d C, humidity: %d.%d %%", data[2], data[3], data[0],
           data[1]);

  out->temp = (int8_t)data[2];
  out->hum = data[0];
  return ESP_OK;
}

static void finish(dht11_handle_t dht, esp_err_t err) {
  rmt_disable(dht->rx_channel);
  gpio_set_level(dht->gpio, 1);

  dht11_reading_t reading;
  if (err == ESP_OK)
    err = decode(dht, &reading);

  dht11_cb_t cb = dht->cb;
  void *arg = dht->cb_arg;
  atomic_store(&dht->busy, false);

  cb(err, err == ESP_OK ? &reading : NULL, arg);
}

static void on_timer(void *arg) {
  dht11_handle_t dht = arg;

  if (dht->receiving) {
    dht->receiving = false;
    finish(dht, ESP_OK);
    return;
  }

  rmt_receive_config_t rx_config = {
      .signal_range_min_ns = 1000,
      .signal_range_max_ns = 100000,
  };

  dht->num_symbols = 0;
  esp_err_t err = rmt_receive(dht->rx_channel, dht->symbols,
                              sizeof(dht->symbols), &rx_config);

  gpio_set_level(dht->gpio, 1);

  if (err != ESP_OK) {
    finish(dht, err);
    return;
  }

  dht->receiving = true;
  esp_timer_start_once(dht->timer, FRAME_US);
}

esp_err_t dht11_new(gpio_num_t gpio, dht11_handle_t *ret) {
  dht11_handle_t dht = calloc(1, sizeof(*dht));
  if (!dht)
    return ESP_ERR_NO_MEM;

  dht->gpio = gpio;

  esp_timer_create_args_t timer_args = {
      .callback = on_timer,
      .arg = dht,
      .name = "dht11",
  };

  esp_err_t err = esp_timer_create(&timer_args, &dht->timer);
  if (err != ESP_OK)
    goto fail;

  rmt_rx_channel_config_t config = {.gpio_num = gpio,
                                    .clk_src = RMT_CLK_SRC_DEFAULT,
                                    .resolution_hz = 1000000,
                                    .mem_block_symbols = 64};

  err = rmt_new_rx_channel(&config, &dht->rx_channel);
  if (err != ESP_OK)
    goto fail;

  rmt_rx_event_callbacks_t callbacks = {
      .on_recv_done = on_rmt_rx_done,
  };

  err = rmt_rx_register_event_callbacks(dht->rx_channel, &callbacks, dht);
  if (err != ESP_OK)
    goto fail;

  gpio_set_direction(gpio, GPIO_MODE_INPUT_OUTPUT_OD);
  gpio_set_pull_mode(gpio, GPIO_PULLUP_ONLY);
  gpio_set_level(gpio, 1);

  *ret = dht;
  return ESP_OK;

fail:
  dht11_del(dht);
  return err;
}

void dht11_del(dht11_handle_t dht) {
  if (!dht)
    return;
  if (dht->timer)
    esp_timer_delete(dht->timer);
  if (dht->rx_channel)
    rmt_del_channel(dht->rx_channel);
  free(dht);
}

esp_err_t dht11_read(dht11_handle_t dht, dht11_cb_t cb, void *arg) {
  if (atomic_exchange(&dht->busy, true))
    return ESP_ERR_INVALID_STATE;

  esp_err_t err = rmt_enable(dht->rx_channel);
  if (err != ESP_OK) {
    atomic_store(&dht->busy, false);
    return err;
  }

  dht->cb = cb;
  dht->cb_arg = arg;
  dht->receiving = false;

  // Start signal to be hold for at least 18ms
  gpio_set_level(dht->gpio, 0);
  esp_timer_start_once(dht->timer, START_SIGNAL_US);

  return ESP_OK;
}
