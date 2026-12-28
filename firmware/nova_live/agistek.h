// Cihazın kendi yaptığı küçük HTTPS istekleri (hava durumu, oturum sonu not çıkarma).
// HTTPClient kütüphanesi eklenmez (uygulama bölümü neredeyse dolu); istek HTTP/1.0 ile gider, sunucu
// yine de parçalı (chunked) yollarsa çözülür. Şifreli bağlantı iç RAM ister: çağıran, uyandırma motorunu
// önceden kaldırmalı (linkSetNetBusy) ve oturum açıkken çağırmamalı.
#pragma once
#include <stddef.h>
#include <stdint.h>

// "Transfer-Encoding: chunked" gövdesini yerinde çözer; yeni uzunluğu döner (masaüstünde sınanır).
size_t chunkCoz(char *p, size_t len);
// Ham HTTP cevabını ayırır: durum kodu (yoksa -1), gövdenin başı ve uzunluğu. Parçalıysa çözer.
int httpAyir(char *ham, size_t len, char **govde, size_t *govdeLen);

// Hata ağdan mı geldi (2.9.40)? DNS/TCP kurulamadı, zaman aşımı, kopma: bunlar bellek düzenini değiştirmez. Eskiden internet
// kesikken üç deneme, kart yeniden başlayana kadar iç RAM düzenine düşürüyordu.
static inline bool tlsAgHatasi(bool tcpKuruldu, int kod) { return !tcpKuruldu || kod >= -0x100 || kod == -0x7280; }

#ifndef NOVA_HOST_TEST
// İstek beklerken sürekli çağrılır (2.9.39); true dönerse istek yarıda bırakılır, -1 döner ve httpsKesildi() true olur.
extern bool (*httpsBekleme)();
bool httpsKesildi();
// yontem: "GET" ya da "POST"; ekBasliklar: "Ad: değer\r\n" satırları (yoksa nullptr).
// Cevap buf'a yazılır (cap'i aşan kısım atılır). Durum kodunu döner; bağlantı kurulamazsa -1 (hata'da sebep).
int httpsIstek(const char *host, const char *yontem, const char *yol, const char *ekBasliklar, const char *govde,
               size_t govdeLen, char *buf, size_t cap, char **cevap, size_t *cevapLen, uint32_t zamanAsimiMs,
               char *hata, size_t hcap);

// TLS yedeği (2.9.1). Şifreli bağlantı iç RAM'de iki ayrı ~16,7 KB'lık tampon ister (mbedTLS giriş/çıkış;
// derlenmiş çekirdekte 16 KB sabit). Toplam boş yer yetse de iç RAM parçalıysa ikinci tampon bulunamaz.
// Açılışta bellek dağılmadan iki blok ayrılır; her şifreli bağlantıdan hemen önce bırakılır, bağlantı
// kapanınca geri alınır. Oturum açıkken geri alınmaz (yankı silme o belleği kullanır).
bool tlsYedekAl();               // ikisi de elde ise true
void tlsYedekBirak();
void tlsYedekOturum(bool acik);
int  tlsBlokSay();               // şu an ayrılabilen 17 KB'lık iç RAM bloğu (en çok 3; teşhis için)

// mbedTLS belleği PSRAM'de (2.9.9, inceleme A1). Çekirdeğin hazır mbedTLS'i iç RAM'e kilitli
// (CONFIG_MBEDTLS_INTERNAL_MEM_ALLOC); mbedtls_platform_set_calloc_free ile çalışırken PSRAM'e yönlendirilir
// (ESP-IDF'in CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC seçeneğinin yaptığı iş). PSRAM'de yer yoksa iç RAM'e düşer.
// setup()'ın başında, WiFi'den önce çağrılır. Açıksa TLS yedeği tutulmaz (tlsYedekAl hiçbir şey ayırmaz).
bool tlsPsramKur();
bool tlsPsramda();
// Her şifreli bağlantı denemesinin sonucu. PSRAM düzeninde art arda TLS_PSRAM_HATA_SINIRI kez kurulamazsa bu açılış
// için iç RAM düzenine (ve yedeğe) dönülür; dönüldüğü çağrıda true döner (çağıran kayda yazar).
bool tlsSonuc(bool basarili);
#endif
