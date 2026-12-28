// ESP-IDF derlemesi (Aşama 1): Arduino IDE'nin derlediği çizim dosyası olduğu gibi eklenir.
#include "nova_live.ino"

// 2.9.36-ees2: Arduino WiFi alma tamponunu 32 pakete sabitliyor (WiFiGeneric.cpp). TLS gönderimi onay beklerken Nova
// okumuyor; bu sırada gelen ses 32 KB'lık pencerede 32'den çok küçük pakete bölünürse bütün tamponlar dolar, onaylar
// da alınamaz ve bağlantı 15 sn sonra kopar (22 Aralık, ws_pcm_16k: 3 kez; modem pingi de aynı anda kesildi).
#include "esp_wifi.h"
extern "C" esp_err_t __real_esp_wifi_init(const wifi_init_config_t *c);
extern "C" esp_err_t __wrap_esp_wifi_init(const wifi_init_config_t *c) {
  wifi_init_config_t y = *c;
  if (y.dynamic_rx_buf_num < 64) y.dynamic_rx_buf_num = 64;
  return __real_esp_wifi_init(&y);
}
