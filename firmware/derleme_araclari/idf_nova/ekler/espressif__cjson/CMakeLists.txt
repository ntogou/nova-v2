# esp-sr, registry'deki espressif/cjson bileşenini bu adla arıyor (kütüphane dosyasıyla). Bileşen yöneticisi kapalı:
# cJSON'un kendisi ESP-IDF'in "json" bileşeninde; burası yalnızca adı ve boş bir kütüphane dosyası sağlar.
idf_component_register(SRCS "bos.c" REQUIRES json)
