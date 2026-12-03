#include "dht11.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define DHT11_GPIO GPIO_NUM_27

#define delay(time) vTaskDelay(pdMS_TO_TICKS(time))

static void on_dht11(esp_err_t err, const dht11_reading_t *reading, void *arg) {
  if (reading)
    ESP_LOGI("main", "%d C, %u %%", reading->temp, reading->hum);
}

void app_main(void) {
  dht11_handle_t dht;
  ESP_ERROR_CHECK(dht11_new(DHT11_GPIO, &dht));

  while (1) {
    dht11_read(dht, on_dht11, NULL);
    delay(2000);
  }
}
