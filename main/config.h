#pragma once

#include "driver/gpio.h"

#define DHT11_GPIO GPIO_NUM_27
#define DHT11_ATTEMPTS 3

#define SAMPLE_INTERVAL_S (5 * 60)
#define HISTORY_LEN 2880 // 10 days

// calibrate with: curl -X POST 'http://boiler-maldito.local/boiler?us=1500'
#define SERVO_GPIO GPIO_NUM_26
#define SERVO_US_AT_MIN 500
#define SERVO_US_AT_MAX 2500
#define SERVO_STEP_US 20
#define SERVO_HOLD_MS 1500

#define HOSTNAME "boiler-maldito"
#define STA_TIMEOUT_S 20
#define STA_RETRY_S 60

#define AP_SSID "boiler-maldito"
#define AP_PASSWORD "boilermaldito"
#define AP_CHANNEL 6

#define AWAKE_AFTER_REQUEST_S 30
