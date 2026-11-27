#include "driver/gpio.h"
#include "driver/rmt_rx.h"
#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define DHT11_GPIO GPIO_NUM_19

#define delay(time) vTaskDelay(pdMS_TO_TICKS(time))

static rmt_channel_handle_t rx_channel;

static rmt_symbol_word_t symbols[48];

static bool IRAM_ATTR on_rmt_rx_done(rmt_channel_handle_t channel,
                                     const rmt_rx_done_event_data_t *edata,
                                     void *user_ctx) {
  BaseType_t high_task_woken = pdFALSE;

  xTaskNotifyFromISR((TaskHandle_t)user_ctx, edata->num_symbols,
                     eSetValueWithOverwrite, &high_task_woken);

  return high_task_woken == pdTRUE;
}

static void init_rmt(TaskHandle_t task_handle) {
  rmt_rx_channel_config_t config = {.gpio_num = DHT11_GPIO,
                                    .clk_src = RMT_CLK_SRC_DEFAULT,
                                    .resolution_hz = 1000000,
                                    .mem_block_symbols = 64};

  ESP_ERROR_CHECK(rmt_new_rx_channel(&config, &rx_channel));

  rmt_rx_event_callbacks_t callbacks = {
      .on_recv_done = on_rmt_rx_done,
  };

  ESP_ERROR_CHECK(
      rmt_rx_register_event_callbacks(rx_channel, &callbacks, task_handle));

  ESP_ERROR_CHECK(rmt_enable(rx_channel));
  gpio_set_direction(DHT11_GPIO, GPIO_MODE_INPUT_OUTPUT_OD);
  gpio_set_pull_mode(DHT11_GPIO, GPIO_PULLUP_ONLY);
  gpio_set_level(DHT11_GPIO, 1);
}

static void get_temp(void) {

  rmt_receive_config_t rx_config = {
      .signal_range_min_ns = 1000,
      .signal_range_max_ns = 100000,
  };

  // Start signal to be hold for at least 18ms
  gpio_set_level(DHT11_GPIO, 0);
  delay(30);

  ESP_ERROR_CHECK(
      rmt_receive(rx_channel, symbols, sizeof(symbols), &rx_config));

  gpio_set_level(DHT11_GPIO, 1);

  uint32_t num_symbols = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(100));
  if (num_symbols == 0) {
    ESP_LOGW("dht11", "timeout");
    ESP_ERROR_CHECK(rmt_disable(rx_channel));
    ESP_ERROR_CHECK(rmt_enable(rx_channel));
    ulTaskNotifyTake(pdTRUE, 0);
    return;
  }

  if (num_symbols == 0) {
    ESP_LOGW("dht11", "timeout");
    ESP_ERROR_CHECK(rmt_disable(rx_channel));
    ESP_ERROR_CHECK(rmt_enable(rx_channel));
    ulTaskNotifyTake(pdTRUE, 0);
    return;
  }

  if (num_symbols < 42) {
    ESP_LOGW("dht11", "frame curto: %d simbolos", (int)num_symbols);
    return;
  }

  uint8_t data[5] = {0};

  for (size_t i = 0; i < 40; i++) {
    data[i / 8] = (data[i / 8] << 1) | (symbols[i + 2].duration0 > 50);
  }

  if ((uint8_t)(data[0] + data[1] + data[2] + data[3]) != data[4]) {
    ESP_LOGW("dht11", "checksum invalido");
    return;
  }

  ESP_LOGI("dht11", "temp: %d.%d C, umidade: %d.%d %%", data[2], data[3],
           data[0], data[1]);
}

void app_main(void) {
  init_rmt(xTaskGetCurrentTaskHandle());

  while (1) {
    gpio_set_level(DHT11_GPIO, 0);

    get_temp();

    delay(2000);
  }
}
