idf_component_register(SRCS "main.cpp" "ses.cpp" "rtc.cpp" "kayit.cpp" "ekran_tft.cpp" "../../nova_live/ekran.cpp"
                       INCLUDE_DIRS "."
                       REQUIRES esp_peer esp_libsrtp esp_audio_codec esp_wifi esp_netif esp_event nvs_flash
                                esp_http_client esp_http_server esp-tls json esp_driver_i2s esp_driver_gpio esp_driver_spi
                                esp_timer app_update mbedtls mdns)
