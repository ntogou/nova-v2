// ESP-IDF derlemesi (2.9.18): kimlik bilgileri kartın NVS'inden okunur (kimlik.h). Burada gerçek değer yok;
// dosya depoda kalır. nova_live/ klasöründe gerçek bir secrets.h varsa (Arduino IDE için) derleme önce onu bulur.
// Değerleri NVS'e Arduino IDE'den derlenen 2.9.17 ve sonrası yazar (nova_live.ino deneyeAktar).
#pragma once
#include "kimlik.h"
#define NOVA_KIMLIK_NVS 1
#define WIFI_SSID      kimlikSsid()
#define WIFI_PASS      kimlikPass()
#define OPENAI_API_KEY kimlikKey()
#define OTA_PASS       kimlikPanel()
