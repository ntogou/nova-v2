# Adafruit BusIO 1.17.4 (Arduino kütüphanesi; Nova için ESP-IDF bileşeni)
idf_component_register(SRCS "Adafruit_I2CDevice.cpp" "Adafruit_BusIO_Register.cpp" "Adafruit_SPIDevice.cpp" "Adafruit_GenericDevice.cpp"
                       INCLUDE_DIRS "."
                       REQUIRES arduino)
