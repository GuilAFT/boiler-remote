idf_component_register(SRCS "temp-monitor.c" "dht11.c" "history.c"
                    INCLUDE_DIRS "."
                    PRIV_REQUIRES esp_driver_gpio esp_driver_rmt esp_timer)
