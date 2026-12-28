// Kimlik bilgileri NVS'ten (ESP-IDF derlemesi, Aşama 1).
//
// Gerçek secrets.h ve kisisel.h yalnızca kullanıcının bilgisayarında. Arduino IDE'den derlenen sürüm (2.9.6'dan
// beri; kişisel profil 2.9.17'den beri) bunları açılışta NVS'teki "deneme" alanına yazıyor (nova_live.ino
// deneyeAktar). Konteynerde onlarsız derlenen ESP-IDF sürümünün secrets.h'si NOVA_KIMLIK_NVS'i tanımlar; o zaman
// WIFI_SSID, WIFI_PASS, OPENAI_API_KEY, OTA_PASS ve KISISEL bu işlevlere bağlanır ve değerler NVS'ten okunur.
// Arduino derlemesinde bu dosya derlenir ama kullanılmaz.
#pragma once
#include <stddef.h>

void kimlikYukle();              // açılışta bir kez (setup başında); sonra çağrılar hazır değeri döner
const char *kimlikSsid();
const char *kimlikPass();
const char *kimlikKey();
const char *kimlikPanel();
// OpenAI anahtarını saklar (panelden, 2.9.38). Yeniden başlayınca geçerli. false: biçim uygun değil ya da yazılamadı.
bool kimlikAnahtarYaz(const char *anahtar);
const char *kimlikKisisel();     // yoksa ""
