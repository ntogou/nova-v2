# Adafruit ST7735 and ST7789 1.12.0 (Arduino kütüphanesi; Nova için ESP-IDF bileşeni)
idf_component_register(SRCS "Adafruit_ST77xx.cpp" "Adafruit_ST7735.cpp" "Adafruit_ST7789.cpp"
                       INCLUDE_DIRS "."
                       REQUIRES arduino Adafruit-GFX-Library)
