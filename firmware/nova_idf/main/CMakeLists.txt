# Nova'nın kaynakları nova_live klasöründen derlenir (tek kaynak; Arduino IDE derlemesi de aynı dosyaları kullanır).
# nova_live.ino düz C++ olarak nova_ana.cpp'den eklenir.
set(N ${CMAKE_CURRENT_LIST_DIR}/../../nova_live)
file(GLOB nova_kaynak ${N}/*.cpp ${N}/*.c)
set(nova_gerek arduino esp-sr Adafruit-ST7735-Library Adafruit-GFX-Library Adafruit_BusIO mdns bt
               esp_driver_i2s esp_driver_gpio espcoredump app_update nvs_flash fatfs json lwip mbedtls
               esp_timer esp_psram esp_partition spi_flash
               esp-tflite-micro mikro_ozellik)       # 2.9.33: özel uyandırma modeli (microWakeWord)
# WebRTC derlemesi (NOVA_RTC=1 ./derle.sh): Aşama 4'ten (2.9.20) beri konuşma WebRTC'den (tasima_rtc.cpp; yedeği yok,
# WebSocket ayrı derleme). Ortam değişkeni: bileşen gereksinimleri ayrı bir CMake geçişinde okunuyor, -D orada görünmüyor.
set(nova_lf)
if(DEFINED ENV{NOVA_RTC})
  list(APPEND nova_gerek esp_peer esp_libsrtp esp_audio_codec esp_http_client esp_ringbuf)
  if(CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY)
    set(nova_lf rtc_psram.lf)          # seçenek kapalıyken bu eşleme yanlış yere (sıfırlanmayan bölüme) düşüyordu
  endif()
endif()
idf_component_register(SRCS "nova_ana.cpp" ${nova_kaynak}
                       INCLUDE_DIRS "kimlik" ${N}
                       REQUIRES ${nova_gerek}
                       LDFRAGMENTS ${nova_lf})
# Arduino IDE çizimi gnu++2a ile derliyor (esp32s3-libs/flags/cpp_flags); aynısı
target_compile_options(${COMPONENT_LIB} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++2a>)
# 2.9.37: sürekli çalışan ses, çizim ve base64 kodu hız için -O2 (geri kalanı sdkconfig'deki gibi -Os: önbellek 16 KB)
set_source_files_properties(${N}/audio.cpp ${N}/ekran.cpp ${N}/gptlive.cpp PROPERTIES COMPILE_OPTIONS "-O2")
if(DEFINED ENV{NOVA_RTC})
  target_compile_definitions(${COMPONENT_LIB} PRIVATE NOVA_RTC=1)
endif()

# 2.9.36-ees2: WiFi alma tamponu sayısı (nova_ana.cpp)
target_link_options(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_wifi_init")
