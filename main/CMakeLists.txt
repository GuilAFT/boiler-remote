idf_component_register(SRCS "temp-monitor.c" "dht11.c" "history.c" "wifi.c"
                    INCLUDE_DIRS "."
                    PRIV_REQUIRES esp_driver_gpio esp_driver_rmt esp_wifi esp_netif
                                  esp_event esp_timer)
