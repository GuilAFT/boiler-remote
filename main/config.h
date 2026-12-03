#pragma once

#include "driver/gpio.h"

#define DHT11_GPIO GPIO_NUM_27
#define DHT11_ATTEMPTS 3

#define SAMPLE_INTERVAL_S (5 * 60)
#define HISTORY_LEN 2880 // 10 days
