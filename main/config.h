#pragma once

#include "driver/gpio.h"

#define DHT11_GPIO GPIO_NUM_27
#define DHT11_ATTEMPTS 3

#define SAMPLE_INTERVAL_S (5 * 60)
#define HISTORY_LEN 2880 // 10 days

#define HOSTNAME "boiler-maldito"
#define STA_TIMEOUT_S 20
#define STA_RETRY_S 60

#define AP_SSID "boiler-maldito"
#define AP_PASSWORD "boilermaldito"
#define AP_CHANNEL 6
