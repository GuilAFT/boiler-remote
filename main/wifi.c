#include "wifi.h"

#include <string.h>

#include "config.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "mdns.h"
#include "wifi_secrets.h"

#define GOT_IP BIT0
#define STA_RECONNECT_S 5

static const char *TAG = "wifi";

static EventGroupHandle_t events;
static esp_timer_handle_t reconnect_timer, doze_timer;
static volatile bool ap_up;
static SemaphoreHandle_t ps_lock;

static void reconnect(void *arg) { esp_wifi_connect(); }

static void doze(void *arg) {
  xSemaphoreTake(ps_lock, portMAX_DELAY);
  if (!ap_up && !esp_timer_is_active(doze_timer))
    esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
  xSemaphoreGive(ps_lock);
}

void wifi_stay_awake(uint32_t ms) {
  if (ap_up)
    return;

  xSemaphoreTake(ps_lock, portMAX_DELAY);
  uint64_t until = esp_timer_get_time() + ms * 1000ULL, expiry;
  if (esp_timer_get_expiry_time(doze_timer, &expiry) != ESP_OK ||
      expiry < until) {
    esp_timer_stop(doze_timer);
    esp_wifi_set_ps(WIFI_PS_NONE);
    esp_timer_start_once(doze_timer, ms * 1000ULL);
  }
  xSemaphoreGive(ps_lock);
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data) {
  if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
    ip_event_got_ip_t *got = data;
    ESP_LOGI(TAG, "connected: http://" IPSTR " or http://%s.local",
             IP2STR(&got->ip_info.ip), HOSTNAME);
    xEventGroupSetBits(events, GOT_IP);

    if (ap_up) {
      ESP_LOGI(TAG, "shutting down \"%s\"", AP_SSID);
      ap_up = false;
      esp_wifi_set_mode(WIFI_MODE_STA);
      esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
    }
  } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
    esp_wifi_connect();
  } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
    xEventGroupClearBits(events, GOT_IP);
    esp_timer_stop(reconnect_timer);
    esp_timer_start_once(reconnect_timer,
                         (ap_up ? STA_RETRY_S : STA_RECONNECT_S) * 1000000ULL);
  }
}

static void start_fallback_ap(void) {
  ESP_LOGW(TAG, "couldn't join \"%s\", starting \"%s\"", WIFI_SSID, AP_SSID);
  ap_up = true;
  esp_timer_stop(doze_timer);
  esp_wifi_stop();

  wifi_config_t config = {
      .ap =
          {
              .ssid = AP_SSID,
              .ssid_len = strlen(AP_SSID),
              .password = AP_PASSWORD,
              .channel = AP_CHANNEL,
              .max_connection = 4,
              .authmode =
                  strlen(AP_PASSWORD) ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN,
          },
  };

  ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
  ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &config));
  ESP_ERROR_CHECK(esp_wifi_start());
  ESP_LOGI(TAG, "AP \"%s\" up: http://192.168.4.1", AP_SSID);
}

void wifi_start(void) {
  events = xEventGroupCreate();
  ps_lock = xSemaphoreCreateMutex();

  const esp_timer_create_args_t reconnect_args = {.callback = reconnect,
                                                  .name = "wifi_reconnect"};
  const esp_timer_create_args_t doze_args = {.callback = doze,
                                             .name = "wifi_doze"};
  ESP_ERROR_CHECK(esp_timer_create(&reconnect_args, &reconnect_timer));
  ESP_ERROR_CHECK(esp_timer_create(&doze_args, &doze_timer));

  ESP_ERROR_CHECK(esp_netif_init());
  ESP_ERROR_CHECK(esp_event_loop_create_default());
  esp_netif_t *sta = esp_netif_create_default_wifi_sta();
  esp_netif_create_default_wifi_ap();
  esp_netif_set_hostname(sta, HOSTNAME);

  wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
  init.nvs_enable = 0;
  ESP_ERROR_CHECK(esp_wifi_init(&init));
  ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));

  ESP_ERROR_CHECK(
      esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL));
  ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                             on_event, NULL));

  wifi_config_t config = {
      .sta =
          {
              .ssid = WIFI_SSID,
              .password = WIFI_PASSWORD,
              .threshold.authmode = WIFI_AUTH_WPA2_PSK,
              .sae_pwe_h2e = WPA3_SAE_PWE_BOTH,
          },
  };

  ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
  ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &config));
  ESP_ERROR_CHECK(esp_wifi_start());
  ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_MIN_MODEM));

  ESP_ERROR_CHECK(mdns_init());
  mdns_hostname_set(HOSTNAME);
  mdns_service_add(NULL, "_http", "_tcp", 80, NULL, 0);

  EventBits_t bits = xEventGroupWaitBits(events, GOT_IP, pdFALSE, pdTRUE,
                                         pdMS_TO_TICKS(STA_TIMEOUT_S * 1000));
  if (!(bits & GOT_IP))
    start_fallback_ap();
}
