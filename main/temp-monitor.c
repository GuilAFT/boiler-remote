#include "config.h"
#include "dht11.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "history.h"
#include "server.h"
#include "servo.h"
#include "wifi.h"

#define delay(time) vTaskDelay(pdMS_TO_TICKS(time))

static const char *TAG = "main";

static dht11_handle_t dht;
static TaskHandle_t main_task;

static void on_dht11(esp_err_t err, const dht11_reading_t *reading, void *arg) {
  if (reading)
    *(dht11_reading_t *)arg = *reading;
  xTaskNotify(main_task, reading != NULL, eSetValueWithOverwrite);
}

static bool read_dht11(dht11_reading_t *out) {
  if (dht11_read(dht, on_dht11, out) != ESP_OK)
    return false;

  uint32_t ok = 0;
  xTaskNotifyWait(0, UINT32_MAX, &ok, portMAX_DELAY);
  return ok;
}

static void sample_if_due(void) {
  int64_t now = clock_now_us();
  if (!history_sample_due(now))
    return;

  dht11_reading_t reading;
  bool ok = read_dht11(&reading);
  for (int i = 1; i < DHT11_ATTEMPTS && !ok; i++) {
    delay(1500);
    ok = read_dht11(&reading);
  }

  history_record(now, ok ? &reading : NULL);
}

static void power_save_start(void) {
  esp_pm_config_t pm = {
      .max_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,
      .min_freq_mhz = CONFIG_XTAL_FREQ,
      .light_sleep_enable = true,
  };
  ESP_ERROR_CHECK(esp_pm_configure(&pm));
}

void app_main(void) {
  main_task = xTaskGetCurrentTaskHandle();
  power_save_start();
  history_init();
  servo_init();
  ESP_ERROR_CHECK(dht11_new(DHT11_GPIO, &dht));
  wifi_start();
  server_start();

  while (1) {
    sample_if_due();

    int64_t wait_us = history_next_due_us() - clock_now_us();
    if (wait_us < 1000000)
      wait_us = 1000000;
    ESP_LOGI(TAG, "next reading in %lld s", wait_us / 1000000);
    delay(wait_us / 1000);
  }
}
