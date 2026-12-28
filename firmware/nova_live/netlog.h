// Kablosuz erişim: Serial kaydının kopyası + tarayıcıdan izleme/komut + kablosuz yükleme (OTA).
//
//   Panel:           tarayıcıda http://nova.local (ya da ekranda yazan IP), kullanıcı "nova", şifre OTA_PASS:
//                    durum, ayarlar, hafıza, alarmlar, gündem, hava, ücret, canlı kayıt ve komutlar
//   Yükleme 1:       Arduino IDE > Tools > Port > "nova at ..." (ağ portu), Upload; şifre OTA_PASS
//   Yükleme 2:       ağ portu görünmezse: Sketch > Export Compiled Binary, sayfada "Yazılım yükle" ile
//                    build klasöründeki nova_live.ino.bin dosyasını seç (merged olanı değil)
//
// Hepsi secrets.h içinde OTA_PASS tanımlıysa açılır. Kodda Serial.print yerine Log.print kullanılır:
// Log hem Serial'e yazar hem de son 64 KB'ı bellekte tutar (sayfa buradan okur).
//
// Kablosuz çalışırken kart çökerse kablo olmadan sebebini görmek için:
//   - Açılışta yeniden başlama sebebi yazılır; beklenmedik bir sebepse (çökme, bekçi, düşük voltaj)
//     önceki çalışmanın son satırları da yazılır (yeniden başlamaya dayanan küçük bir bellekte tutulur).
//   - Kart art arda 3 kez çökerse "güvenli kip"te açılır: yalnızca WiFi + bu sayfa + kablosuz yükleme.
//   - Kablosuz yüklenen yeni yazılım, WiFi'ye bağlanıp sayfayı açana kadar "deneme"dedir. O sırada
//     kart yeniden başlarsa önyükleyici eski yazılıma döner: bozuk bir yükleme kablo gerektirmez.
#pragma once
#include <Arduino.h>

#ifdef NOVA_HOST_TEST
#define Log Serial                 // masaüstü testinde yalnızca Serial
#else

class TeeLog : public Print {
 public:
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t *buf, size_t n) override;
  // 2.9.9: Print::println(yazı) iki ayrı yazma yapar (yazı + satır sonu); arada başka görevin satırı girip
  // kayıtta satırlar iç içe geçiyordu. Kısa satırlar tek parça yazılır.
  using Print::println;
  size_t println(const char *s) {
    size_t n = s ? strlen(s) : 0;
    char b[192];
    if (n + 2 > sizeof(b)) return write((const uint8_t *)s, n) + write((const uint8_t *)"\r\n", 2);
    memcpy(b, s, n);
    b[n] = '\r';
    b[n + 1] = '\n';
    return write((const uint8_t *)b, n + 2);
  }
};
extern TeeLog Log;

struct NetOtaHooks {
  void (*start)() = nullptr;              // yükleme başlıyor: oturumu kapat, uyandırmayı durdur
  void (*progress)(int pct) = nullptr;    // 0-100
  void (*end)(bool ok) = nullptr;         // ok: yazıldı, kart birazdan yeniden başlar; değilse eski yazılımla devam
};

// nova.local paneli: /durum (cihazın hali, JSON) ve /arac (ayar, not, alarm; modelin araçlarıyla aynı yol)
struct NetPanelHooks {
  size_t (*durum)(char *out, size_t cap) = nullptr;                                // JSON yazar, uzunluğu döner (0: yazılamadı)
  void (*arac)(const char *ad, const char *argsJson, char *out, size_t cap) = nullptr;
  size_t (*hiz)(char *out, size_t cap) = nullptr;      // /hiz: gecikme ölçümleri (küçük, sık istenir; 2.9.38)
  // /anahtar (POST): OpenAI anahtarını saklar; true: kart birazdan yeniden başlar. Anahtar kayda yazılmaz.
  bool (*anahtar)(const char *a, char *out, size_t cap) = nullptr;
  // Teşhis kaydı (2.9.6): /kayit.wav?k=model|ham|ref|aec|hepsi. Dondur: örnek sayısı (0: kayıt yok).
  uint32_t (*kayitDondur)() = nullptr;
  size_t (*kayitOku)(int iz, uint32_t bas, int16_t *out, size_t n) = nullptr;   // iz -1: dört kanal yan yana
  void (*kayitBirak)() = nullptr;
  // Uyandırma örneği (2.9.31): /uyanma.wav. ornekAl: bitmiş kaydın örnek sayısı (0: yok), verisi ve dosya adı.
  // ornekIndi: indirme bitti (tampon bir sonraki oturumda bırakılabilir).
  uint32_t (*ornekAl)(const int16_t **veri, char *ad, size_t cap) = nullptr;
  void (*ornekIndi)() = nullptr;
  // EES475 test kipi (2.9.34): /ees475/yukle (POST, çok parçalı; her dosya bir WAV cümle) ve /ees475/kayit.txt
  bool (*eesYukleBasla)(const char *ad, char *hata, size_t cap) = nullptr;
  bool (*eesYukleYaz)(const uint8_t *b, size_t n, char *hata, size_t cap) = nullptr;
  bool (*eesYukleBitir)(char *msg, size_t cap) = nullptr;
  size_t (*eesKayitBoy)() = nullptr;
  size_t (*eesKayitOku)(size_t ofs, char *out, size_t n) = nullptr;
  size_t (*eesDurum)(char *out, size_t cap) = nullptr;     // /ees475/durum: yalnızca test kipinin durumu (küçük; ölçümü az etkiler)
};
void netSetPanel(const NetPanelHooks &h); // netStart'tan önce; verilmezse sayfa "bakım kipi" gösterir

void netBegin();                          // Serial.begin'den hemen sonra: önceki çalışmadan kalanlar + kayıt tamponu
void netBootReport();                     // açılış raporu: yeniden başlama sebebi, çökme kaydı, yazılım durumu
int netCrashStreak();                     // art arda beklenmedik yeniden başlama sayısı (bu açılış dahil)
void netStartedFine();                    // bir süre sorunsuz çalıştı: sayaç sıfırlanır
void netConfirmFirmware();                // WiFi + sayfa ayakta: kablosuz yüklenen yazılım kalıcı olur
void netStart(const NetOtaHooks &hooks);  // WiFi ilk bağlandığında: yükleme ve sayfa
void netLoop();                           // loop() içinden sık çağrılır
int netReadCommand();                     // sayfadan gelen komut harfi; yoksa -1
bool netReadQuestion(char *buf, size_t cap);   // sayfadan yazılan soru; yoksa false
bool netEnabled();                        // OTA_PASS geçerli ve sayfa açık mı

#endif
