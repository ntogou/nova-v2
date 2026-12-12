# espressif/esp_new_jpeg 1.0.2: registry'de de yalnızca derlenmiş kütüphane + başlık olarak geliyor. Bileşen yöneticisi
# konteynerden registry'ye ulaşamadığı için ikisi Arduino 3.3.12'nin esp32s3-libs paketinden alındı (aynı sürüm).
# esp-dl'nin görüntü kodu istiyor; Nova kullanmıyor.
idf_component_register(INCLUDE_DIRS include)
add_prebuilt_library(esp_new_jpeg_lib "${CMAKE_CURRENT_SOURCE_DIR}/lib/libesp_new_jpeg.a")
target_link_libraries(${COMPONENT_LIB} INTERFACE esp_new_jpeg_lib)
