#include "servo.h"

#include <stdint.h>
#include <stdlib.h>

#include "config.h"
#include "driver/ledc.h"
#include "esp_attr.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define US_LIMIT_MIN 500
#define US_LIMIT_MAX 2500

#define PERIOD_MS 20
#define DUTY_BITS 14
#define LEDC_MODE LEDC_LOW_SPEED_MODE
#define LEDC_CH LEDC_CHANNEL_0

#define MAGIC 0x5E7B0113u

static const char *TAG = "servo";

static RTC_NOINIT_ATTR struct {
  uint32_t magic;
  int32_t us;
} saved;

static volatile int target_us = -1;
static volatile uint32_t requested, finished;
static int at_us = -1;
static TaskHandle_t task;
static esp_pm_lock_handle_t pm_lock;

static int clamp(int v, int lo, int hi) {
  return v < lo ? lo : v > hi ? hi : v;
}

static int div_round(int a, int b) {
  return ((a < 0) == (b < 0) ? a + b / 2 : a - b / 2) / b;
}

static void write_us(int us) {
  uint32_t duty = (uint32_t)us * (1 << DUTY_BITS) / (PERIOD_MS * 1000);
  ESP_ERROR_CHECK(ledc_set_duty(LEDC_MODE, LEDC_CH, duty));
  ESP_ERROR_CHECK(ledc_update_duty(LEDC_MODE, LEDC_CH));
}

static void servo_task(void *arg) {
  while (1) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    esp_pm_lock_acquire(pm_lock);

    uint32_t seen;
    while (1) {
      seen = requested;
      int target = target_us;
      if (at_us < 0 || abs(target - at_us) <= SERVO_STEP_US)
        at_us = target;
      else
        at_us += target > at_us ? SERVO_STEP_US : -SERVO_STEP_US;
      write_us(at_us);

      if (at_us != target)
        vTaskDelay(pdMS_TO_TICKS(PERIOD_MS));
      else if (!ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(SERVO_HOLD_MS)))
        break;
    }

    write_us(0);
    vTaskDelay(pdMS_TO_TICKS(2 * PERIOD_MS));
    finished = seen;
    esp_pm_lock_release(pm_lock);
    ESP_LOGI(TAG, "stopped at %d us", at_us);
  }
}

void servo_init(void) {
  ledc_timer_config_t timer = {
      .speed_mode = LEDC_MODE,
      .duty_resolution = DUTY_BITS,
      .timer_num = LEDC_TIMER_0,
      .freq_hz = 1000 / PERIOD_MS,
      .clk_cfg = LEDC_AUTO_CLK,
  };
  ESP_ERROR_CHECK(ledc_timer_config(&timer));

  ledc_channel_config_t channel = {
      .gpio_num = SERVO_GPIO,
      .speed_mode = LEDC_MODE,
      .channel = LEDC_CH,
      .timer_sel = LEDC_TIMER_0,
      .duty = 0,
  };
  ESP_ERROR_CHECK(ledc_channel_config(&channel));

  ESP_ERROR_CHECK(
      esp_pm_lock_create(ESP_PM_APB_FREQ_MAX, 0, "servo", &pm_lock));

  if (esp_reset_reason() != ESP_RST_POWERON && saved.magic == MAGIC &&
      saved.us >= US_LIMIT_MIN && saved.us <= US_LIMIT_MAX) {
    target_us = at_us = saved.us;
    ESP_LOGI(TAG, "back from reset at %d us", at_us);
  } else {
    saved.magic = 0;
    ESP_LOGI(TAG, "position unknown until someone picks one");
  }

  xTaskCreate(servo_task, "servo", 3072, NULL, 5, &task);
}

void servo_set_us(int us) {
  us = clamp(us, US_LIMIT_MIN, US_LIMIT_MAX);
  target_us = us;
  saved.us = us;
  saved.magic = MAGIC;
  requested++;
  xTaskNotifyGive(task);
}

void servo_set_pos(int pos) {
  int span = SERVO_US_AT_MAX - SERVO_US_AT_MIN;
  servo_set_us(SERVO_US_AT_MIN + div_round(span * clamp(pos, 0, 100), 100));
}

int servo_us(void) { return target_us; }

int servo_pos(void) {
  int us = target_us;
  if (us < 0)
    return -1;
  int span = SERVO_US_AT_MAX - SERVO_US_AT_MIN;
  return clamp(div_round((us - SERVO_US_AT_MIN) * 100, span), 0, 100);
}

bool servo_busy(void) { return requested != finished; }
