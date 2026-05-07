idf_component_register(SRCS "mqtt_app.c" "wifi_app.c" "main.c"
                            "memory_utils.c"
                            "led_control.c"
                            "i2s_mic.c"
                            "i2s_spk.c"
                            # "audio_data.c"
                            "wake_word_detector.c"
                    INCLUDE_DIRS "."
                    REQUIRES driver esp-sr
                              mqtt
                              cjson
                              nvs_flash
                              esp_netif
                              esp_wifi
                              esp_event)