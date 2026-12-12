# Adafruit GFX 2.0.0 (Arduino kütüphanesi; Nova için ESP-IDF bileşeni)
idf_component_register(SRCS "src/Adafruit_GFX.cpp" "src/Adafruit_GrayOLED.cpp" "src/Adafruit_SPITFT.cpp" "src/glcdfont.c"
                       INCLUDE_DIRS "src"
                       REQUIRES arduino Adafruit_BusIO)
