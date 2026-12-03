idf_component_register(SRCS "temp-monitor.c" "dht11.c" "history.c" "server.c"
                            "servo.c" "wifi.c"
                    INCLUDE_DIRS "."
                    PRIV_REQUIRES esp_driver_gpio esp_driver_rmt esp_driver_ledc
                                  esp_wifi esp_netif esp_event esp_http_server
                                  esp_pm esp_timer
                    EMBED_TXTFILES "dashboard.html")
