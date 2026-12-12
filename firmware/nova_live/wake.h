// "Hey Nova" uyandırma sözü. 2.9.32'den beri iki motor: Nova'nın özel modeli (microWakeWord; uyanma_mww.h,
// heynova_mww.h) ve Espressif ESP-SR WakeNet10, hazır wn10_heynova modeli (heynova_model.c).
// Yalnızca kartta derlenir (link.cpp'ye LinkHooks üzerinden bağlanır; masaüstü testinde sahtesi var).
//
// Motor yalnızca oturum kapalıyken çalışır: oturum açılırken kaldırılır, iç RAM şifreli bağlantıya
// kalsın ve Nova kendi sesiyle uyanmasın. Arduino'nun ESP_SR kütüphanesi kullanılmıyor: o, mikrofonu
// kendisi okumak ve hazır modeli her yüklemede ayrı bölüme yazdırmak istiyor. Burada ESP-SR'nin C
// arayüzü doğrudan çağrılır, ses bizim mikrofon zincirinden (16 kHz, iki mikrofonun ortalaması) gelir.
#pragma once
#include <stdint.h>
#include <stddef.h>

// 0: kapalı, 1: normal (daha az yanlış uyanma), 2: hassas (daha çok yakalar, daha sık yanlış uyanır),
// 3: çok hassas (hassasın eşiği WAKE_VERY_DROP kadar düşürülmüş; en çok yakalar, yanlış uyanma artar)
enum : int { WAKE_OFF = 0, WAKE_NORMAL = 1, WAKE_SENSITIVE = 2, WAKE_VERY = 3 };
#define WAKE_VERY_DROP 0.10f

bool wakeBegin();                                // modeli okur (firmware'in içinden); olmazsa false
bool wakeArm(bool on);                           // true: motoru kur, false: kaldır. Kuruluysa true döner
bool wakeFeed(const int16_t *pcm, size_t n);     // 16 kHz mono ses; söz duyulunca true
void wakeSetMode(int mode);                      // bir sonraki kurulumda geçerli olur
int wakeMode();
const char *wakeModeName(int mode);

// 2.9.32: iki motor. ÖZEL: Nova'nın kendi eğitilmiş "Hey Nova" modeli (microWakeWord, uyanma_mww.h; bu derlemede
// yoksa kullanılamaz). ESPRESSIF: hazır wn10_heynova (WakeNet10, yalnızca yapay sesle eğitilmiş). Seçim bir sonraki
// kurulumda geçerli; kartta saklanması nova_live.ino'da ('N').
enum : int { WAKE_ENG_ESPRESSIF = 0, WAKE_ENG_OZEL = 1 };
void wakeSetEngine(int eng);
int wakeEngine();                                // gerçekte kullanılan (özel yoksa Espressif)
bool wakeOzelVar();
const char *wakeEngineName(int eng);
// Özel motorun son çağrıdan beri ölçümü (kayda yazmak için): çıkarım sayısı, ortalama/en uzun süre, en yüksek
// ortalama olasılık. Kurulu değilse ya da Espressif motoru seçiliyse false.
bool wakeOlcum(char *out, size_t cap);
