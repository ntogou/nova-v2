// Nova V2 — nova_live: konuşma modeline doğrudan bağlanan firmware (Aşama 2)
//
// Bilgisayardaki Python beyni yok. ESP32 WiFi üzerinden OpenAI GPT-Live'a (gpt-live-1) kendisi bağlanır,
// mikrofonu akıtır, gelen sesi çalar. Araya girme ('e') açıkken yankı silmeyle Nova konuşurken de dinler.
// (Gemini Live ve GPT Realtime 2.4.3'e kadar vardı; firmware/arsiv/saglayicilar klasöründeler.)
//
//   "Hey Nova":  uykudayken uyandırır ('n' ile kapalı / normal / hassas / çok hassas).
//   BOOT butonu: uykudaysa uyandırır, Nova konuşuyorsa sözünü keser,
//                dinliyorsa oturumu kapatır.
//   Kablosuz:    http://nova.local (kayıt + komut), Arduino IDE ağ portundan yükleme (netlog.h).
//
// Arduino IDE ayarları (Tools menüsü), nova_v2 ile aynı:
//   Board: ESP32S3 Dev Module        PSRAM: OPI PSRAM
//   Flash Size: 16MB (128Mb)          Partition Scheme: Custom (bu klasördeki partitions.csv)
//   esp32 çekirdeği 3.3.12 ya da yenisi
//   2.7.0'dan beri bölüm tablosu partitions.csv'de: yazılıma 6 MB'lık iki bölüm (eskiden 3 MB). Tabloyu
//   yalnızca USB yüklemesi değiştirir; ilk açılışta notlar eski yerden yeni depoya taşınır.
//   (PSRAM ya da Partition yanlışsa derleme durur ve hangi ayar olduğunu yazar)
//
// ESP-IDF derlemesi (2.9.18, Aşama 1): aynı dosyalar firmware/nova_idf projesinden de derlenir (Arduino çekirdeği
//   orada bir ESP-IDF bileşeni). Orada secrets.h ve kisisel.h yok: değerler açılışta NVS'ten okunur (kimlik.h).
//   Bu yüzden fonksiyon bildirimleri aşağıda elle yazılı (Arduino IDE bunları kendisi ekliyordu).
// Kablosuz yükleme: Tools > Port > "nova at 192.168.x.x" (ağ portu), Upload, şifre OTA_PASS.
// Kütüphaneler: Adafruit GFX, Adafruit ST7735 and ST7789 (ArduinoJson src klasöründe, kurmak gerekmez)
//
// Dosyalar:
//   nova_live.ino  WiFi, buton, Serial komutları, görevler
//   link.cpp       konuşma akışı (uyku, bağlanma, dinleme, konuşma)
//   proto.h        sağlayıcı arayüzü (link.cpp ile model mesajları arasındaki sınır)
//   gptlive.cpp    OpenAI GPT-Live mesajları (aynı anda dinleyip konuşan model; resample.h: 16 -> 24 kHz)
//   wsclient.cpp   WebSocket istemcisi
//   audio.cpp      I2S, mikrofon, çalma, yankı silme ve yankı ölçümü
//   ui.cpp         ekran, pil, LED (nova_v2 ile aynı)
//   kisilik.h      Nova'nın karakteri
//   wake.cpp       "Hey Nova" uyandırma sözü (ESP-SR WakeNet10; model heynova_model.c içinde)
//   netlog.cpp     kablosuz: http://nova.local kayıt/komut sayfası ve kablosuz yükleme (OTA)
//   araclar.cpp    cihaz araçları (ses, parlaklık, durum, ayar, hafıza, zamanlayıcı): arka model çağırır
//   hafiza.cpp     kalıcı notlar ve zamanlayıcı/alarmlar (flaşın ffat bölümünde)
//   hava.cpp       hava durumu (Open-Meteo), boştayken çekilir
//   notcikar.cpp   oturum sonu not çıkarma: konuşmadan kalıcı notlar (hafızanın emniyet ağı)
//   gundem.cpp     gündem özeti: günde birkaç kez arka modelden (web araması) haber özeti
//   agistek.cpp    cihazın kendi küçük HTTPS istekleri (hava, not çıkarma, gündem)
//   kisisel.h      sahibin kişisel profili (paylaşılmaz; kisisel.example.h'den kopyala; yoksa onsuz derlenir)
//   partitions.csv bölüm tablosu
//   secrets.h      WiFi, OPENAI_API_KEY ve OTA_PASS (paylaşılmaz; secrets.example.h'den kopyala)
#include <Arduino.h>                       // Arduino IDE kendisi ekler; ESP-IDF derlemesi için açıkça
#include <WiFi.h>
#include "tls_oturum.h"
#include <Preferences.h>
#include "nvs.h"
#include <time.h>
#include "esp_random.h"
#include "esp_ota_ops.h"
#include "ping/ping_sock.h"
#include "lwip/tcp.h"
#include "lwip/tcpip.h"
#include "lwip/inet.h"
#include "config.h"
#include "secrets.h"
#include "audio.h"
#include "ui.h"
#include "ekran.h"
#include "link.h"
#ifdef NOVA_RTC
#include "tasima_rtc.h"                           // yalnızca ESP-IDF'in WebRTC derlemesi (Aşama 4, 2.9.20)
static TasimaRtc rtcTasima;
static Tasima *wsTasima = nullptr;
static bool rtcHazir = false;
static bool rtcSecili = true;
#endif
#include "kisilik.h"
#include "sestarzi.h"
// Sahibin kişisel profili: GitHub'a gitmez (.gitignore). Yoksa onsuz derlenir; örnek: kisisel.example.h
#if __has_include("kisisel.h")
#include "kisisel.h"
#elif defined(NOVA_KIMLIK_NVS)
#define KISISEL kimlikKisisel()                   // ESP-IDF derlemesi: NVS'ten (kimlik.h)
#else
static const char KISISEL[] = "";
#endif
#include "wake.h"
#include "netlog.h"
#include "hafiza.h"
#include "araclar.h"
#include "hava.h"
#include "isiolcer.h"
#include "notcikar.h"
#include "gundem.h"
#include "agistek.h"
#include "psbuf.h"
#include "psjson.h"
#include "uyanma_ornek.h"
#include "gptlive.h"
#include "ees475.h"                               // 2.9.34: EES475 test kipi
#include "esp_timer.h"

#if ESP_ARDUINO_VERSION < ESP_ARDUINO_VERSION_VAL(3, 3, 12)
#error "esp32 cekirdegi 3.3.12 ya da yenisi gerekli (Boards Manager)"
#endif
// Arduino IDE, Tools menüsünü zaman zaman varsayılana döndürüyor. Yanlış ayarla derlenen yazılım
// yüklenmesin diye burada durdurulur (kablosuz yüklemede de aynı ayarlar gerekir).
#if !defined(BOARD_HAS_PSRAM) || !defined(CONFIG_SPIRAM_MODE_OCT)
#error "Arduino IDE > Tools > PSRAM: OPI PSRAM secilmeli (ayarlar varsayilana donmus olabilir)"
#endif
// Kartın flaşı QIO. "OPI 80MHz" seçilirse yazılım flaşı sekizli kipe geçirmeye çalışır ve setup'a gelmeden takılır.
// 26 Kasım: kablosuz yüklenen 2.9.13 setup'a gelmeden takıldı, bekçi resetledi; en güçlü şüphe bu ayar (kesin değil).
#if !defined(CONFIG_ESPTOOLPY_FLASHMODE_QIO)
#error "Arduino IDE > Tools > Flash Mode: QIO 80MHz secilmeli (ayarlar varsayilana donmus olabilir)"
#endif
// Bölüm tablosu her durumda bu klasördeki partitions.csv'den gelir; menüdeki seçim yalnızca IDE'nin boyut
// sınırını belirler (Custom: sınırı tablo koyar; eski 3 MB seçimi, yazılım 3 MB'ı geçince "too big" der).
#if !defined(ARDUINO_PARTITION_) && !defined(ARDUINO_PARTITION_app3M_fat9M_16MB)
#error "Arduino IDE > Tools > Partition Scheme: Custom secilmeli (tablo: partitions.csv); Flash Size: 16MB"
#endif

// Ücret sayacının kaydı (aşağıda "ücret sayacı"). Sketch'te tanımlanan türler en üstte durmalı: Arduino IDE
// .ino içindeki işlevlerin bildirimlerini ilk işlevden önce kendiliğinden ekler; tür orada bilinmezse derlenmez.
struct UsageTally {
  int32_t day;        // YYYYMMDD; saat henüz alınmadıysa son bilinen gün
  uint32_t daySec;    // o günün ücretlenen saniyesi
  uint32_t totalSec;  // sayaç başından beri
  uint32_t sessions, silent;
  int32_t since;      // sayacın başladığı gün
};

// ---------------------------------------------------------------- TLS bağlantısı
// Sunucu sertifikası çekirdeğin içindeki kök sertifika paketiyle doğrulanır.
class EspTransport : public WsTransport {
 public:
  bool open(const char *host, uint16_t port, uint32_t timeoutMs) override {
    client.stop();
    tlsYedekBirak();                             // iki TLS tamponuna yer (2.9.1)
    tlsYedekOturum(true);
    client.useBuiltinCACertBundle();
    client.setHandshakeTimeout(timeoutMs / 1000 ? timeoutMs / 1000 : 1);
    if (!client.baglan(host, port, timeoutMs)) {
      char e[120] = "";
      int kod = client.lastError(e, sizeof(e));
      bool agHatasi = tlsAgHatasi(client.tcpKuruldu(), kod);
      Log.printf("[ağ] TLS bağlantısı kurulamadı: %s (iç RAM boş %u KB, en büyük blok %u KB%s)\n", e[0] ? e : "(ayrıntı yok)",
                 (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
                 (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024), tlsPsramda() ? "; TLS PSRAM'de" : "");
      client.stop();
      tlsYedekOturum(false);
      if (!agHatasi && tlsSonuc(false))
        Log.printf("[bellek] UYARI: TLS PSRAM'de art arda %d kez kurulamadı; bu açılışta iç RAM düzenine dönüldü (TLS yedeği: %s). "
                   "Sürerse config.h'de TLS_PSRAM 0 yap.\n", TLS_PSRAM_HATA_SINIRI, tlsYedekAl() ? "ayrıldı" : "AYRILAMADI");
      tlsYedekAl();
      return false;
    }
    tlsSonuc(true);
    Log.printf("[ağ] TLS açıldı: DNS + TCP %u ms, el sıkışma %u ms (%s)\n", (unsigned)client.tcpMs, (unsigned)client.elMs,
               client.yenidenKullanildi ? "önceki oturumla, kısa" : "tam");
    gecikme::tlsOldu(client.tcpMs, client.elMs, client.yenidenKullanildi);
    return true;
  }
  void close() override {
    client.kapat();
    tlsYedekOturum(false);
    tlsYedekAl();                                // oturum bitti: yedeği uyandırma motoru kurulmadan geri al
  }
  bool connected() override { return client.bagli(); }
  int available() override { return client.gelen(); }
  int read(uint8_t *buf, size_t n) override {
    int r = client.oku(buf, n);
    return r < 0 ? 0 : r;
  }
  bool write(const uint8_t *buf, size_t n) override {
    uint32_t t0 = millis();
    if (!client.yaz(buf, n, AG_YAZMA_MS)) {
      Log.printf("[ağ] gönderilemedi: %u ms sonra bırakıldı\n", (unsigned)(millis() - t0));
      return false;
    }
    uint32_t ms = millis() - t0;
    if (ms > 700) Log.printf("[ağ] gönderme %u ms bekledi (%u bayt)\n", (unsigned)ms, (unsigned)n);   // 2.9.36-ees2
    return true;
  }

 private:
  OturumluTls client;
};

static EspTransport transport;
static Preferences prefs;

static bool wifiUp = false;
static volatile bool wifiUyuyor = false;        // boşta: WiFi güç tasarrufunda (ana döngü yazar)
static volatile uint32_t wifiUpAt = 0;          // WiFi'nin en son bağlandığı an (açılış ölçümünün sonu için)
static uint32_t lastStatus = 0;
static uint32_t lastWifiKick = 0;
static uint32_t lastRssi = 0;

// ---------------------------------------------------------------- oda ısı ölçeri (2.9.4)
// Ağ görevi okur ve yazar; bağlam ve sayfa yalnızca okur (kopya alırken yarım okuma olmasın diye kilitli).
static portMUX_TYPE odaKilit = portMUX_INITIALIZER_UNLOCKED;
static IsiOkuma odaOkuma;
static uint32_t odaAlindi = 0;                   // millis; 0 = hiç okunmadı
static volatile bool odaIstek = false;           // sayfadan "/oda": hemen tara
// İşlev bildirimleri (Aşama 1): Arduino IDE bunları kendisi ekliyordu; ESP-IDF bu dosyayı düz C++ olarak derler.
// Yeni bir işlev, kullanıldığı yerden sonra tanımlanıyorsa buraya da eklenmeli (yoksa ESP-IDF derlemesi durur).
static size_t odaYazi(char *out, size_t cap, uint32_t *yasMs);
static void deneyeAktar();
static void buildSystemText(char *buf, size_t cap);
static uint32_t hookNow();
static uint32_t hookRnd();
static void hookIdle();
static void * hookAlloc(size_t n);
static int32_t todayYmd();
static UsageTally usageLoad();
static void usagePrint(const UsageTally &u, const char *dayLabel);
static void hookUsage(float seconds, bool userSpoke);
static void bootChime();
static uint32_t wakeChime();
static uint32_t readyChime();
static void wakeModeCommand();
static void wakeEngineCommand();
static void pumpBootChime();
static void testTone(bool left, bool right);
static void loudnessTest();
static void micWatchToggle();
static void pumpMicWatch();
static void pumpMicHealth();
static void warnIfKeyMissing();
static void applyStoredVoice();
static void applyStoredLive();
static void voiceCommand(int step);
static bool echoMeasureCommand(bool kademeli = false);
static void bargeInCommand();
static void echoNlpCommand();
static void transportToggleCommand();
static void ramAsamaBitir();
static void ramAsamaBasla(const char *ad);
static void ayirmaHatasi(size_t boy, uint32_t caps, const char *yer);
static void ayirmaHatasiYaz();
static void agIsiBitir();
static bool notAdimi();
static void havaAdimi();
static bool isiolcerAdimi();
static void gundemTarih(int64_t t, char *out, size_t cap);
static bool gundemAdimi();
static void netTask(void *);
static int64_t simdiEpoch();
static int aracSes();
static void aracSesAyarla(int v);
static int aracParlaklik();
static void aracParlaklikAyarla(int v);
static uint32_t aracMs();
static bool aracAyar(const char *ad, const char *deger, char *msg, size_t cap);
static void aracDurum(char *out, size_t cap);
static void panelNot(void *c, int id, int32_t ymd, char kaynak, const char *metin);
static void panelZaman(void *c, int id, char tur, const char *etiket, int64_t vakit);
static size_t panelDurum(char *out, size_t cap);
static void panelArac(const char *ad, const char *args, char *out, size_t cap);
static void hookTool(const char *name, const char *args, char *out, size_t cap);
static void hookLine(bool user, const char *text);
static void hookHeard(const char *t);
static void buildBackendText(char *buf, size_t cap);
static void alarmZili();
static void pumpZamanlayici();
static void pumpKayitOlay();
static void pumpOrnek();
static uyornek::Kayit ornek;                  // uyandırma örneği kaydı (2.9.31; aşağıda)
static volatile bool ornekBitti = false;      // ağ görevi: kayıt doldu (özet ana döngüde yazılır)
static uint32_t ornekNo = 0;                  // açılıştan beri kayıt sayısı (saat yoksa dosya adında)
static void pumpBostaGuc();
static void pumpKayit();
static char * yaziTamponu();
static void printMemory();
static bool slashCommand(const char *q);
static void printHelp();
static void eesAdim();
static bool eesAktif();
static bool eesKomut(const char *q);
static void eesDurumJson(JsonObject e);
static void eesKur();
static void wifiBaslat(bool sonraki);
static void handleCommand(char c);
static void serialCommands();
static void otaStarting();
static void otaProgress(int pct);
static void otaFinished(bool ok);
static void netTick();
static void pumpButton();
static void modemPingOk(esp_ping_handle_t h, void *);
static void modemPingKayip(esp_ping_handle_t, void *);
static void modemPingBaslat();
static void tcpPencereYaz();
static void pumpStatus();
static void gorevSatiri(bool sadeceAl);
static void resolveUi();
static void lowBatteryShutdown();
static void maintenanceLoop(const char *screen, const char *const *lines, int nLines);
static void wifiUyandir();
static void logMemBeforeConnect();
void setup();
void loop();

// Son okumanın tek satırlık hali; yoksa ya da ISIOLCER_ESKI_MS'den eskiyse 0
static size_t odaYazi(char *out, size_t cap, uint32_t *yasMs) {
  portENTER_CRITICAL(&odaKilit);
  IsiOkuma o = odaOkuma;
  uint32_t al = odaAlindi;
  portEXIT_CRITICAL(&odaKilit);
  if (cap) out[0] = 0;
  uint32_t yas = millis() - al;
  if (!al || yas > ISIOLCER_ESKI_MS) return 0;
  if (yasMs) *yasMs = yas;
  return isiolcerYazi(o, out, cap);
}

// ---------------------------------------------------------------- WebRTC deneme programı (2.9.6)
// firmware/nova_webrtc_deneme ayrı bir ESP-IDF programı; panelden "Yazılım yükle" ile bu karta yüklenince
// WiFi'yi, anahtarı ve ses ayarını buradan (NVS, "deneme" alanı) okur. Kart yeniden başlayınca Nova geri gelir.
// Değer değişmedikçe yazılmaz (flaşı yıpratmasın). Anahtar zaten yazılımın içinde düz duruyor; burada da öyle.
// 2.9.7: yazılamazsa (NVS dolu) kayda yazılır; deneme programının son kaydı da burada okunup basılır.
static void deneyeAktar() {
  Preferences d;
  if (!d.begin("deneme", false)) {
    Log.println("[deneme] UYARI: NVS'te \"deneme\" alanı açılamadı; WebRTC deneme programı WiFi'yi ve anahtarı bulamaz");
    return;
  }
  bool ok = true;
  auto yaz = [&](const char *ad, const char *v) {
    if (d.getString(ad, "") != v && !d.putString(ad, v)) ok = false;
  };
  yaz("ssid", WIFI_SSID);
  yaz("pass", WIFI_PASS);
#ifdef OPENAI_API_KEY
  if (OPENAI_API_KEY[0]) yaz("key", OPENAI_API_KEY);
#endif
#ifdef OTA_PASS
  yaz("panel", OTA_PASS);                          // deneme sayfasının şifresi aynı
#endif
  // ESP-IDF'e geçiş (2.9.17): kişisel profil de buraya. Gerçek secrets.h ve kisisel.h yalnızca kullanıcının
  // bilgisayarında; konteynerde onlarsız derlenen ESP-IDF sürümü WiFi'yi, anahtarı, şifreyi ve profili buradan okur.
  size_t kn = strlen(KISISEL), kVar = 0;
  if (kn) {
    kVar = d.isKey("kisisel") ? d.getBytesLength("kisisel") : 0;
    bool ayni = false;
    if (kVar == kn) {
      char *t = (char *)ps_malloc(kn);
      ayni = t && d.getBytes("kisisel", t, kn) == kn && memcmp(t, KISISEL, kn) == 0;
      free(t);
    }
    if (!ayni && d.putBytes("kisisel", KISISEL, kn) != kn) ok = false;
  }
  // WebRTC deneme programı kendi kaydının sonunu buraya bırakır (kart Nova'ya dönünce kaybolmasın)
  size_t n = d.isKey("kayit") ? d.getBytesLength("kayit") : 0;
  if (n) {
    char *b = (char *)ps_malloc(n + 1);
    if (b && d.getBytes("kayit", b, n) == n) {
      b[n] = 0;
      Log.printf("[deneme] ---- WebRTC deneme programının son kaydı (%u B) ----\n", (unsigned)n);
      for (char *p = b; *p;) {
        char *e = strchr(p, '\n');
        if (e) *e = 0;
        if (*p) Log.printf("[deneme] | %s\n", p);
        if (!e) break;
        p = e + 1;
      }
      Log.println("[deneme] ---- deneme kaydının sonu ----");
    }
    free(b);
    d.remove("kayit");
  }
  d.end();
  nvs_stats_t st;
  if (nvs_get_stats(nullptr, &st) == ESP_OK)
    Log.printf("[deneme] WiFi, anahtar, panel şifresi ve kişisel profil (%u B) NVS'te %s (WebRTC deneme programı ve "
               "ESP-IDF sürümü okur; NVS: %u / %u kayıt dolu)\n",
               (unsigned)kn, ok ? "hazır" : "YAZILAMADI", (unsigned)st.used_entries, (unsigned)st.total_entries);
}

// ---------------------------------------------------------------- modele verilen bağlam
// Panelden seçilen konuşma hızı ve enerjisi (2.9.5, sestarzi.h): talimata satır olarak eklenir.
// Ağ görevi okur, araç (panel) yazar; tek int olduğu için kilit gerekmez.
static volatile int sesHiz = sestarzi::NORMAL, sesEnerji = sestarzi::NORMAL;

static void buildSystemText(char *buf, size_t cap) {
  if (eesAktif()) {                              // 2.9.34: EES475 test kipi: kişilik, hafıza, gündem yok
    snprintf(buf, cap, "%s", "Her söze yalnızca tek bir kısa Türkçe cümleyle cevap ver.");
    return;
  }
  static const char *const GUN[7] = {"Pazar", "Pazartesi", "Salı", "Çarşamba", "Perşembe", "Cuma", "Cumartesi"};
  char when[96] = "";
  struct tm tm;
  if (getLocalTime(&tm, 0) && tm.tm_year > 120) {
    snprintf(when, sizeof(when), "\nŞu an: %02d.%02d.%04d %s, saat %02d:%02d (Türkiye).",
             tm.tm_mday, tm.tm_mon + 1, tm.tm_year + 1900, GUN[tm.tm_wday % 7], tm.tm_hour, tm.tm_min);
  }
  int n = snprintf(buf, cap, "%s\n%s\n\n%s%s%s%s", KISILIK, GPTLIVE_NOTU, CIHAZ_NOTU, KISISEL[0] ? "\n\n" : "", KISISEL, when);
  if (n < 0 || n >= (int)cap) {
    Log.printf("[bağ] UYARI: kişilik metni %d bayt, sınır %u bayt; sonu kesildi (link.cpp SYS_CAP)\n", n, (unsigned)cap);
    return;
  }
  size_t o = (size_t)n;
  // 2.9.6: model ayarı tahmin etmesin (açıkken kapalı sanabiliyordu).
  n = snprintf(buf + o, cap - o, "\nAraya girme ayarı (oturum açılırken): %s Sonradan değiştiyse cihaz durumundan öğren.",
               linkBargeIn() ? "açık; sen konuşurken de kullanıcıyı duyuyorsun."
                             : "kapalı; sen konuşurken mikrofon kapalı, kullanıcıyı ancak sustuğunda duyuyorsun.");
  if (n > 0 && (size_t)n < cap - o) o += (size_t)n;
  else buf[o] = 0;
  {
    char st[256];
    if (sestarzi::talimat(sesHiz, sesEnerji, st, sizeof(st))) {
      n = snprintf(buf + o, cap - o, "%s", st);
      if (n > 0 && (size_t)n < cap - o) o += (size_t)n;
    }
  }
  static char *ek = nullptr;                     // 1 KB, PSRAM'de
  const size_t EK = 1024;
  if (!psLazy(ek, EK)) return;
  if (havaYazi(ek, EK, millis())) {
    n = snprintf(buf + o, cap - o, "\n\n%s Hava sorulursa bunu kullan; başka bir yer ya da üç günden sonrası sorulursa arka sisteme sor.", ek);
    if (n > 0 && (size_t)n < cap - o) o += (size_t)n;
  }
  {
    char oda[96];
    uint32_t yas = 0;
    if (odaYazi(oda, sizeof(oda), &yas)) {
      n = snprintf(buf + o, cap - o, "\n\nOdanın içi (masadaki ısı ölçer, %u dk önce): %s.", (unsigned)(yas / 60000), oda);
      if (n > 0 && (size_t)n < cap - o) o += (size_t)n;
    }
  }
  int64_t t = time(nullptr) > 1700000000 ? (int64_t)time(nullptr) : 0;
  static char *gb = nullptr;                     // gündem bloğu (PSRAM)
  const size_t GB = GUNDEM_CAP + 96;
  if (t && psLazy(gb, GB) && gundemYazi(gb, GB, t, YEREL_SAAT_FARKI)) {
    n = snprintf(buf + o, cap - o, "\n\n%s", gb);
    if (n > 0 && (size_t)n < cap - o) o += (size_t)n;
  }
  if (t && hafiza::zamanlayicilar(ek, EK, t)) {
    n = snprintf(buf + o, cap - o, "\n\nKurulu zamanlayıcı ve alarmlar: %s.", ek);
    if (n > 0 && (size_t)n < cap - o) o += (size_t)n;
  }
  if (cap - o > 64) {
    buf[o++] = '\n';
    buf[o++] = '\n';
    buf[o] = 0;
    size_t h = hafiza::promptaYaz(buf + o, cap - o);
    if (!h) buf[o - 2] = 0;                    // not yok: boş satırları geri al
  }
}

static uint32_t hookNow() { return (uint32_t)millis(); }
static uint32_t hookRnd() { return esp_random(); }
static void hookIdle() { vTaskDelay(1); }
static void *hookAlloc(size_t n) {
  void *p = psramFound() ? ps_malloc(n) : nullptr;
  return p ? p : malloc(n);
}

// ---------------------------------------------------------------- ücret sayacı (GPT-Live)
// Sunucunun bildirdiği oturum süreleri kartın hafızasında toplanır; yeniden başlatma ve yazılım
// yükleme silmez. Kayıt sayfası kapalıyken geçen oturumlar da böylece görünür. "Konuşmasız" oturum:
// açılmış ama ne söz ne yazılı soru gelmiş (yanlış uyanma ya da vazgeçilmiş). Arka modelin
// (arama) jeton ücreti burada yok; kesin tutar OpenAI panelinde (platform.openai.com/usage).
// (UsageTally dosyanın başında tanımlı: Arduino IDE işlev bildirimlerini en üste ekliyor)

static int32_t todayYmd() {
  struct tm tm;
  if (getLocalTime(&tm, 0) && tm.tm_year > 120) return (tm.tm_year + 1900) * 10000 + (tm.tm_mon + 1) * 100 + tm.tm_mday;
  return 0;
}

static UsageTally usageLoad() {
  UsageTally u = {};
  if (prefs.getBytesLength("usage") == sizeof(u)) prefs.getBytes("usage", &u, sizeof(u));
  return u;
}

static void usagePrint(const UsageTally &u, const char *dayLabel) {
  char day[16] = "?";
  if (u.day) snprintf(day, sizeof(day), "%02d.%02d", (int)(u.day % 100), (int)(u.day / 100 % 100));
  char since[16] = "?";
  if (u.since) snprintf(since, sizeof(since), "%02d.%02d", (int)(u.since % 100), (int)(u.since / 100 % 100));
  Log.printf("[ücret] GPT-Live %s (%s): %.1f dk (~%.2f $) | sayaç başı %s, o günden beri %.1f dk (~%.2f $), %u oturum (konuşmasız: %u). Arka model ayrıca.\n",
             dayLabel, day, u.daySec / 60.0f, u.daySec / 60.0f * GPTLIVE_USD_PER_MIN, since, u.totalSec / 60.0f,
             u.totalSec / 60.0f * GPTLIVE_USD_PER_MIN, (unsigned)u.sessions, (unsigned)u.silent);
}

// Ağ görevinden, oturum kapanınca çağrılır (NVS yazımı iş parçacığı güvenli)
static void hookUsage(float seconds, bool userSpoke) {
  UsageTally u = usageLoad();
  int32_t today = todayYmd();
  if (today && today != u.day) {
    u.day = today;
    u.daySec = 0;
  }
  if (!u.since) u.since = today;
  uint32_t s = (uint32_t)(seconds + 0.5f);
  u.daySec += s;
  u.totalSec += s;
  u.sessions++;
  if (!userSpoke) u.silent++;
  prefs.putBytes("usage", &u, sizeof(u));
  usagePrint(u, "bugün");
}



// ---------------------------------------------------------------- açılış sesi ve test tonları
static const int TONE_N = SPK_RATE / 10;       // 100 ms
static const size_t TONE_BYTES = TONE_N * sizeof(int16_t);
static int16_t *toneBuf = nullptr;            // TONE_N örnek, PSRAM'de (setup alır)
// Gürlük artırma (SPK_BOOST_DB) her sesi yükselttiği için açılış sesi ve amfi testi o kadar
// kısık üretilir: kulağa eskisi gibi gelirler. 'g' melodisi ise bilerek tavanda çalar.
static const float SPK_BOOST_LIN = powf(10.0f, SPK_BOOST_DB / 20.0f);
static const float BOOT_CHIME_AMP = 14000.0f / SPK_BOOST_LIN;
static const float TEST_TONE_AMP = 16000.0f / SPK_BOOST_LIN;

static void bootChime() {
  const float freqs[2] = {880.0f, 1320.0f};
  if (!toneBuf) return;
  for (int k = 0; k < 2; k++) {
    for (int rep = 0; rep < 2; rep++) {        // nota başına 200 ms
      for (int i = 0; i < SPK_RATE / 10; i++) {
        float t = (rep * (SPK_RATE / 10) + i) / (SPK_RATE / 5.0f);
        float env = sinf(PI * t);              // yumuşak giriş-çıkış
        toneBuf[i] = (int16_t)(BOOT_CHIME_AMP * env * sinf(2.0f * PI * freqs[k] * (rep * (SPK_RATE / 10) + i) / SPK_RATE));
      }
      spkWrite((const uint8_t *)toneBuf, TONE_BYTES);
    }
  }
  spkMarkEnd();
}

// Kısa bildirim sesleri: her nota sinüs zarflı. Ağ görevinden çağrılır, küçük parçalarla üretilir. Süreyi (ms) döner.
static uint32_t notaCal(const float *frekans, int adet, int notaMs, float seviye) {
  int16_t buf[240];                              // 10 ms
  const int n = SPK_RATE * notaMs / 1000;
  for (int k = 0; k < adet; k++) {
    for (int i0 = 0; i0 < n; i0 += 240) {
      int m = n - i0 < 240 ? n - i0 : 240;
      for (int j = 0; j < m; j++) {
        int i = i0 + j;
        buf[j] = (int16_t)(BOOT_CHIME_AMP * seviye * sinf(PI * i / n) * sinf(2.0f * PI * frekans[k] * i / SPK_RATE));
      }
      spkWrite((const uint8_t *)buf, (size_t)m * 2);
    }
  }
  spkMarkEnd();
  return (uint32_t)(adet * notaMs);
}
// "Hey Nova" duyuldu: yükselen iki nota, hemen konuşulabilir (söz ön kayda girer)
static uint32_t wakeChime() { static const float F[2] = {1047.0f, 1568.0f}; return notaCal(F, 2, 70, 0.6f); }
// Bağlandı: tek, daha kısık ve tiz nota
static uint32_t readyChime() { static const float F[1] = {2093.0f}; return notaCal(F, 1, 80, 0.4f); }

// 2.9.32: uyandırma motoru: özel model (microWakeWord) <-> Espressif (WakeNet). Bir sonraki kurulumda geçerli.
static void wakeEngineCommand() {
  if (!wakeOzelVar()) {
    Log.println("[komut] özel uyandırma modeli bu yazılımda yok; Espressif modeli kullanılıyor");
    return;
  }
  int e = wakeEngine() == WAKE_ENG_OZEL ? WAKE_ENG_ESPRESSIF : WAKE_ENG_OZEL;
  wakeSetEngine(e);
  prefs.putInt("wakeEng", e);
  linkWakeRearm();
  Log.printf("[komut] uyandırma motoru: %s\n", wakeEngineName(e));
}

static void wakeModeCommand() {
  int m = (wakeMode() + 1) % 4;                 // kapalı -> normal -> hassas -> çok hassas -> kapalı
  wakeSetMode(m);
  prefs.putInt("wake", m);
  linkSetWakeEnabled(m != WAKE_OFF);
  linkWakeRearm();
  uiSetBootHint(m == WAKE_OFF);
  Log.printf("[komut] uyandırma sözü: %s%s\n", wakeModeName(m),
                m == WAKE_OFF ? " (BOOT ile uyandır)" : m == WAKE_NORMAL ? " (daha az yanlış uyanma)"
                : m == WAKE_VERY ? " (en çok yakalar; yanlış uyanma artar, 'u' satırındaki konuşmasız oturumlara bak)"
                                 : " (daha çok yakalar)");
}

static uint32_t routeRestoreAt = 0;
static bool audioOk = false;
static volatile bool otaActive = false;       // kablosuz yükleme sürüyor

// Açılış sesi mikrofon öz-testi bittikten sonra çalınır: test, hoparlör sesi mikrofonlara
// dolarken ölçüm yapmasın.
static void pumpBootChime() {
  static bool done = false;
  if (done || !audioOk) return;
  if (micDiag() == MIC_UNKNOWN && millis() < 4000) return;
  done = true;
  if (linkState() == LINK_IDLE) bootChime();
}

static void testTone(bool left, bool right) {
  if (linkState() != LINK_IDLE) { Log.println("[test] önce oturumu kapat (x)"); return; }
  if (!toneBuf) return;
  audioRoute(left, right);
  spkFlush();
  for (int k = 0; k < 10; k++) {               // 1 saniye, 660 Hz
    for (int i = 0; i < SPK_RATE / 10; i++) {
      long n = (long)k * (SPK_RATE / 10) + i;
      toneBuf[i] = (int16_t)(TEST_TONE_AMP * sinf(2.0f * PI * 660.0f * n / SPK_RATE));
    }
    spkWrite((const uint8_t *)toneBuf, TONE_BYTES);
  }
  spkMarkEnd();
  routeRestoreAt = millis() + 1600;
  Log.printf("[test] %s, 1 sn ses (ses seviyesi %%%d)\n",
                left && right ? "iki amfi" : (left ? "yalnız SOL amfi" : "yalnız SAĞ amfi"), spkGetVolume());
}

// 'g': gürlük testi. Cihazın o anki ses ayarında çıkabildiği en yüksek temiz seviyede kısa bir
// melodi çalar (sınırlayıcının tavanında). Konuşma da artık buna yakın seviyede çalınır. Odanın
// öbür ucundan dinleyip donanımın yetip yetmediğine karar vermek için. '+' / '-' ile ses ayarını
// değiştirip yeniden dene: bozulmanın başladığı yer amfinin sınırıdır.
static void loudnessTest() {
  if (linkState() != LINK_IDLE) { Log.println("[test] önce oturumu kapat (x)"); return; }
  static const float NOTES[] = {523.25f, 659.25f, 783.99f, 1046.5f, 783.99f, 659.25f, 587.33f, 698.46f, 880.0f, 1174.7f, 880.0f, 698.46f, 523.25f};
  const int nNotes = sizeof(NOTES) / sizeof(NOTES[0]);
  const int noteLen = SPK_RATE * 4 / 10;         // 400 ms
  if (!toneBuf) return;
  audioRoute(true, true);
  spkFlush();
  float ph = 0;
  int filled = 0;
  for (int k = 0; k < nNotes; k++) {
    float w = 2.0f * PI * NOTES[k] / SPK_RATE;
    for (int i = 0; i < noteLen; i++) {
      float t = (float)i / SPK_RATE;
      float env = (i < 360 ? i / 360.0f : 1.0f) * (0.45f + 0.55f * expf(-t * 6.0f));       // 15 ms giriş, sonra hafif sönüm
      if (i > noteLen - 720) env *= (noteLen - i) / 720.0f;                               // 30 ms çıkış
      ph += w;
      if (ph > 2.0f * PI) ph -= 2.0f * PI;
      float v = sinf(ph) + 0.35f * sinf(2.0f * ph) + 0.15f * sinf(3.0f * ph);
      // Giriş yarım ölçekte: kazançla tavanı aşar, sınırlayıcı tam tavanda tutar.
      toneBuf[filled++] = (int16_t)(16000.0f * env * v / 1.35f);
      if (filled == TONE_N) { spkWrite((const uint8_t *)toneBuf, TONE_BYTES); filled = 0; }
    }
  }
  if (filled) spkWrite((const uint8_t *)toneBuf, (size_t)filled * 2);
  spkMarkEnd();
  routeRestoreAt = millis() + (uint32_t)nNotes * 400 + 800;
  Log.printf("[test] gürlük testi: %.1f sn melodi, bu ses ayarındaki (%%%d) en yüksek temiz seviye. Uzaktan dinle; '+' / '-' ile değiştirip yeniden 'g'.\n",
                nNotes * 0.4f, spkGetVolume());
}

// ---------------------------------------------------------------- mikrofon arıza bulma kipi
// 'c': her yarım saniyede iki mikrofonun canlı durumunu yazar ve karttaki LED'i yakar:
// yeşil = ikisi de var, sarı = biri var, kırmızı = ikisi de yok. Telleri oynatırken
// hangi dokunuşta geldiğini görmek için. 5 dakika sonra kendiliğinden kapanır.
static bool micWatch = false;
static uint32_t micWatchUntil = 0, micWatchLast = 0;

static void micWatchToggle() {
  micWatch = !micWatch;
  if (micWatch) {
    micWatchUntil = millis() + 300000;
    micWatchLast = 0;
    Log.println("[mik] canlı izleme AÇIK (kapatmak için yine 'c'). LED: yeşil = iki mikrofon var, sarı = biri, kırmızı = yok.");
  } else {
    uiLedRelease();
    Log.println("[mik] canlı izleme kapalı");
  }
}

static void pumpMicWatch() {
  static int lastMask = -1;
  static uint8_t lastState = MIC_UNKNOWN;
  uint8_t st = micDiag();
  bool ok = st == MIC_OK || st == MIC_REMAPPED || st == MIC_UNKNOWN;
  linkSetMicOk(ok);
  if (st != lastState) {                       // hüküm değişti: ekrana da yaz
    if (lastState != MIC_UNKNOWN || !ok) uiText("nova", ok ? UI_TR("Mikrofon tamam.", "Mics OK.") : UI_TR("Mikrofonlardan ses gelmiyor.", "No sound from the mics."), true);
    lastState = st;
  }
  if (!micWatch) return;
  uint32_t now = millis();
  if ((int32_t)(now - micWatchUntil) >= 0) { micWatchToggle(); return; }
  if (now - micWatchLast < 500) return;
  micWatchLast = now;
  bool l = micAlive(0), r = micAlive(1);
  int mask = (l ? 1 : 0) | (r ? 2 : 0);
  uiLedOverride(mask == 3 ? 0 : 30, mask == 0 ? 0 : (mask == 3 ? 30 : 18), 0);
  Log.printf("[mik] canlı: SOL %s (%%%d) | SAĞ %s (%%%d)%s\n", l ? "VAR" : "yok", micChangePct(0),
                r ? "VAR" : "yok", micChangePct(1), mask != lastMask && lastMask >= 0 ? "   <-- DEĞİŞTİ" : "");
  lastMask = mask;
}

// ---------------------------------------------------------------- mikrofon sağlığı
// Dakikada bir sağlık satırı: son 60 saniyede mikrofonlar zamanın yüzde kaçında canlıydı. Bir şeyi
// değiştirip (anahtar, tel, ayar) etkisini görmek için: önceki ve sonraki dakikaları karşılaştır.
static uint32_t hpAt = 0, hpWin = 0, hpL = 0, hpR = 0, hpOut = 0;
static bool hpInit = false;

static void pumpMicHealth() {
  if (micDiag() == MIC_UNKNOWN) return;          // açılış testi sürüyor
  uint32_t now = millis();
  if (hpInit && now - hpAt < 60000) return;
  uint32_t w, l, r, o;
  micHealth(&w, &l, &r, &o);
  if (hpInit && w > hpWin) {
    uint32_t dw = w - hpWin;
    // Normalde yalnızca bir mikrofon kesildiyse; ayrıntılı kayıtta her dakika
    bool saglam = (l - hpL) * 100 >= dw * 98 && (r - hpR) * 100 >= dw * 98 && o == hpOut;
    if (linkVerbose() || !saglam) Log.printf("[mik] son 60 sn: SOL %%%u | SAĞ %%%u ayakta, %u kesinti (açılıştan beri SOL %%%u | SAĞ %%%u, %u kesinti)\n",
                  (unsigned)((l - hpL) * 100 / dw), (unsigned)((r - hpR) * 100 / dw), (unsigned)(o - hpOut),
                  (unsigned)(w ? l * 100 / w : 0), (unsigned)(w ? r * 100 / w : 0), (unsigned)o);
  }
  hpInit = true;
  hpAt = now;
  hpWin = w; hpL = l; hpR = r; hpOut = o;
}

// ---------------------------------------------------------------- anahtar
static void warnIfKeyMissing() {
  if (linkKeyPresent()) return;
  Log.println("[bağ] UYARI: secrets.h içinde OPENAI_API_KEY doldurulmamış.");
  uiText("nova", UI_TR("secrets.h: OPENAI_API_KEY boş", "secrets.h: OPENAI_API_KEY is empty"), true);
}

// ---------------------------------------------------------------- ses tonu
// 'o' sonraki, 'O' önceki ses. Açık oturum kapanır, yeni sesle bağlanılır ve Nova kendini kısaca tanıtır
// (her deneme birkaç saniyelik bir oturum, ~1 kuruş). Seçim kartta "vglive" adıyla (listedeki sırası) saklanır.
static const char *const VOICES[] = {GPTLIVE_VOICES};
static const int VOICE_N = sizeof(VOICES) / sizeof(VOICES[0]);

static void applyStoredVoice() {
  int i = prefs.getInt("vglive", 0);
  if (i > 0 && i < VOICE_N) linkSetVoice(VOICES[i]);
}

static void voiceCommand(int step) {
  int i = (prefs.getInt("vglive", 0) + step + VOICE_N) % VOICE_N;
  prefs.putInt("vglive", i);
  linkSetVoice(VOICES[i]);                       // ses oturum açılırken seçilir: sonraki konuşmada geçerli
  Log.printf("[komut] ses tonu: %s (%d/%d), bir sonraki konuşmada geçerli. Sonraki / önceki için 'o' / 'O'.\n",
             VOICES[i], i + 1, VOICE_N);
}

// ---------------------------------------------------------------- model ve atılganlık (2.9.35)
// "/model 1.1|1.2|varsayilan" ve "/atilganlik low|medium|high|varsayilan" (sayfada ya da Serial'de satır).
// Kartta "gpModel" / "gpAtilgan" adıyla (listedeki sırası) saklanır; sonraki oturumda geçerli.
static const char *const MODELLER[] = {nullptr, "gpt-live-1.1", "gpt-live-1.2"};
static volatile bool kaydetRenk = false;
static volatile int kaydetKesme = -1, kaydetAyrinti = -1;
static const char *const ATILGAN[] = {nullptr, "low", "medium", "high"};

static void applyStoredLive() {
  int m = prefs.getInt("gpModel", 0), e = prefs.getInt("gpAtilgan", 0);
  if (m > 0 && m < 3) linkSetModel(MODELLER[m]);
  if (e > 0 && e < 4) linkSetSpeechEagerness(ATILGAN[e]);
  linkSetKesmeModelde(prefs.getBool("kesmeMdl", GPTLIVE_KESME_MODELDE != 0));
  linkSetVerbose(prefs.getBool("ayrinti", false));
}

// 2.9.37: ayrıntılı kayıt (panel ya da 'v'): kartta saklanır
static void ayrintiliKayit(bool on) {
  linkSetVerbose(on);
  kaydetAyrinti = on ? 1 : 0;
  Log.printf("[komut] ayrıntılı kayıt %s\n", on ? "açık" : "kapalı");
}

// 2.9.37: Nova konuşurken söz gelince kim karar verir: cihaz (varsayılan) ya da model (deneme). Hemen geçerli.
static void kesmeModelde(bool on) {
  linkSetKesmeModelde(on);
  kaydetKesme = on ? 1 : 0;
}

static void komutArgumani(const char *q, char *out, size_t cap) {   // baştaki/sondaki boşluklar atılır, küçük harf
  while (*q == ' ') q++;
  size_t n = 0;
  for (; *q && n + 1 < cap; q++) out[n++] = (char)tolower((unsigned char)*q);
  while (n && (out[n - 1] == ' ' || out[n - 1] == '\r' || out[n - 1] == '\n')) n--;
  out[n] = 0;
}

static void modelKomut(const char *q) {
  char a[24];
  komutArgumani(q, a, sizeof(a));
  int i = -1;
  if (!a[0]) i = -2;
  else if (!strcmp(a, "varsayilan") || !strcmp(a, "default")) i = 0;
  else if (!strcmp(a, "1.1") || !strcmp(a, "gpt-live-1.1")) i = 1;
  else if (!strcmp(a, "1.2") || !strcmp(a, "gpt-live-1.2")) i = 2;
  if (i == -1) { Log.println("[komut] /model 1.1 | 1.2 | varsayilan"); return; }
  if (i >= 0) {
    prefs.putInt("gpModel", i);
    linkSetModel(MODELLER[i]);
  }
  Log.printf("[komut] ses modeli: %s%s (varsayılan %s, yedek %s); sonraki konuşmada geçerli\n", linkModelName(),
             linkModelYedekte() ? " (seçili model reddedildi, yedekte)" : "", GPTLIVE_MODEL, GPTLIVE_MODEL_YEDEK);
}

static void atilganKomut(const char *q) {
  char a[24];
  komutArgumani(q, a, sizeof(a));
  int i = a[0] ? sestarzi::atilganCoz(a) : -2;
  if (i == -1) { Log.println("[komut] /atilganlik low | medium | high | varsayilan"); return; }
  if (i >= 0) {
    prefs.putInt("gpAtilgan", i);
    linkSetSpeechEagerness(ATILGAN[i]);
  }
  const char *e = linkSpeechEagerness();
  Log.printf("[komut] atılganlık (speech_eagerness): %s; sonraki konuşmada geçerli\n", e[0] ? e : "gönderilmiyor (sunucu: medium)");
}

static void kesmeKomut(const char *q) {
  char a[24];
  komutArgumani(q, a, sizeof(a));
  if (!strcmp(a, "model")) kesmeModelde(true);
  else if (!strcmp(a, "cihaz")) kesmeModelde(false);
  else if (a[0]) { Log.println("[komut] /kesme model | cihaz"); return; }
  Log.printf("[komut] Nova konuşurken söz gelince: %s\n", linkKesmeModelde()
             ? "susma kararı MODELDE (deneme; cihaz yalnızca düğmeyle keser)" : "cihaz keser (onay sözleri hariç)");
}

// ---------------------------------------------------------------- Serial komutları
// ---------------------------------------------------------------- yankı ölçümü ve araya girme (Aşama 3)
static volatile bool yankiOlcuyor = false;     // ölçüm sürüyor: hava durumu çekilmesin (iç RAM)
static int temizSes = 0;                       // 'a' ölçümü: bozulmadan çıkılabilen en yüksek ses ayarı (0: bilinmiyor) (2.9.41)
static bool echoMeasureCommand(bool kademeli) {
  if (linkState() != LINK_IDLE) { Log.println("[yankı] önce oturumu kapat (x)"); return false; }
  struct Bayrak { Bayrak() { yankiOlcuyor = true; } ~Bayrak() { yankiOlcuyor = false; } } bayrak;
  if (!audioOk) { Log.println("[yankı] ses yolu çalışmıyor"); return false; }
  Log.printf("[yankı] ölçüm: 3 sn hışırtı (ses ayarı %%%d)%s. Sessiz ol, cihaza dokunma.\n", spkGetVolume(),
             kademeli ? ", sonra %60, 80, 90 ve 100'de konuşmaya benzer ses; ~30 sn sürer" : "");
  linkSetHold(true);                            // uyandırma motoru dursun, oturum açılmasın
  delay(400);
  spkSetBoostDb(SPK_BOOST_DB_GPTLIVE);          // oturumdaki gürlükle ölç
  EchoCal c;
  bool ok = echoMeasure(c, kademeli);
  spkSetBoostDb(SPK_BOOST_DB);
  linkSetHold(false);
  if (!ok) {
    Log.printf("[yankı] ölçüm başarısız: %s\n", c.err);
    return false;
  }
  Log.printf("[yankı] gecikme %.1f ms (güven %.0f) | ortam %.0f dBFS | hışırtının yankısı %.0f dBFS\n", c.delay / 16.0f, c.quality,
             c.ambientDb, c.echoDb);
  float resid[4] = {-20.0f, -20.0f, -20.0f, -20.0f};
  int used = echoGetNlp();
  for (int i = 0; i < 3; i++) {
    const EchoCal::Run &r = c.run[i];
    if (!r.ok) { Log.printf("[yankı] %s: kurulamadı\n", echoRunName(r)); continue; }
    resid[r.nlp & 3] = r.residRefDb;
    Log.printf("[yankı] %s%s: artık %.0f dBFS, bastırma %.0f dB, işlem %.1f ms (en çok %.1f) / %.0f ms, iç RAM %d KB\n",
               echoRunName(r), r.nlp == used ? " (kullanılan)" : "", r.outDb, r.erleDb, r.cpuMs, r.cpuMaxMs, r.chunkMs, r.ramKb);
    if (r.nlp == used)
      Log.printf("[yankı]     Nova konuşurken sesinin modele geçmesi için mikrofonda kabaca %.0f dBFS'in üstünde olması gerekir (artık + %.0f dB pay)\n",
                 r.outDb + ECHO_GATE_MARGIN_DB, (double)ECHO_GATE_MARGIN_DB);
  }
  echoSetCalibration(c.delay, resid);
  prefs.putInt("echoD", c.delay);
  prefs.putBytes("echoRs", resid, sizeof(resid));
  prefs.putInt("echoV", 2);                     // 2: yankı silme girişi ECHO_IN_HEADROOM_DB kısılmış ölçekte
  if (c.temizSes) {
    temizSes = c.temizSes;
    prefs.putInt("temizSes", temizSes);
    Log.printf("[yankı] en yüksek temiz ses %%%d%s\n", temizSes,
               temizSes < 100 ? ": üstünde hoparlörün sesi bozuluyor, yankı iyi silinemiyor" : "");
  }
  Log.println("[yankı] ölçüm kartta saklandı. Araya girme için 'e' (sayfada \"Araya girme\").");
  return true;
}

static void bargeInCommand() {
  bool on = !linkBargeIn();
  if (on && echoDelaySamples() < 0) {
    Log.println("[komut] araya girme için önce yankı ölçülüyor");
    if (!echoMeasureCommand()) return;
  }
  linkSetBargeIn(on);
  prefs.putBool("barge", on);
  Log.printf("[komut] araya girme %s%s\n", on ? "AÇIK" : "kapalı",
             on ? ": sonraki oturumdan itibaren Nova konuşurken de dinler; konuşunca susar" : " (Nova konuşurken mikrofon kapalı)");
}

// 'E': yankı silmenin NLP ayarı sırayla normal -> güçlü -> kapalı (sonraki oturumda geçerli)
// (2.6.1'den beri sayfada yok ve kaydedilmez: hep ECHO_NLP_DEFAULT. Yalnızca Serial'den deneme için.)
static void echoNlpCommand() {
  int cur = echoGetNlp();
  int next = cur == 0 ? 1 : cur == 1 ? 3 : 0;
  echoSetNlp(next);
  Log.printf("[komut] yankı silme NLP: %s (sonraki oturumda geçerli; sırayla normal -> güçlü -> kapalı)\n", echoNlpName(next));
}

// 'T': WebRTC <-> WebSocket geçişi (2.9.26; yalnızca uykudayken ve WebRTC derlemesinde)
static void transportToggleCommand() {
#ifdef NOVA_RTC
  if (linkState() != LINK_IDLE) {
    Log.println("[bağ] taşıma yalnızca uykudayken değiştirilir (önce oturumu kapat)");
    return;
  }
  if (!rtcHazir) {
    Log.println("[bağ] WebRTC hazır değil; WebSocket kullanılıyor");
    return;
  }
  rtcSecili = !rtcSecili;
  prefs.putBool("rtc", rtcSecili);
  linkTasimaIste(rtcSecili ? &rtcTasima : nullptr);
  Log.printf("[bağ] taşıma değiştirildi: %s (bir sonraki oturumda geçerli)\n", rtcSecili ? "WebRTC" : "WebSocket");
#else
  Log.println("[bağ] bu derleme yalnızca WebSocket içerir");
#endif
}

// Hava durumu boştayken ağ görevinde çekilir. Şifreli bağlantı iç RAM ister: uyandırma motoru birkaç saniye kalkar.
static uint32_t havaSonDeneme = 0;
static uint32_t notSonDeneme = 0;
static volatile uint32_t oturumBittiAt = 0;      // ağ görevi yazar: son oturumun kapandığı an (2.9.9'a kadar ana döngü)

// ---------------------------------------------------------------- iç RAM ölçümü (2.9.4)
// "Açılıştan beri en düşük" değer açılıştaki bir düşüşle kirleniyordu (28 Ekim kaydı: daha hiçbir bağlantı
// açılmadan ~790 bayt). Artık her aşama kendi en düşüğünü yazar: açılış, her oturum, her arka plan işi (not,
// hava, gündem, ısı ölçer). ESP-IDF bu değeri bölge bölge tutup topluyor; bölgeler en düşüğe farklı anlarda
// inebildiği için gerçek değer yazılandan yüksek olabilir, düşük olamaz. Asıl tehlike işareti başarısız
// ayırmadır: o da ayrıca sayılır. Hepsi ağ görevinde çalışır (açılışın başı hariç: o sırada görev yok).
static const char RAM_ACILIS[] = "açılış (WiFi bağlanıp 5 sn geçene kadar)";
static const char RAM_OTURUM[] = "oturum";
// 2.9.9 (inceleme A2/A3): en dar an boşta bekleme (uyandırma motoru + varsa TLS yedeği). Oturum ya da arka plan
// işi bitince başlar, bir sonrakinin başında yazılır.
static const char RAM_BOSTA[] = "boşta";
static const char *ramAsama = nullptr;
static uint32_t ramAsamaAt = 0;
static size_t ramAsamaBos = 0, ramAsamaBlok = 0;

static void ramAsamaBitir() {
  if (!ramAsama) return;
  size_t mn = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
  heap_caps_monitor_local_minimum_free_size_stop();
  Log.printf("[bellek] %s: iç RAM en düşük %u B (başta boş %u KB, en büyük blok %u KB; %u ms)\n", ramAsama, (unsigned)mn,
             (unsigned)(ramAsamaBos / 1024), (unsigned)(ramAsamaBlok / 1024), (unsigned)(millis() - ramAsamaAt));
  ramAsama = nullptr;
}
static void ramAsamaBasla(const char *ad) {
  ramAsamaBitir();
  ramAsamaBos = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  ramAsamaBlok = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
  if (heap_caps_monitor_local_minimum_free_size_start() != ESP_OK) return;
  ramAsama = ad;
  ramAsamaAt = millis();
}

// Başarısız bellek ayırma: kayıt kesmede değil, bu sayaçla ana döngüde yazılır
static volatile uint32_t ayirmaHata = 0, ayirmaHataBoy = 0, ayirmaHataCaps = 0;
static const char *volatile ayirmaHataYer = nullptr;
static void ayirmaHatasi(size_t boy, uint32_t caps, const char *yer) {
  ayirmaHata = ayirmaHata + 1;
  ayirmaHataBoy = (uint32_t)boy;
  ayirmaHataCaps = caps;
  ayirmaHataYer = yer;
}
static void ayirmaHatasiYaz() {
  static uint32_t yazilan = 0;
  uint32_t n = ayirmaHata;
  if (n == yazilan) return;
  bool ic = (ayirmaHataCaps & MALLOC_CAP_SPIRAM) == 0;
  Log.printf("[bellek] UYARI: bellek ayrılamadı (%u kez, açılıştan beri %u): son istek %u B, %s, %s\n", (unsigned)(n - yazilan),
             (unsigned)n, (unsigned)ayirmaHataBoy, ic ? "iç RAM" : "PSRAM", ayirmaHataYer ? ayirmaHataYer : "?");
  yazilan = n;
}

// Cihazın kendi şifreli bağlantısı için hazırlık: uyandırma motoru kalkar, WiFi uyanır. false: oturum açıldı.
// ad: iç RAM ölçümünde aşamanın adı
// 2.9.39: TLS belleği PSRAM'deyken motor kalkmaz, istek beklerken de dinler; duyarsa istek yarıda bırakılır
// (httpsBekleme). Eskiden oturumdan sonra 6-7 sn "Hey Nova" duyulmuyordu.
static bool agIsiBasla(const char *ad, bool wifiUyansin = true) {
  linkSetNetBusy(!tlsPsramda() || !wifiUyansin);
  linkLoop();                                    // uyandırma motoru kalksın (iç RAM bağlantıya kalsın)
  if (linkState() != LINK_IDLE) { linkSetNetBusy(false); return false; }
  if (wifiUyansin) wifiUyandir();
  ramAsamaBasla(ad);
  return true;
}
static volatile bool agIsiBitti = false;        // ağ görevi yazar, ana döngü okur (2.9.9)
static void agIsiBitir() {
  ramAsamaBasla(RAM_BOSTA);                      // işin satırını yazar, boşta ölçümü başlar
  linkSetNetBusy(false);
  agIsiBitti = true;                             // ekran kısıksa ana döngü WiFi'yi yeniden tasarrufa alır
}

// Oturum sonu not çıkarma (hafızanın emniyet ağı): oturum kapandıktan 2 sn sonra, boştayken
static bool notAdimi() {
  uint32_t now = millis();
  if (!notBekliyor() || !wifiUp || otaActive || yankiOlcuyor || linkState() != LINK_IDLE) return false;
  if (now - oturumBittiAt < 2000 || (notSonDeneme && now - notSonDeneme < 60000)) return false;
  notSonDeneme = now;
  if (!agIsiBasla("not çıkarma")) return true;
  char rapor[700];
  bool bitti = notCikar(todayYmd(), rapor, sizeof(rapor));
  agIsiBitir();
  if (bitti || httpsKesildi()) notSonDeneme = 0;
  if (httpsKesildi()) { Log.println("[hafıza] not çıkarma bırakıldı: Nova uyandırıldı, sonraki oturumdan sonra yapılacak"); return true; }
  Log.printf("[hafıza] konuşmadan: %s (%u ms)%s\n", rapor, (unsigned)(millis() - now), bitti ? "" : "; bir dakika sonra yeniden denenecek");
  return true;
}

static void havaAdimi() {
#if HAVA_ACIK
  uint32_t now = millis();
  static uint32_t ekranAt = 0;                  // uyku ekranındaki kısa hava (özet eskiyince silinir)
  if (!ekranAt || now - ekranAt > 30000) {
    ekranAt = now | 1;
    char k[40];
    uiSetHava(havaKisa(k, sizeof(k), now) ? k : "");
  }
  if (!wifiUp || otaActive || yankiOlcuyor || linkState() != LINK_IDLE || now < 15000) return;
  if (havaSonDeneme && now - havaSonDeneme < HAVA_TEKRAR_MS) return;
  uint32_t al = havaAlindiMs();
  if (al && now - al < HAVA_YENILE_MS) return;
  havaSonDeneme = now;
  if (!agIsiBasla("hava")) return;
  char err[80];
  bool ok = havaCek(err, sizeof(err));
  agIsiBitir();
  if (ok) {
    char b[700];
    havaYazi(b, sizeof(b), millis());
    char k[40];
    if (havaKisa(k, sizeof(k), millis())) uiSetHava(k);
    Log.printf("[hava] %s (%u ms)\n", b, (unsigned)(millis() - now));
  } else {
    Log.printf("[hava] alınamadı: %s (%u dk sonra yeniden denenecek)\n", err, (unsigned)(HAVA_TEKRAR_MS / 60000));
  }
#endif
}

// Oda ısı ölçeri: boştayken ISIOLCER_TEKRAR_MS'de bir, Bluetooth birkaç saniye kurulup kaldırılır.
// Bluetooth kurulamazsa (iç RAM) iki denemeden sonra yeniden başlatılana kadar bırakılır; "/oda" yine dener.
static bool isiolcerAdimi() {
#if ISIOLCER_ACIK
  static uint32_t sonDeneme = 0;
  static int kurulamadi = 0;
  uint32_t now = millis();
  bool istek = odaIstek;
  if (!wifiUp || otaActive || yankiOlcuyor || linkState() != LINK_IDLE) return false;
  if (!istek) {
    if (now < 30000 || kurulamadi >= 2) return false;
    if (sonDeneme && now - sonDeneme < ISIOLCER_TEKRAR_MS) return false;
  }
  odaIstek = false;
  sonDeneme = now | 1;
  // WiFi uyandırılmaz: Bluetooth açıkken WiFi'nin güç tasarrufunda olması ESP-IDF'in önerisi
  if (!agIsiBasla("ısı ölçer", false)) return true;
  WiFi.setSleep(true);
  size_t bos = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  IsiOkuma o;
  char rapor[220];
  bool ok = false;
  if (bos < ISIOLCER_MIN_IC_RAM) {
    snprintf(rapor, sizeof(rapor), "atlandı: iç RAM %u KB boş, Bluetooth için en az %u KB gerekli", (unsigned)(bos / 1024),
             (unsigned)(ISIOLCER_MIN_IC_RAM / 1024));
  } else {
    ok = isiolcerTara(ISIOLCER_SURE_MS, o, rapor, sizeof(rapor));
    if (!ok && strstr(rapor, "kurulamadı")) kurulamadi++;
    else kurulamadi = 0;
  }
  agIsiBitir();
#if BOSTA_WIFI_UYKU
  if (!wifiUyuyor) WiFi.setSleep(false);        // ekran kısılmadıysa eski hali
#else
  WiFi.setSleep(false);
#endif
  if (ok) {
    portENTER_CRITICAL(&odaKilit);
    odaOkuma = o;
    odaAlindi = millis() | 1;
    portEXIT_CRITICAL(&odaKilit);
  }
  Log.printf("[oda] %s (%u ms)%s\n", rapor, (unsigned)(millis() - now),
             kurulamadi >= 2 ? "; Bluetooth bir sonraki açılışa kadar kapalı (\"/oda\" ile yine denenir)" : "");
  return true;
#else
  return false;
#endif
}

// Gündem özeti: GUNDEM_SAATLER'deki her saatten sonra bir kez. İstek arka planda çalışır; kart bırakıp yoklar,
// her bağlantıda uyandırma motoru yalnızca 1-2 sn kalkar.
static uint32_t gundemSonDeneme = 0;
static int gundemHata = 0;
static int64_t gundemAtla = 0;                   // başarısız saat: bir sonraki gündem saatine kadar denenmez
static volatile bool kaydetGundem = false;       // ana döngü NVS'ye yazar

static void gundemTarih(int64_t t, char *out, size_t cap) {
  static const char *const GUN[7] = {"Pazar", "Pazartesi", "Salı", "Çarşamba", "Perşembe", "Cuma", "Cumartesi"};
  int y, a, g, s, d, hg;
  hafiza::yerelTakvim(t, &y, &a, &g, &s, &d, &hg);
  snprintf(out, cap, "%02d.%02d.%04d %s, saat %02d:%02d", g, a, y, GUN[hg % 7], s, d);
}

static bool gundemAdimi() {
#if GUNDEM_ACIK
  uint32_t now = millis();
  if (!wifiUp || otaActive || yankiOlcuyor || linkState() != LINK_IDLE || now < 20000) return false;
  int64_t t = (int64_t)time(nullptr);
  if (t < 1700000000) return false;
  char hata[240] = "";
  if (gundemBekliyor()) {
    if (now - gundemSonDeneme < GUNDEM_YOKLA_MS) return false;
    gundemSonDeneme = now;
    if (!agIsiBasla("gündem (yoklama)")) return true;
    int r = gundemYokla(t, hata, sizeof(hata));
    agIsiBitir();
    if (r > 0) {
      gundemHata = 0;
      kaydetGundem = true;
      Log.printf("[gündem] alındı (%u bayt):\n%s\n", (unsigned)strlen(gundemMetni()), gundemMetni());
    } else if (r < 0) {
      gundemAtla = t;
      Log.printf("[gündem] alınamadı: %s (bir sonraki gündem saatinde yeniden)\n", hata);
    }
    return true;
  }
  if (gundemSonDeneme && now - gundemSonDeneme < GUNDEM_TEKRAR_MS) return false;
  int64_t son = gundemVakti() > gundemAtla ? gundemVakti() : gundemAtla;
  if (!gundemZamani(son, t, YEREL_SAAT_FARKI)) return false;
  gundemSonDeneme = now;
  if (!agIsiBasla("gündem (istek)")) return true;
  char tarih[64];
  gundemTarih(t, tarih, sizeof(tarih));
  int r = gundemBaslat(t, tarih, hata, sizeof(hata));
  agIsiBitir();
  if (r > 0) {
    gundemSonDeneme = now;                       // ilk yoklama GUNDEM_YOKLA_MS sonra
    Log.printf("[gündem] istendi (%u ms); arka planda hazırlanıyor\n", (unsigned)(millis() - now));
  } else if (r < 0 || ++gundemHata >= 3) {
    gundemHata = 0;
    gundemAtla = t;
    Log.printf("[gündem] istenemedi: %s (bir sonraki gündem saatinde yeniden)\n", hata);
  } else {
    Log.printf("[gündem] istenemedi: %s (%u dk sonra yeniden)\n", hata, (unsigned)(GUNDEM_TEKRAR_MS / 60000));
  }
  return true;
#else
  return false;
#endif
}

// TLS biletini oturumdan önce hazırlar (2.9.39): açılıştan sonraki ilk konuşma da kısa el sıkışmayla (~1,3 sn erken) açılır
static bool biletAdimi() {
  static uint32_t son = 0;
  static int olmadi = 0;
  uint32_t now = millis();
  if (!tlsPsramda() || !wifiUp || otaActive || yankiOlcuyor || linkState() != LINK_IDLE || ramAsama == RAM_ACILIS) return false;
  if (olmadi >= 3 || (son && now - son < 10UL * 60 * 1000) || OturumluTls::biletTaze(TLS_BILET_YENILE_MS)) return false;
  son = now | 1;
  if (!agIsiBasla("TLS bileti")) return true;
  bool ok = false;
  {
    OturumluTls c;
    c.useBuiltinCACertBundle();
    c.setHandshakeTimeout(8);
    ok = c.baglan(OPENAI_HOST, 443, 5000);
    c.kapat();
  }
  agIsiBitir();
  olmadi = OturumluTls::biletTaze(TLS_BILET_YENILE_MS) ? 0 : olmadi + 1;
  Log.printf("[ağ] TLS bileti %s (%u ms)\n", !olmadi ? "hazır" : ok ? "verilmedi" : "alınamadı", (unsigned)(millis() - now));
  return true;
}

static TaskHandle_t netH = nullptr;
static void oturumSonu();
static void netTask(void *) {
  bool oturumda = false;
  bool notBekle = false;
  for (;;) {
    // 2.9.23 (inceleme A6): bekleyen not çıkarma varken uyandırma motorunu 1,5. sn'de kurup 2,0. sn'de kaldırma
    bool notHazir = notBekliyor() && wifiUp && !otaActive && !yankiOlcuyor && !notSonDeneme &&
                    !tlsPsramda() && linkState() == LINK_IDLE && millis() - oturumBittiAt < 3000;
    if (notHazir != notBekle) {
      notBekle = notHazir;
      linkSetNetBusy(notHazir);
    }
    linkLoop();
    eesAdim();                                   // 2.9.34: EES475 koşucusu
    bool aktif = linkState() != LINK_IDLE;
    if (oturumda && !aktif) {
      if (ramAsama == RAM_OTURUM) ramAsamaBasla(RAM_BOSTA);
      oturumSonu();
    }
    oturumda = aktif;
    if (ramAsama == RAM_ACILIS && ((wifiUpAt && millis() - wifiUpAt > 5000) || millis() > 60000)) ramAsamaBasla(RAM_BOSTA);
    if (!eesAktif() && !notAdimi() && !biletAdimi() && !gundemAdimi() && !isiolcerAdimi()) havaAdimi();   // testte arka plan işi yok
    vTaskDelay(pdMS_TO_TICKS(linkState() == LINK_IDLE ? 20 : (transport.available() > 0 ? 1 : 2)));
  }
}
// ---------------------------------------------------------------- EES475 test kipi (2.9.34)
// Ders projesi ölçümü (NOVA_V2_EES475_TEST_KIPI.md): dört ses yolu (ws_pcm_24k, ws_pcm_16k, ws_g711_8k,
// webrtc_opus_16k) aynı cümlelerle. Cümleler panelden flaşa yüklenir (ees475.cpp), koşucu (ees475_kosucu.h) ağ
// görevinde çalışır, her cümle için bir JSON satırı flaştaki kayda yazılır (panelden "Kaydı indir").
// Komutlar sayfada ya da Serial'de satır olarak: /ees ... (printHelp). Ayarlar kartta saklanır.
static ees475::Ayar eesAyar;
static int eesOpBit = RTC_OPUS_BIT_HIZI, eesOpKar = RTC_OPUS_KARMASIKLIK;   // test kipinin Opus ayarı
static int sesBicimi = GPTLIVE_AUDIO_RATE == 16000 ? gptlive::BICIM_PCM16 : gptlive::BICIM_PCM24;   // normal kullanımın biçimi
static int agKip = 0;                            // 0: kayıtlı ağ (bulunamazsa NovaTest de denenir), 1: yalnızca NovaTest
static bool agNovaTest = false;                  // şu an denenen ağ NovaTest mi
static bool eesOncekiAraya = false, eesOncekiUyan = true;
static volatile bool eesAyarDegisti = false;      // ikisi saklandı, test bitince geri alınacak
static char eesSonBilgi[128] = "";
static const char NOVATEST_SSID[] = "NovaTest", NOVATEST_PASS[] = "12345678";

static bool eesAktif() { return ees475::kosucu.aktif(); }
static void eesAdim() { ees475::kosucu.adim(); }

static void wifiBaslat(bool sonraki) {
  if (agKip == 1) agNovaTest = true;
  else agNovaTest = sonraki ? !agNovaTest : false;
  const char *ssid = agNovaTest ? NOVATEST_SSID : (const char *)WIFI_SSID;
  WiFi.begin(ssid, agNovaTest ? NOVATEST_PASS : (const char *)WIFI_PASS);
  if (!sonraki || agNovaTest) Log.printf("[ağ] WiFi'ye bağlanılıyor: %s%s\n", ssid, agNovaTest && agKip == 0 ? " (kayıtlı ağ bulunamadı)" : "");
}

// ---- koşucunun ortamı (ağ görevinde çağrılır)
static uint32_t eesMs() { return millis(); }
static bool eesYolHazirla(int y) {
  if (y == ees475::Y_OPUS) {
#ifdef NOVA_RTC
    if (!rtcHazir) return false;
    rtcOpusAyarla(eesOpBit, eesOpKar);
    linkTasimaIste(&rtcTasima);
    return true;
#else
    return false;
#endif
  }
  gptlive::setBicim(y == ees475::Y_G711 ? gptlive::BICIM_G711 : y == ees475::Y_PCM16 ? gptlive::BICIM_PCM16 : gptlive::BICIM_PCM24);
#ifdef NOVA_RTC
  linkTasimaIste(nullptr);                       // WebSocket
#endif
  return true;
}
static void eesUyandir() { linkWake(); }
static void eesUyut() { linkSleep(); }
static bool eesBosta() { return linkState() == LINK_IDLE; }
static ees475::Sayac eesSayac() {
  ees475::Sayac s;
  linkSayaclar(&s.giden, &s.gelen, &s.kodUs, &s.kodMs);
  return s;
}
static uint32_t eesRam() { return (uint32_t)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024); }
static int eesOpusBit() {
#ifdef NOVA_RTC
  return rtcOpusBit();
#else
  return eesOpBit;
#endif
}
static int eesOpusKar() {
#ifdef NOVA_RTC
  return rtcOpusKar();
#else
  return eesOpKar;
#endif
}
static void eesSatir(const char *j) {
  Log.printf("[ees475] %s\n", j);
  if (!ees475::kayitEkle(j)) Log.println("[ees475] UYARI: kayıt flaşa yazılamadı (dolu olabilir: indir ve \"/ees kayit sil\")");
}
static void eesBilgi(const char *b) {
  Log.printf("[ees475] %s\n", b);
  snprintf(eesSonBilgi, sizeof(eesSonBilgi), "%s", b);
  char sat[260];
  struct tm tm;
  if (getLocalTime(&tm, 0) && tm.tm_year > 120)
    snprintf(sat, sizeof(sat), "# %02d.%02d %02d:%02d:%02d %s | %s", tm.tm_mday, tm.tm_mon + 1, tm.tm_hour, tm.tm_min, tm.tm_sec, FW_VERSION, b);
  else
    snprintf(sat, sizeof(sat), "# %s | %s", FW_VERSION, b);
  ees475::kayitEkle(sat);
}
// Test bitti ya da durdu: kullanıcının ayarları geri gelir (ağ görevinde)
static void eesBitti() {
  linkSetBargeIn(eesOncekiAraya);
  linkSetWakeEnabled(eesOncekiUyan);
  eesAyarDegisti = false;
  gptlive::setBicim(sesBicimi);
#ifdef NOVA_RTC
  rtcOpusAyarla(RTC_OPUS_BIT_HIZI, RTC_OPUS_KARMASIKLIK);
  linkTasimaIste(rtcHazir && rtcSecili ? &rtcTasima : nullptr);
#endif
}

static void eesKur() {
  bool depo = ees475::depoBasla();
  ees475::Ortam o;
  o.ms = eesMs;
  o.cumleOrnek = ees475::cumleOrnek;
  o.cumleKonusan = ees475::cumleKonusan;
  o.cumleOku = ees475::cumleOku;
  o.yolHazirla = eesYolHazirla;
  o.uyandir = eesUyandir;
  o.uyut = eesUyut;
  o.bosta = eesBosta;
  o.sayac = eesSayac;
  o.ramKb = eesRam;
  o.mikDusen = micDropCount;
  o.opusBit = eesOpusBit;
  o.opusKar = eesOpusKar;
  o.satir = eesSatir;
  o.bilgi = eesBilgi;
  o.bitti = eesBitti;
  o.bellek = [](size_t n) -> void * { return psAlloc(n); };
  if (!ees475::kosucu.kur(o)) Log.println("[ees475] UYARI: bellek ayrılamadı; test kipi çalışmaz");
  int y = prefs.getInt("eesYol", ees475::Y_HEPSI);
  eesAyar.yol = y == ees475::Y_HEPSI || (y >= 0 && y < ees475::YOL_N) ? y : ees475::Y_HEPSI;
  eesAyar.cumleN = prefs.getInt("eesN", 10);
  eesAyar.ilkCumle = prefs.getInt("eesIlk", 0);
  snprintf(eesAyar.kosul, sizeof(eesAyar.kosul), "%s", prefs.getString("eesKos", "ref").c_str());
  eesOpBit = prefs.getInt("opBit", RTC_OPUS_BIT_HIZI);
  eesOpKar = prefs.getInt("opKar", RTC_OPUS_KARMASIKLIK);
  int b = prefs.getInt("sesBic", sesBicimi);
  if (b >= gptlive::BICIM_PCM24 && b <= gptlive::BICIM_G711) sesBicimi = b;
  gptlive::setBicim(sesBicimi);
  agKip = prefs.getInt("agKip", 0) == 1 ? 1 : 0;
  char d[120];
  ees475::depoDurum(d, sizeof(d));
  Log.printf("[ees475] %s | ses biçimi %s | test: yol %s, koşul %s, %d cümle, Opus %d kb/sn karmaşıklık %d | ağ %s%s\n", d,
             gptlive::bicimAdi(sesBicimi), ees475::yolKodu(eesAyar.yol), eesAyar.kosul, eesAyar.cumleN, eesOpBit / 1000, eesOpKar,
             agKip ? "NovaTest" : "kayıtlı (yoksa NovaTest)", depo ? "" : " | UYARI: depo yok");
}

static void eesDurumJson(JsonObject e) {
  auto &k = ees475::kosucu;
  e["aktif"] = k.aktif();
  e["kip"] = k.kipAdi();
  e["yol"] = ees475::yolKodu(k.aktif() ? k.yol() : eesAyar.yol);
  e["ayarYol"] = ees475::yolKodu(eesAyar.yol);
  e["kosul"] = k.aktif() ? k.ayar().kosul : eesAyar.kosul;
  e["cumleN"] = eesAyar.cumleN;
  e["ilk"] = eesAyar.ilkCumle + 1;
  e["cumle"] = k.cumle() + 1;
  e["biten"] = k.bitenCumle();
  e["toplam"] = k.toplamCumle();
  e["yuklu"] = ees475::yukluSayi();
  e["maske"] = ees475::yukluMaske();
  e["bicim"] = gptlive::bicimAdi(sesBicimi);
  e["opusBit"] = eesOpBit / 1000;
  e["opusKar"] = eesOpKar;
  e["ag"] = agKip ? "novatest" : "ev";
  e["ssid"] = wifiUp ? WiFi.SSID() : String("");
  e["kayitSatir"] = ees475::kayitSatir();
  e["kayitKB"] = (unsigned)(ees475::kayitBoy() / 1024);
  e["kayitKapKB"] = (unsigned)(ees475::kayitKap() / 1024);
  e["bilgi"] = (const char *)eesSonBilgi;
}

// "/ees ..." (sayfa ya da Serial; ana döngü). q: "/ees"den sonrası
static bool eesKomut(const char *q) {
  char b[120];
  snprintf(b, sizeof(b), "%s", q);
  char *kay = nullptr;
  char *k = strtok_r(b, " \t", &kay);
  char *a1 = k ? strtok_r(nullptr, " \t", &kay) : nullptr;
  char *a2 = a1 ? strtok_r(nullptr, " \t", &kay) : nullptr;
  auto &kos = ees475::kosucu;
  bool bosta = linkState() == LINK_IDLE && !kos.aktif();
  if (!k || !strcmp(k, "durum")) {
    char d[120];
    ees475::depoDurum(d, sizeof(d));
    Log.printf("[ees475] %s | %s | ses biçimi %s | yol %s, koşul %s, s%02d..s%02d, Opus %d kb/sn karmaşıklık %d | ağ %s (%s)\n",
               kos.aktif() ? kos.kipAdi() : "boşta", d, gptlive::bicimAdi(sesBicimi), ees475::yolKodu(eesAyar.yol), eesAyar.kosul,
               eesAyar.ilkCumle + 1, eesAyar.ilkCumle + eesAyar.cumleN, eesOpBit / 1000, eesOpKar, agKip ? "NovaTest" : "kayıtlı",
               wifiUp ? WiFi.SSID().c_str() : "bağlı değil");
    return true;
  }
  if (!strcmp(k, "baslat")) {
    if (kos.aktif()) { Log.println("[ees475] zaten çalışıyor"); return true; }
    if (otaActive) return true;
    if (!eesAyarDegisti) {                         // ikinci "başlat" (koşucu daha başlamadı) kapatılmış ayarı saklamasın (2.9.40)
      eesOncekiAraya = linkBargeIn();
      eesOncekiUyan = wakeMode() != WAKE_OFF;
      eesAyarDegisti = true;
    }
    linkSetBargeIn(false);                         // dört yolda da araya girme kapalı
    linkSetWakeEnabled(false);
    kos.baslat(eesAyar);
    return true;
  }
  if (!strcmp(k, "durdur")) { kos.durdur(); return true; }
  if (!strcmp(k, "kayit")) {
    if (a1 && !strcmp(a1, "sil")) {
      if (kos.aktif()) { Log.println("[ees475] test sürerken kayıt silinmez"); return true; }
      Log.printf("[ees475] kayıt %s\n", ees475::kayitSil() ? "silindi" : "SİLİNEMEDİ");
    } else {
      Log.printf("[ees475] kayıt: %d satır, %u KB (panelde \"Kaydı indir\")\n", ees475::kayitSatir(), (unsigned)(ees475::kayitBoy() / 1024));
    }
    return true;
  }
  if (!strcmp(k, "bicim")) {
    int v = a1 ? (!strcmp(a1, "pcm24") ? gptlive::BICIM_PCM24 : !strcmp(a1, "pcm16") ? gptlive::BICIM_PCM16 : !strcmp(a1, "g711") ? gptlive::BICIM_G711 : -1) : -1;
    if (v < 0) { Log.println("[ees475] /ees bicim pcm24 | pcm16 | g711"); return true; }
    if (!bosta) { Log.println("[ees475] ses biçimi yalnızca uykudayken değişir"); return true; }
    sesBicimi = v;
    gptlive::setBicim(v);
    prefs.putInt("sesBic", v);
    Log.printf("[ees475] ses biçimi %s (sonraki oturumda; WebSocket'te geçerli, WebRTC'de Opus)\n", gptlive::bicimAdi(v));
    return true;
  }
  if (kos.aktif()) { Log.println("[ees475] test sürerken ayar değişmez; önce /ees durdur"); return true; }
  if (!strcmp(k, "yol")) {
    int y = ees475::yolBul(a1);
    if (y < -1) { Log.println("[ees475] /ees yol ws_pcm_24k | ws_pcm_16k | ws_g711_8k | webrtc_opus_16k | hepsi"); return true; }
    eesAyar.yol = y;
    prefs.putInt("eesYol", y);
  } else if (!strcmp(k, "opus")) {
    int bit = a1 ? atoi(a1) : 0, kar = a2 ? atoi(a2) : eesOpKar;
    if (bit > 0 && bit <= 64) bit *= 1000;
    if (bit < 6000 || bit > 64000 || kar < 0 || kar > 10) { Log.println("[ees475] /ees opus <6-64 kb/sn> <karmaşıklık 0-10>"); return true; }
    eesOpBit = bit;
    eesOpKar = kar;
    prefs.putInt("opBit", bit);
    prefs.putInt("opKar", kar);
  } else if (!strcmp(k, "kosul")) {
    if (!a1) { Log.println("[ees475] /ees kosul <etiket> (ref, bw_100k, loss_3p ...)"); return true; }
    snprintf(eesAyar.kosul, sizeof(eesAyar.kosul), "%s", a1);
    prefs.putString("eesKos", eesAyar.kosul);
  } else if (!strcmp(k, "cumle")) {
    int n = a1 ? atoi(a1) : 0, ilk = a2 ? atoi(a2) - 1 : 0;
    if (n < 1 || n > 20 || ilk < 0 || ilk + n > 20) { Log.println("[ees475] /ees cumle <sayı 1-20> [ilk cümle, 1'den]"); return true; }
    eesAyar.cumleN = n;
    eesAyar.ilkCumle = ilk;
    prefs.putInt("eesN", n);
    prefs.putInt("eesIlk", ilk);
  } else if (!strcmp(k, "sil")) {
    int i = a1 && !strcmp(a1, "hepsi") ? -1 : (a1 ? atoi(a1 + (a1[0] == 's')) - 1 : -2);
    if (i < -1 || i >= 20) { Log.println("[ees475] /ees sil <1-20 | hepsi>"); return true; }
    Log.printf("[ees475] cümle %s\n", ees475::cumleSil(i) ? "silindi" : "silinemedi");
    return true;
  } else if (!strcmp(k, "ag")) {
    int m = a1 && !strcmp(a1, "novatest") ? 1 : (a1 && !strcmp(a1, "ev") ? 0 : -1);
    if (m < 0) { Log.println("[ees475] /ees ag ev | novatest"); return true; }
    if (linkState() != LINK_IDLE) { Log.println("[ees475] ağ yalnızca uykudayken değişir"); return true; }
    agKip = m;
    prefs.putInt("agKip", m);
    Log.printf("[ees475] ağ: %s; yeniden bağlanılıyor (panel yeni ağdaki adreste açılır: nova.local)\n", m ? "NovaTest" : "kayıtlı ağ");
    WiFi.disconnect();
    wifiBaslat(false);
    lastWifiKick = millis();
    return true;
  } else {
    Log.printf("[ees475] bilinmeyen komut: %s ('?' ile liste)\n", k);
    return true;
  }
  Log.printf("[ees475] ayar: yol %s, koşul %s, s%02d..s%02d, Opus %d kb/sn karmaşıklık %d\n", ees475::yolKodu(eesAyar.yol), eesAyar.kosul,
             eesAyar.ilkCumle + 1, eesAyar.ilkCumle + eesAyar.cumleN, eesOpBit / 1000, eesOpKar);
  return true;
}

// ---------------------------------------------------------------- cihaz araçları (Aşama 5)
// Arka modelin çağırdığı araçlar ağ görevinde çalışır. Kalıcı kayıt (prefs) ve ekran ana döngüde yapılır.
static volatile bool kaydetSes = false;
static volatile int kaydetAraya = -1, kaydetUyandirma = -1, kaydetSesTonu = -1, kaydetHiz = -1, kaydetEnerji = -1, kaydetAtilgan = -1;
static volatile int istenenParlaklik = -1;        // araç parlaklık istedi: ana döngü uygular ve saklar
static int normalParlaklik = DEFAULT_BRIGHTNESS;  // kullanıcının seçtiği parlaklık (boşta kısılınca buna döner)

static int64_t simdiEpoch() {
  time_t t = time(nullptr);
  return t > 1700000000 ? (int64_t)t : 0;
}
static int aracSes() { return spkGetVolume(); }
static void aracSesAyarla(int v) { spkSetVolume(v); kaydetSes = true; }
static int aracParlaklik() { return normalParlaklik; }
static void aracParlaklikAyarla(int v) { istenenParlaklik = v; }
static uint32_t aracMs() { return millis(); }

static bool aracAyar(const char *ad, const char *deger, char *msg, size_t cap) {
  char d[48];
  hafiza::katla(deger, d, sizeof(d));
  if (!strcmp(ad, "barge_in")) {
    bool on = !strcmp(d, "on") || !strcmp(d, "acik") || !strcmp(d, "true") || !strcmp(d, "ac") || !strcmp(d, "evet");
    bool off = !strcmp(d, "off") || !strcmp(d, "kapali") || !strcmp(d, "false") || !strcmp(d, "kapat") || !strcmp(d, "hayir");
    if (!on && !off) { snprintf(msg, cap, "Hata: değer on ya da off olmalı."); return false; }
    if (on && echoDelaySamples() < 0) {
      snprintf(msg, cap, "Araya girme için önce yankı ölçümü gerekiyor: kullanıcı oturum kapalıyken cihazın sayfasından \"Yankı ölç\"e basmalı.");
      return false;
    }
    linkSetBargeIn(on);
    kaydetAraya = on ? 1 : 0;
    snprintf(msg, cap, "Araya girme %s; bir sonraki konuşmadan itibaren geçerli.", on ? "açıldı" : "kapatıldı");
    return true;
  }
  // 2.9.37: panelden gelir; modelin araç tanımında yok
  if (!strcmp(ad, "cut_by_model") || !strcmp(ad, "detailed_log")) {
    bool on = !strcmp(d, "on"), off = !strcmp(d, "off");
    if (!on && !off) { snprintf(msg, cap, "Hata: değer on ya da off olmalı."); return false; }
    if (!strcmp(ad, "detailed_log")) {
      ayrintiliKayit(on);
      snprintf(msg, cap, "Ayrıntılı kayıt %s.", on ? "açık" : "kapalı");
      return true;
    }
    kesmeModelde(on);
    snprintf(msg, cap, "%s", on ? "Birlikte konuşma açık: susma kararı Nova'da." : "Birlikte konuşma kapalı: araya girince cihaz susturur.");
    return true;
  }
  if (!strcmp(ad, "wake_sensitivity")) {
    int m = !strcmp(d, "off") || !strcmp(d, "kapali") ? WAKE_OFF
            : !strcmp(d, "normal") ? WAKE_NORMAL
            : !strcmp(d, "sensitive") || !strcmp(d, "hassas") ? WAKE_SENSITIVE
            : !strcmp(d, "very sensitive") || !strcmp(d, "cok hassas") ? WAKE_VERY : -1;
    if (m < 0) { snprintf(msg, cap, "Hata: değer off, normal, sensitive ya da very_sensitive olmalı."); return false; }
    wakeSetMode(m);
    linkSetWakeEnabled(m != WAKE_OFF);
    linkWakeRearm();
    kaydetUyandirma = m;
    snprintf(msg, cap, "Uyandırma sözü: %s.%s", wakeModeName(m), m == WAKE_OFF ? " Artık \"Hey Nova\" ile uyanmaz; BOOT düğmesiyle uyanır." : "");
    return true;
  }
  if (!strcmp(ad, "voice")) {
    int i = -1;
    char k[24];
    for (int j = 0; j < VOICE_N && i < 0; j++) { hafiza::katla(VOICES[j], k, sizeof(k)); if (!strcmp(k, d)) i = j; }
    if (i < 0) { snprintf(msg, cap, "Hata: '%s' diye bir ses yok. Bazıları: marin, cedar, gleam, coral, sage, verse, ballad.", deger); return false; }
    linkSetVoice(VOICES[i]);
    kaydetSesTonu = i;
    snprintf(msg, cap, "Konuşma sesi %s yapıldı; bir sonraki konuşmada geçerli olacak.", VOICES[i]);
    return true;
  }
  if (!strcmp(ad, "speech_eagerness")) {         // 2.9.41: sesle de değişir
    int i = sestarzi::atilganCoz(d);
    if (i < 0) { snprintf(msg, cap, "Hata: değer low, medium ya da high olmalı."); return false; }
    linkSetSpeechEagerness(ATILGAN[i]);
    kaydetAtilgan = i;
    snprintf(msg, cap, "Atılganlık %s yapıldı; bir sonraki konuşmada geçerli olacak.", i ? ATILGAN[i] : "varsayılan (medium)");
    return true;
  }
  // Konuşma hızı ve enerjisi (2.9.5): panelden gelir; modelin araç tanımında yok
  if (!strcmp(ad, "speech_pace") || !strcmp(ad, "speech_energy")) {
    bool hiz = !strcmp(ad, "speech_pace");
    int v = hiz ? sestarzi::hizCoz(d) : sestarzi::enerjiCoz(d);
    if (v < 0) {
      snprintf(msg, cap, "Hata: değer %s olmalı.", hiz ? "slow, normal ya da fast" : "calm, normal ya da lively");
      return false;
    }
    if (hiz) { sesHiz = v; kaydetHiz = v; } else { sesEnerji = v; kaydetEnerji = v; }
    snprintf(msg, cap, "Konuşma %s %s; bir sonraki konuşmada geçerli olacak.", hiz ? "hızı" : "enerjisi",
             hiz ? sestarzi::hizAdi(v) : sestarzi::enerjiAdi(v));
    return true;
  }
  snprintf(msg, cap, "Hata: '%s' diye bir ayar yok.", ad);
  return false;
}

static void aracDurum(char *out, size_t cap) {
  struct tm tm;
  char saat[16] = "bilinmiyor";
  if (getLocalTime(&tm, 0) && tm.tm_year > 120) snprintf(saat, sizeof(saat), "%02d:%02d", tm.tm_hour, tm.tm_min);
  int rssi = WiFi.RSSI();
  const char *wq = !wifiUp ? "bağlı değil" : rssi > -60 ? "güçlü" : rssi > -72 ? "orta" : "zayıf";
  int pct = batPercent();
  char pil[40];
  if (pct >= 0) snprintf(pil, sizeof(pil), "%%%d (%.2f V)", pct, batVolts());
  else snprintf(pil, sizeof(pil), "ölçülemiyor");
  snprintf(out, cap, "Pil %s; WiFi %s (%d dBm); ses %%%d; ekran parlaklığı %%%d; uyandırma sözü: %s; araya girme: %s; "
           "konuşma sesi: %s; atılganlık (speech_eagerness): %s; saat %s; kurulu zamanlayıcı/alarm: %d; hafızada %d not; yazılım %s.",
           pil, wq, rssi, spkGetVolume(), normalParlaklik, wakeModeName(wakeMode()), linkBargeIn() ? "açık" : "kapalı",
           linkVoiceName(), linkSpeechEagerness()[0] ? linkSpeechEagerness() : "varsayılan (medium)", saat, hafiza::zamanlayiciSayisi(), hafiza::notSayisi(), FW_VERSION);
  char oda[96];
  uint32_t yas = 0;
  size_t n = strlen(out);
  if (odaYazi(oda, sizeof(oda), &yas) && n < cap)
    snprintf(out + n, cap - n, " Oda (ısı ölçer, %u dk önce): %s.", (unsigned)(yas / 60000), oda);
}

// ---------------------------------------------------------------- nova.local paneli
// Sayfanın /durum isteği: cihazın o anki hali tek JSON'da. Büyük olduğu için belleği PSRAM'den alır (ortak psJsonAlloc, 2.9.23).

static void panelNot(void *c, int id, int32_t ymd, char kaynak, const char *metin) {
  JsonObject o = ((JsonArray *)c)->add<JsonObject>();
  o["id"] = id;
  char t[8] = "";
  if (ymd > 0) snprintf(t, sizeof(t), "%02d.%02d", (int)(ymd % 100), (int)(ymd / 100 % 100));
  o["t"] = (const char *)t;
  char k[2] = {kaynak, 0};
  o["k"] = (const char *)k;
  o["m"] = metin;
}

static void panelZaman(void *c, int id, char tur, const char *etiket, int64_t vakit) {
  JsonObject o = ((JsonArray *)c)->add<JsonObject>();
  int64_t simdi = simdiEpoch();
  o["id"] = id;
  o["tur"] = tur == hafiza::ALARM ? "alarm" : "zamanlayıcı";
  o["e"] = etiket;
  char s[24];
  hafiza::saatYaz(vakit, simdi, s, sizeof(s));
  o["s"] = (const char *)s;
  o["sn"] = simdi ? (long)(vakit - simdi) : -1;
}

static char *hexRenk(uint32_t r, char *b) { snprintf(b, 8, "#%06x", (unsigned)r); return b; }

// Panelin "Hız" sekmesi (2.9.38): son açılışlar ve cevaplar, yeniden eskiye. Diziler: sayfada adları var.
static size_t panelHiz(char *out, size_t cap) {
  using namespace gecikme;
  JsonDocument d(psJsonAlloc());
  uint32_t now = millis();
  d["asama"] = (int)linkAsama();
  d["ms"] = now;
  d["tasima"] = linkTasimaAdi();
  d["say"] = (unsigned)K.acilisSay;
  JsonArray ac = d["acilis"].to<JsonArray>();
  for (uint32_t i = 0, n = K.acilisSay; i < n && i < (uint32_t)ACILIS_N; i++) {
    const Acilis a = K.acilis[(n - 1 - i) % ACILIS_N];
    JsonArray x = ac.add<JsonArray>();
    x.add((now - a.ms) / 1000); x.add(a.adres); x.add(a.sifre); x.add(a.kapi); x.add(a.sunucu);
    x.add(a.toplam); x.add(a.onKayit); x.add(a.kisa); x.add(a.webrtc); x.add(a.deneme);
  }
  JsonArray ce = d["cevap"].to<JsonArray>();
  for (uint32_t i = 0, n = K.cevapSay; i < n && i < (uint32_t)CEVAP_N; i++) {
    const Cevap c = K.cevap[(n - 1 - i) % CEVAP_N];
    JsonArray x = ce.add<JsonArray>();
    x.add((now - c.ms) / 1000); x.add(c.yazi); x.add(c.ses); x.add(c.hoparlor);
  }
  size_t n = serializeJson(d, out, cap);
  return n < cap ? n : 0;
}

// Anahtar panelden (2.9.38): yalnızca kimliğini NVS'ten okuyan (ESP-IDF) derlemede. Kayda uzunluğu bile yazılmaz.
static uint32_t anahtarYeniden = 0;
static bool panelAnahtar(const char *a, char *out, size_t cap) {
#ifdef NOVA_KIMLIK_NVS
  if (!kimlikAnahtarYaz(a)) {
    snprintf(out, cap, "Anahtar kaydedilmedi: \"sk-\" ile başlayan tam anahtarı yapıştır.");
    return false;
  }
  Log.println("[kimlik] OpenAI anahtarı panelden değiştirildi; kart yeniden başlıyor");
  snprintf(out, cap, "Anahtar kaydedildi. Nova yeniden başlıyor.");
  anahtarYeniden = millis() | 1;
  return true;
#else
  (void)a;
  snprintf(out, cap, "Bu derlemede anahtar secrets.h'den gelir.");
  return false;
#endif
}

static size_t panelDurum(char *out, size_t cap) {
  JsonDocument d(psJsonAlloc());
  uint32_t now = millis();
  d["v"] = FW_VERSION;
  d["dk"] = now / 60000;
  d["durum"] = otaActive ? "güncelleniyor" : !wifiUp ? "wifi" : linkStateName();
  uint32_t arka = linkBackendSince();
  d["arka"] = arka ? (int)((now - arka) / 1000) : -1;
  d["pil"] = batPercent();
  d["pilV"] = roundf(batVolts() * 100) / 100;
  d["rssi"] = wifiUp ? WiFi.RSSI() : -100;
  int64_t t = simdiEpoch();
  if (t) {
    int y, a, g, sa, dk, hg;
    hafiza::yerelTakvim(t, &y, &a, &g, &sa, &dk, &hg);
    char b[8];
    snprintf(b, sizeof(b), "%02d:%02d", sa, dk);
    d["saat"] = (const char *)b;
  }
  d["ses"] = spkGetVolume();
  d["parlak"] = normalParlaklik;
  {
    uint32_t rs, rn;
    char rb[8];
    uiRenk(&rs, &rn);
    d["renkSen"] = (const char *)hexRenk(rs, rb);
    d["renkNova"] = (const char *)hexRenk(rn, rb);
  }
  d["uyan"] = wakeMode();
  d["uyanMotor"] = wakeEngine();            // 2.9.32: 1 özel model, 0 Espressif
  d["uyanOzel"] = wakeOzelVar();
  d["ekrDma"] = prefs.getBool("ekrDma", false);   // 2.9.32: istenen (yeniden başlayınca)
  d["ekrDmaAcik"] = uiDma();                      // şu an
  d["araya"] = linkBargeIn();
  d["kesmeModelde"] = linkKesmeModelde();
  d["ayrinti"] = linkVerbose();
  d["yankiOlcu"] = echoDelaySamples() >= 0;
  d["temizSes"] = temizSes;
  d["kayit"] = echoRecOn();                 // teşhis kaydı (2.9.6)
  d["kayitDonuk"] = echoRecFrozen();        // 2.9.11: bir olayda donduruldu, indirilmeyi bekliyor
  d["kayitSn"] = ECHO_KAYIT_SN;
  d["ornek"] = (int)ornek.durum;            // uyandırma örneği (2.9.31): 0 yok, 1 kaydediliyor, 2 indirilebilir
  d["ornekSoz"] = ornek.sozlu;
  d["ornekSn"] = (int)(ornek.n / MIC_RATE);
  d["ornekTop"] = UYANMA_ORNEK_SN;
  d["ornekDuy"] = ornek.duyulan;
  d["ornekIndi"] = ornek.indirildi;
  d["nlp"] = echoNlpName(echoGetNlp());
  d["sesTonu"] = linkVoiceName();
  d["model"] = linkModelName();             // 2.9.35
  d["modelYedek"] = linkModelYedekte();
  d["atilganlik"] = linkSpeechEagerness();
  d["tasima"] = linkTasimaAdi();
  eesDurumJson(d["ees"].to<JsonObject>());   // 2.9.34
#ifdef NOVA_RTC
  d["rtcVar"] = rtcHazir;
#else
  d["rtcVar"] = false;
#endif
  d["hiz"] = (int)sesHiz;
  d["enerji"] = (int)sesEnerji;
  d["anahtar"] = linkKeyPresent();
  JsonArray sv = d["sesler"].to<JsonArray>();
  for (int i = 0; i < VOICE_N; i++) sv.add(VOICES[i]);
  JsonArray na = d["notlar"].to<JsonArray>();
  hafiza::notlariGez(panelNot, &na);
  d["notSinir"] = HAFIZA_MAX_NOT;
  JsonArray za = d["zaman"].to<JsonArray>();
  hafiza::zamanlariGez(panelZaman, &za);
  char *b = (char *)psAlloc(1800);
  if (b) {
    if (gundemVakti() && *gundemMetni()) {
      JsonObject go = d["gundem"].to<JsonObject>();
      int64_t gv = gundemVakti();
      hafiza::saatYaz(gv, t ? t : gv, b, 64);
      go["t"] = (const char *)b;
      go["m"] = gundemMetni();
    }
    if (havaYazi(b, 1800, now)) d["hava"] = (const char *)b;
    {
      char oda[96];
      uint32_t yas = 0;
      if (odaYazi(oda, sizeof(oda), &yas)) {
        char ob[128];
        snprintf(ob, sizeof(ob), "%s (%u dk önce)", oda, (unsigned)(yas / 60000));
        d["oda"] = (const char *)ob;
      }
    }
    free(b);
  }
  UsageTally u = usageLoad();
  JsonObject uo = d["ucret"].to<JsonObject>();
  uo["gunSn"] = u.day && u.day == todayYmd() ? u.daySec : 0;
  uo["topSn"] = u.totalSec;
  uo["oturum"] = u.sessions;
  uo["bas"] = u.since;
  uo["dkUsd"] = GPTLIVE_USD_PER_MIN;
  JsonObject co = d["cihaz"].to<JsonObject>();
  co["mik"] = micDiagText();
  co["icRam"] = heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024;
  co["blok"] = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024;
  co["psram"] = ESP.getFreePsram() / 1024;
  char depo[96];
  if (hafiza::flasDurum(depo, sizeof(depo))) co["depo"] = (const char *)depo;
  char ek[120];
  if (uiStatsText(ek, sizeof(ek))) co["ekran"] = (const char *)ek;
  size_t n = serializeJson(d, out, cap);
  return n < cap ? n : 0;                       // sığmadıysa yarım JSON yollanmaz
}

// Sayfadaki ayar, not ve alarm düğmeleri modelin kullandığı araçlarla aynı yoldan geçer
static void panelArac(const char *ad, const char *args, char *out, size_t cap) {
  static const char *const IZINLI[] = {"set_volume", "set_brightness", "change_setting", "remember", "forget",
                                       "set_timer", "set_alarm", "cancel_timer"};
  if (!strcmp(ad, "renk")) {                     // 2.9.38: ekran ve LED'in iki rengi; yalnızca sayfadan
    JsonDocument d(psJsonAlloc());
    const char *s = nullptr, *n = nullptr;
    if (!deserializeJson(d, args)) { s = d["sen"]; n = d["nova"]; }
    auto oku = [](const char *h, uint32_t *r) {
      if (!h || h[0] != '#' || strlen(h) != 7 || strspn(h + 1, "0123456789abcdefABCDEF") != 6) return false;
      *r = strtoul(h + 1, nullptr, 16);
      return true;
    };
    uint32_t rs, rn;
    if (!oku(s, &rs) || !oku(n, &rn)) { snprintf(out, cap, "Hata: renk #rrggbb olmalı."); return; }
    uiSetRenk(rs, rn);
    kaydetRenk = true;
    snprintf(out, cap, "Renkler kaydedildi.");
    Log.printf("[sayfa] renkler: sen %s, nova %s\n", s, n);
    return;
  }
  bool izin = false;
  for (auto a : IZINLI) izin |= !strcmp(ad, a);
  if (!izin) { snprintf(out, cap, "Hata: '%s' sayfadan çağrılamaz.", ad); return; }
  aracCalistir(ad, args, out, cap);
  Log.printf("[sayfa] %s %s -> %s\n", ad, args, out);
}

static void hookTool(const char *name, const char *args, char *out, size_t cap) {
  const char *etiket = aracEtiketi(name);
  if (*etiket) uiSetEtkinlik(etiket);
  aracCalistir(name, args, out, cap);
}
static void hookLine(bool user, const char *text) { if (!eesAktif()) notKonusmaEkle(user, text); }   // 2.9.34: testte not yok

// Oturum kapanınca konuşma not çıkarmaya sıraya alınır. 2.9.9: ağ görevinde (netTask) çağrılır. Konuşmayı
// biriktiren (hookLine), sıraya alan ve modele yollayan (notAdimi) artık aynı görev: kilit gerekmez.
// Önceden ana döngüdeydi; ağ görevi kapanışı ondan önce görüp eski metni yollarken ana döngü yeni konuşmayı
// "bekleyen"e ekliyor, istek dönünce bekliyor=false oluyor, ikinci konuşmadan not çıkmıyordu (inceleme B1).
static void oturumSonu() {
  oturumBittiAt = millis();
  if (notOturumBitti()) Log.println("[hafıza] konuşma bitti; kalıcı notlar birkaç saniye içinde çıkarılacak");
}

// Yerel yedek: "sesi kıs / aç / yüzde 40 yap" modeli beklemeden uygulanır
static void hookHeard(const char *t) {
  if (eesAktif()) return;                        // 2.9.34: test cümleleri komut sayılmaz
  int v = sesliSesKomutu(t, spkGetVolume());
  if (v < 0) return;
  spkSetVolume(v);
  aracYerelSesYapildi(v);
  kaydetSes = true;
  Log.printf("[komut] (sesle) ses seviyesi %%%d\n", v);
}

static void buildBackendText(char *buf, size_t cap) {
  static const char *const GUN[7] = {"Pazar", "Pazartesi", "Salı", "Çarşamba", "Perşembe", "Cuma", "Cumartesi"};
  char when[96] = "";
  struct tm tm;
  if (getLocalTime(&tm, 0) && tm.tm_year > 120)
    snprintf(when, sizeof(when), "Şu an: %02d.%02d.%04d %s, saat %02d:%02d (Türkiye saati). ", tm.tm_mday, tm.tm_mon + 1,
             tm.tm_year + 1900, GUN[tm.tm_wday % 7], tm.tm_hour, tm.tm_min);
  snprintf(buf, cap,
           "%s%s\nCihaz araçları: Kullanıcı ses, ekran parlaklığı, pil ya da cihaz durumu, bir ayar, zamanlayıcı, alarm, "
           "hatırlatıcı ya da hafıza ile ilgili bir şey isterse uygun aracı çağır ve sonucu kısa, doğal bir cümleyle bildir. "
           "Araç hata verirse sebebini kısaca söyle; yapılmış gibi söyleme. Hafıza notunu kullanıcı hakkında, üçüncü şahısla, "
           "tek kısa cümle yaz (ör. 'Kullanıcı kahvesini sütlü içer.'). Alarm saatini 24 saat biçiminde ver; kullanıcı "
           "gün söylemediyse date verme. Göreli süreleri (yarım saat, bir buçuk saat) dakikaya çevir.",
           when, GPTLIVE_BACKEND_NOTE);
}

// ---------------------------------------------------------------- zamanlayıcı ve alarm çalınca
static uint32_t notifyAt = 0;
static char notifyText[240];
static void bostaUyan();

// Üç kez iki ton (880 ve 1320 Hz, 150'şer ms) ve 300 ms ara: yaklaşık 2 sn
static void alarmZili() {
  if (!toneBuf) return;
  const int nota = SPK_RATE * 15 / 100, ara = SPK_RATE * 3 / 10;
  const float fr[2] = {880.0f, 1320.0f};
  int filled = 0;
  auto push = [&](int16_t v) {
    toneBuf[filled++] = v;
    if (filled == TONE_N) { spkWrite((const uint8_t *)toneBuf, TONE_BYTES); filled = 0; }
  };
  for (int r = 0; r < 3; r++) {
    for (int k = 0; k < 2; k++)
      for (int i = 0; i < nota; i++) {
        float env = sinf(PI * i / nota);
        push((int16_t)(BOOT_CHIME_AMP * env * sinf(2.0f * PI * fr[k] * i / SPK_RATE)));
      }
    for (int i = 0; i < ara; i++) push(0);
  }
  if (filled) spkWrite((const uint8_t *)toneBuf, (size_t)filled * 2);
  spkMarkEnd();
}

static void pumpZamanlayici() {
  if (eesAktif()) return;                        // 2.9.34: test sürerken zamanlayıcılar bekler (bitince çalar)
  static uint32_t son = 0;
  uint32_t now = millis();
  if (notifyAt && (int32_t)(now - notifyAt) >= 0) { notifyAt = 0; linkNotify(notifyText); }
  if (now - son < 1000 || notifyAt) return;
  son = now;
  // 2.9.40: Nova konuşurken ya da bağlanırken alarm listede bekler. Eskiden not hemen verilirdi; o cevap vedayla biterse
  // (ya da bağlantı kurulamazsa) oturum kapanıyor, alarm ne zille ne sözle duyuluyordu.
  LinkState ls = linkState();
  if (ls == LINK_SPEAK || ls == LINK_CONNECTING) return;
  int64_t t = simdiEpoch();
  hafiza::Calan c;
  if (!t || !hafiza::calanVar(t, &c)) return;
  bool alarm = c.tur == hafiza::ALARM;
  if (c.kacirildi) {
    Log.printf("[zaman] cihaz kapalıyken geçti, çalınmadı: %s (%s)\n", c.etiket, alarm ? "alarm" : "zamanlayıcı");
    return;
  }
  Log.printf("[zaman] %s çaldı: %s\n", alarm ? "alarm" : "zamanlayıcı", c.etiket);
  snprintf(notifyText, sizeof(notifyText),
           "Cihazdan bildirim: kullanıcının kurduğu %s %s (etiket: %s). Bunu kullanıcıya hemen, tek kısa cümleyle söyle.",
           alarm ? "alarm" : "zamanlayıcının süresi", alarm ? "çaldı" : "doldu", c.etiket);
  char ekran[96];
  snprintf(ekran, sizeof(ekran), "%s: %s", alarm ? "Alarm" : UI_TR("Zamanlayıcı", "Timer"), c.etiket);
  uiText("nova", ekran, true);
  bostaUyan();
  if (linkState() == LINK_IDLE && audioOk && !otaActive) {
    alarmZili();
    notifyAt = now + 2300;                      // zil bitince Nova söyler
  } else {
    linkNotify(notifyText);                     // oturum açık: zilsiz, Nova söyler
  }
}

// ---------------------------------------------------------------- boşta güç: ekran kısılır, WiFi tasarrufa geçer
static bool kisik = false;
static uint32_t bostaBasi = 0;
static void bostaUyan() {
  bostaBasi = millis();
  if (!kisik) return;
  kisik = false;
  uiSetBrightness(normalParlaklik);
#if BOSTA_WIFI_UYKU
  WiFi.setSleep(false);
#endif
}
// ---------------------------------------------------------------- uyandırma örneği kaydı (2.9.31)
// Özel "Hey Nova" modelinin eğitimi için: uykudayken uyandırma motoruna giden ses (uyanma_ornek.h) UYANMA_ORNEK_SN
// saniye PSRAM'e yazılır, panelden /uyanma.wav olarak indirilir. Kayıt sürerken hazır model sözü duyarsa oturum
// açılmaz, saniyesi kayda yazılır (hazır modelin kaçırma oranı). Tampon ilk kayıtta ayrılır; indirildikten sonra
// açılan ilk oturumda ya da kayıt bittikten UYANMA_ORNEK_TUT_MS sonra bırakılır.

static void hookIdleAudio(const int16_t *pcm, size_t n, bool heard) {
  if (ornek.durum != uyornek::KAYIT) return;
  if (heard) {
    int32_t ms = ornek.duyuldu(MIC_RATE);
    if (ms >= 0)
      Log.printf("[uyan] örnek kaydında %.1f. sn: %s \"Hey Nova\" duydu (%u. kez; kayıt sürdüğü için oturum açılmadı)\n",
                 ms / 1000.0f, wakeEngineName(wakeEngine()), (unsigned)ornek.duyulan);
  }
  if (ornek.yaz(pcm, n)) ornekBitti = true;
}
static bool hookWakeCountOnly() { return ornek.durum == uyornek::KAYIT; }

static void ornekAdi(char *ad, size_t cap) {
  int64_t t = simdiEpoch();
  const char *tur = ornek.sozlu ? "heynova" : "sozsuz";
  if (t) {
    int y, a, g, sa, dk, hg;
    hafiza::yerelTakvim(t, &y, &a, &g, &sa, &dk, &hg);
    snprintf(ad, cap, "nova_%s_%04d%02d%02d_%02d%02d.wav", tur, y, a, g, sa, dk);
  } else {
    snprintf(ad, cap, "nova_%s_%u.wav", tur, (unsigned)ornekNo);
  }
}

static void ornekOzet(const char *nasil) {
  char ad[64];
  ornekAdi(ad, sizeof(ad));
  float sn = ornek.n / (float)MIC_RATE;
  if (ornek.sozlu)
    Log.printf("[uyan] örnek kaydı %s (\"Hey Nova\", %.1f sn): %s %u kez duydu | seviye %.0f dBFS, tepe %%%d, "
               "kırpılan %u örnek | panelde \"İndir\": %s\n", nasil, sn, wakeEngineName(wakeEngine()), (unsigned)ornek.duyulan, ornek.seviyeDb(),
               (int)(ornek.tepe * 100L / 32767), (unsigned)ornek.kirpik, ad);
  else
    Log.printf("[uyan] örnek kaydı %s (sözsüz, %.1f sn): %s %u kez yanlış uyandı | seviye %.0f dBFS, tepe %%%d, "
               "kırpılan %u örnek | panelde \"İndir\": %s\n", nasil, sn, wakeEngineName(wakeEngine()), (unsigned)ornek.duyulan, ornek.seviyeDb(),
               (int)(ornek.tepe * 100L / 32767), (unsigned)ornek.kirpik, ad);
}

static void ornekKomut(bool sozlu) {
  if (ornek.durum == uyornek::KAYIT) {
    ornek.durdur(millis());
    if (ornek.durum == uyornek::HAZIR) ornekOzet("durduruldu");
    else Log.println("[uyan] örnek kaydı durduruldu (boş)");
    return;
  }
  if (linkState() != LINK_IDLE) {
    Log.println("[uyan] örnek kaydı yalnızca uykudayken (oturum kapalıyken) yapılır");
    return;
  }
  if (!ornek.baslat(sozlu, (uint32_t)UYANMA_ORNEK_SN * MIC_RATE, hookAlloc)) {
    Log.printf("[uyan] HATA: örnek kaydı için %u KB PSRAM ayrılamadı\n", (unsigned)(UYANMA_ORNEK_SN * MIC_RATE * 2 / 1024));
    return;
  }
  ornekNo++;
  ornekBitti = false;
  if (sozlu)
    Log.printf("[uyan] örnek kaydı başladı (\"Hey Nova\", %d sn): sözü her 2-3 sn'de bir, normal sesinle söyle\n", UYANMA_ORNEK_SN);
  else
    Log.printf("[uyan] örnek kaydı başladı (sözsüz, %d sn): \"Hey Nova\" deme; konuş, televizyon ya da müzik açık olabilir\n",
               UYANMA_ORNEK_SN);
}

static uint32_t panelOrnekAl(const int16_t **veri, char *ad, size_t cap) {
  if (ornek.durum != uyornek::HAZIR || !ornek.buf) return 0;
  *veri = ornek.buf;
  ornekAdi(ad, cap);
  return ornek.n;
}
static void panelOrnekIndi() { ornek.indirildi = true; }

// 2.9.32: özel uyandırma modelinin işlemci süresi ve gördüğü en yüksek olasılık; uykudayken ilk 2 dk'da bir, sonra 10 dk'da bir
static void pumpUyanOlcum() {
  static uint32_t son = 0, sayi = 0;
  uint32_t now = millis();
  if (linkState() != LINK_IDLE) { son = now; return; }
  if (now - son < (sayi < 1 ? 120000UL : 600000UL)) return;
  son = now;
  char b[200];
  if (wakeOlcum(b, sizeof(b))) { sayi++; Log.printf("[uyan] %s\n", b); }
}

static void pumpOrnek() {
  if (ornekBitti) {
    ornekBitti = false;
    ornek.bittiMs = millis();
    ornekOzet("bitti");
  }
  if (ornek.durum == uyornek::KAYIT && linkState() != LINK_IDLE) {    // BOOT, alarm, bildirim: oturum açıldı
    ornek.durdur(millis());
    if (ornek.durum == uyornek::HAZIR) ornekOzet("oturum açıldığı için durdu");
  }
  if (ornek.durum == uyornek::HAZIR && ornek.buf &&
      ((ornek.indirildi && linkState() != LINK_IDLE) || millis() - ornek.bittiMs > (uint32_t)UYANMA_ORNEK_TUT_MS)) {
    bool indi = ornek.indirildi;
    ornek.birak(free);
    Log.printf("[uyan] örnek kaydının tamponu bırakıldı (%s)\n", indi ? "indirilmişti" : "indirilmeden süresi doldu");
  }
  if (ornek.durum == uyornek::BOS && ornek.buf && linkState() != LINK_IDLE) ornek.birak(free);
}

// 2.9.11: teşhis kaydı açıkken Nova'nın sözü kesilince ya da kendi sesi yazıya dökülünce kayıt KAYIT_OLAY_MS sonra
// dondurulur: WAV o anı içerir (23 Kasım 18:59: kayıt oturum sessizlikle kapandıktan sonra indirildi; 15 sn'nin
// 13'ü sessizlikti). Panelden indirilince kayıt kaldığı yerden sürer; indirilene kadar yeni olay üstüne yazmaz.
static void pumpKayitOlay() {
  static uint32_t sonOlay = 0, dondurAt = 0;
  uint32_t o = linkOlaySayaci();
  if (!echoRecOn() || echoRecFrozen()) { sonOlay = o; dondurAt = 0; return; }
  if (o != sonOlay) {
    sonOlay = o;
    if (!dondurAt) dondurAt = (millis() + KAYIT_OLAY_MS) | 1;
  }
  if (dondurAt && (int32_t)(millis() - dondurAt) >= 0) {
    dondurAt = 0;
    echoRecFreeze();
    Log.println("[yankı] teşhis kaydı donduruldu (Nova'nın sözü kesildi ya da kendi sesi duyuldu): panelde \"Dört iz\"i indir; "
                "indirince kayıt sürer");
  }
}

static void pumpBostaGuc() {
  uint32_t now = millis();
  int ip = istenenParlaklik;
  if (ip >= 0) {                                // araç parlaklık istedi
    istenenParlaklik = -1;
    normalParlaklik = ip;
    prefs.putInt("bri", ip);
    kisik = false;
    uiSetBrightness(ip);
  }
  bool bos = linkState() == LINK_IDLE && !otaActive && wifiUp && !notifyAt;
  if (!bos) { bostaUyan(); return; }
#if BOSTA_WIFI_UYKU
  // 2.9.9: hava/gündem/not işi WiFi'yi uyandırıyordu; ekran kısık kaldığı için yeniden tasarrufa geçilmiyor,
  // bir sonraki konuşmaya kadar WiFi tam güçte kalıyordu (inceleme B3). İş bitince geri alınır.
  if (agIsiBitti) {
    agIsiBitti = false;
    if (kisik && !wifiUyuyor) {
      WiFi.setSleep(true);
      wifiUyuyor = true;
    }
  }
#endif
  if (BOSTA_KIS_MS == 0 || kisik || now - bostaBasi < (uint32_t)BOSTA_KIS_MS) return;
  kisik = true;
  uiSetBrightness(BOSTA_PARLAKLIK);
#if BOSTA_WIFI_UYKU
  WiFi.setSleep(true);
  wifiUyuyor = true;
#endif
}

// ---------------------------------------------------------------- kalıcı kayıt (ana döngüde)
static void pumpKayit() {
  if (kaydetSes) { kaydetSes = false; prefs.putInt("vol", spkGetVolume()); }
  if (kaydetRenk) {
    kaydetRenk = false;
    uint32_t rs, rn;
    uiRenk(&rs, &rn);
    prefs.putUInt("renkSen", rs);
    prefs.putUInt("renkNova", rn);
  }
  if (anahtarYeniden && millis() - anahtarYeniden > 1500) handleCommand('R');   // sayfanın cevabı gitsin; önce hafıza yazılır, oturum kapanır
  int v;
  if ((v = kaydetKesme) >= 0) { kaydetKesme = -1; prefs.putBool("kesmeMdl", v == 1); }
  if ((v = kaydetAyrinti) >= 0) { kaydetAyrinti = -1; prefs.putBool("ayrinti", v == 1); }
  if ((v = kaydetAraya) >= 0) { kaydetAraya = -1; prefs.putBool("barge", v == 1); }
  if ((v = kaydetUyandirma) >= 0) { kaydetUyandirma = -1; prefs.putInt("wake", v); }
  if ((v = kaydetSesTonu) >= 0) { kaydetSesTonu = -1; prefs.putInt("vglive", v); }
  if ((v = kaydetHiz) >= 0) { kaydetHiz = -1; prefs.putInt("spHiz", v); }
  if ((v = kaydetEnerji) >= 0) { kaydetEnerji = -1; prefs.putInt("spEnerji", v); }
  if ((v = kaydetAtilgan) >= 0) { kaydetAtilgan = -1; prefs.putInt("gpAtilgan", v); }
  if (kaydetGundem) {                            // son gündem: yeniden başlayınca boşuna yeniden çekilmesin
    kaydetGundem = false;
    prefs.putString("gundem", gundemMetni());
    prefs.putLong64("gundemT", gundemVakti());
  }
  // Hafıza flaşa yalnızca boştayken yazılır (yazarken önbellek kapanır; oturumda ses takılmasın)
  static uint32_t bosSince = 0, sonHata = 0;
  uint32_t now = millis();
  if (linkState() != LINK_IDLE || notifyAt) { bosSince = now; return; }
  if (!hafiza::degisti() || now - bosSince < 3000 || (sonHata && now - sonHata < 60000)) return;
  if (hafiza::kaydet()) {
    sonHata = 0;
    Log.printf("[hafıza] flaşa yazıldı (%d not, %d zamanlayıcı)\n", hafiza::notSayisi(), hafiza::zamanlayiciSayisi());
  } else {
    sonHata = now;
    Log.println("[hafıza] HATA: flaşa yazılamadı, bir dakika sonra yeniden denenecek");
  }
}

static char *yaziTamponu() {                    // listeler için 6 KB, PSRAM'de
  static char *b = nullptr;
  return psLazy(b, 6144);
}
static void printMemory() {
  char *b = yaziTamponu();
  if (!b) return;
  if (hafiza::listele(b, 6144)) Log.print(b);
  char z[700];
  int64_t t = simdiEpoch();
  if (t && hafiza::zamanlayicilar(z, sizeof(z), t)) Log.printf("[hafıza] zamanlayıcılar: %s (iptal: /iptal 2 ya da /iptal hepsi)\n", z);
  else Log.println("[hafıza] kurulu zamanlayıcı yok");
}

// Sayfadaki yazı kutusundan "/" ile başlayan yerel komutlar
static bool slashCommand(const char *q) {
  if (q[0] != '/') return false;
  char *msg = yaziTamponu();
  if (!msg) return true;
  if (!strncmp(q, "/unut ", 6)) {
    hafiza::unut(q + 6, msg, 6144);
    Log.printf("[hafıza] %s\n", msg);
  } else if (!strncmp(q, "/iptal ", 7)) {
    hafiza::iptal(q + 7, msg, 6144);
    Log.printf("[hafıza] %s\n", msg);
  } else if (!strncmp(q, "/ees", 4) && (q[4] == 0 || q[4] == ' ')) {
    eesKomut(q + 4);
  } else if (!strncmp(q, "/model", 6) && (q[6] == 0 || q[6] == ' ' || q[6] == '\n' || q[6] == '\r')) {
    modelKomut(q + 6);
  } else if (!strncmp(q, "/kesme", 6) && (q[6] == 0 || q[6] == ' ' || q[6] == '\n' || q[6] == '\r')) {
    kesmeKomut(q + 6);
  } else if (!strncmp(q, "/atilganlik", 11) && (q[11] == 0 || q[11] == ' ' || q[11] == '\n' || q[11] == '\r')) {
    atilganKomut(q + 11);
  } else if (!strncmp(q, "/oda", 4) && (q[4] == 0 || q[4] == ' ' || q[4] == '\n' || q[4] == '\r')) {
#if ISIOLCER_ACIK
    odaIstek = true;
    Log.println("[oda] ısı ölçer taranacak (Nova boştayken, birkaç saniye)");
#else
    Log.println("[oda] ısı ölçer kapalı (config.h: ISIOLCER_ACIK 0)");
#endif
  } else {
    printMemory();
  }
  return true;
}

static void printHelp() {
  Log.println("[komut] w = uyandır, x = oturumu kapat, b = BOOT butonu gibi (uyandır / sözünü kes / kapat)");
  Log.println("[komut] s = yazılı deneme sorusu gönder (mikrofonsuz), v = ayrıntılı kayıt aç/kapa");
  Log.println("[komut] n = \"Hey Nova\" uyandırma sözü: kapalı / normal / hassas / çok hassas (sırayla)");
  Log.println("[komut] o / O = sonraki / önceki konuşma sesi (bir sonraki konuşmada geçerli); sesle de değişir: \"sesini cedar yap\"");
  Log.println("[komut] sesle kapatma: \"görüşürüz\", \"hoşça kal\", \"oturumu bitir\" gibi bir söz; Nova cevabını bitirince oturum kapanır");
  Log.println("[komut] u = GPT-Live ücret sayacı (bugün ve sayaç başından beri; kartın hafızasında tutulur)");
  Log.println("[komut] a = yankı ölçümü (buluta bağlanmaz, 3 sn hışırtı çalar), e = araya girme aç/kapa");
  Log.println("[komut] E = yankı silme NLP (normal / güçlü / kapalı), T = WebRTC / WebSocket seç (uykudayken)");
  Log.println("[komut] K = teşhis kaydı aç/kapa (panelden WAV olarak indirilir)");
  Log.println("[komut] U = \"Hey Nova\" örnek kaydı, Y = sözsüz örnek kaydı (uykudayken, UYANMA_ORNEK_SN sn; tekrar basınca durur)");
  Log.println("[komut] n = uyandırma hassasiyeti, N = uyandırma motoru (özel model / Espressif modeli)");
  Log.println("[komut] D = ekran DMA aç/kapa (deneme; yeniden başlatınca geçerli)");
  Log.println("[komut] H = hafıza ve zamanlayıcılar; sayfada yazıyla: /unut 3, /unut hepsi, /iptal 2");
  Log.println("[komut] sayfada yazıyla: /oda = oda ısı ölçerini şimdi tara");
  Log.println("[komut] sayfada yazıyla: /model 1.1|1.2|varsayilan (ses modeli), /atilganlik low|medium|high|varsayilan, /kesme model|cihaz");
  Log.println("[komut] EES475 test kipi (sayfada ya da Serial'de satır olarak): /ees (durum), /ees bicim pcm24|pcm16|g711,");
  Log.println("[komut]   /ees yol ws_pcm_24k|ws_pcm_16k|ws_g711_8k|webrtc_opus_16k|hepsi, /ees opus <kb/sn> <karmaşıklık>,");
  Log.println("[komut]   /ees kosul <etiket>, /ees cumle <sayı> [ilk], /ees baslat, /ees durdur, /ees kayit sil, /ees ag ev|novatest");
  Log.println("[komut] + / - = ses, t = iki amfi, l = sol, r = sağ, m = mikrofon testi, ? = bu liste");
  Log.println("[komut] g = gürlük testi: en yüksek temiz seviyede kısa melodi (uzaktan dinlemek için)");
  Log.println("[komut] c = mikrofonları canlı izle (arıza bulma: LED yeşil = var, kırmızı = yok)");
  Log.println("[komut] R = yeniden başlat (büyük R)");
}

static void handleCommand(char c) {
  if (otaActive) return;                         // yükleme sürüyor
  switch (c) {
    case 'R':
      Log.println("[komut] yeniden başlatılıyor");
      hafiza::kaydet();
      linkSleep();
      for (int i = 0; i < 200 && linkState() != LINK_IDLE; i++) delay(10);
      delay(300);
      ESP.restart();
      break;
    case 'w': linkWake(); break;
    case 'x': linkSleep(); break;
    case 'b': linkButton(); break;
    case 's': linkSay("Merhaba Nova, kendini bir cümleyle tanıt."); break;
    case 'n': wakeModeCommand(); break;
    case 'N': wakeEngineCommand(); break;
    case 'D': {                                  // 2.9.32: ekran DMA (deneme), yeniden başlayınca geçerli
      bool on = !prefs.getBool("ekrDma", false);
      prefs.putBool("ekrDma", on);
      Log.printf("[komut] ekran DMA: %s (yeniden başlatınca geçerli; şu an %s)\n", on ? "açık" : "kapalı", uiDma() ? "açık" : "kapalı");
      break;
    }
    case 'a': echoMeasureCommand(true); break;
    case 'e': bargeInCommand(); break;
    case 'E': echoNlpCommand(); break;
    case 'T': transportToggleCommand(); break;
    case 'K': echoRecSet(!echoRecOn()); break;
    case 'U': ornekKomut(true); break;
    case 'Y': ornekKomut(false); break;
    case 'H': printMemory(); break;
    case 'u': {
      UsageTally u = usageLoad();
      int32_t today = todayYmd();
      if (today && today != u.day) { u.day = today; u.daySec = 0; }     // bugün henüz oturum yok
      usagePrint(u, "bugün");
      break;
    }
    case 'o': voiceCommand(+1); break;
    case 'O': voiceCommand(-1); break;
    case 'v':
      ayrintiliKayit(!linkVerbose());
      break;
    case 't': testTone(true, true); break;
    case 'g': loudnessTest(); break;
    case 'l': testTone(true, false); break;
    case 'r': testTone(false, true); break;
    case 'm': micRetest(); break;
    case 'c': micWatchToggle(); break;
    case '+':
    case '-': {
      int v = constrain(spkGetVolume() + (c == '+' ? 10 : -10), 0, 100);
      spkSetVolume(v);
      prefs.putInt("vol", v);
      Log.printf("[komut] ses seviyesi %%%d\n", v);
      break;
    }
    case '?': printHelp(); break;
    default: break;
  }
}

static void serialCommands() {
  // 2.9.34: '/' ile başlayan satır Serial'den de yazılı komut (ör. "/ees yol g711"); satır sonuna kadar toplanır
  static char satir[120];
  static int satirN = -1;
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (satirN < 0 && c == '/') satirN = 0;
    if (satirN >= 0) {
      if (c == '\n' || c == '\r') {
        satir[satirN] = 0;
        if (satirN > 1 && !otaActive) slashCommand(satir);
        satirN = -1;
      } else if (satirN + 1 < (int)sizeof(satir)) {
        satir[satirN++] = c;
      }
      continue;
    }
    handleCommand(c);
  }
  for (int c; (c = netReadCommand()) >= 0;) handleCommand((char)c);
  static char q[200];
  if (netReadQuestion(q, sizeof(q)) && !otaActive && !slashCommand(q)) {
    Log.printf("[komut] yazılı soru: %s\n", q);
    linkSay(q);
  }
  if (routeRestoreAt && millis() > routeRestoreAt) {
    routeRestoreAt = 0;
    audioRoute(true, true);
  }
}

// ---------------------------------------------------------------- kablosuz yükleme
// Yükleme loop görevinde, bitene kadar (yarım dakika kadar) sürer. Bu sırada oturum kapalı,
// uyandırma ve bağlanma durur, ekranda ilerleme çubuğu görünür. Başarılıysa kart kendiliğinden yeniden başlar.
static void otaStarting() {
  otaActive = true;
  hafiza::kaydet();
  linkSetHold(true);
  spkFlush();
  uiSetOta(0);
  uiSetState(UI_OTA);
}

static void otaProgress(int pct) { uiSetOta(pct); }

static void otaFinished(bool ok) {
  if (ok) return;                                // kart yeniden başlayacak
  otaActive = false;
  linkSetHold(false);
}

// ---------------------------------------------------------------- ağ
static void netTick() {
  uint32_t now = millis();
  bool up = WiFi.status() == WL_CONNECTED;
  if (up && !wifiUp) {
    wifiUp = true;
    wifiUpAt = millis() | 1;
    Log.printf("[ağ] WiFi bağlandı: %s, %s (%d dBm)\n", WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(), WiFi.RSSI());
    modemPingBaslat();
    tcpPencereYaz();
    configTime(3 * 3600, 0, "pool.ntp.org", "time.google.com");     // Türkiye saati (UTC+3)
    NetOtaHooks oh;
    oh.start = otaStarting;
    oh.progress = otaProgress;
    oh.end = otaFinished;
    NetPanelHooks ph;
    ph.durum = panelDurum;
    ph.arac = panelArac;
    ph.hiz = panelHiz;
    ph.anahtar = panelAnahtar;
    ph.kayitDondur = echoRecFreeze;
    ph.kayitOku = echoRecRead;
    ph.kayitBirak = echoRecResume;
    ph.ornekAl = panelOrnekAl;
    ph.ornekIndi = panelOrnekIndi;
    ph.eesYukleBasla = ees475::yukleBasla;          // 2.9.34
    ph.eesYukleYaz = ees475::yukleYaz;
    ph.eesYukleBitir = ees475::yukleBitir;
    ph.eesKayitBoy = ees475::kayitBoy;
    ph.eesKayitOku = ees475::kayitOku;
    ph.eesDurum = [](char *out, size_t cap) -> size_t {
      JsonDocument d(psJsonAlloc());
      eesDurumJson(d.to<JsonObject>());
      size_t n = serializeJson(d, out, cap);
      return n < cap ? n : 0;
    };
    netSetPanel(ph);
    netStart(oh);                                // yalnızca ilk bağlantıda kurulur
    if (netEnabled()) {                          // kablo takılı değilken adresi görmek için
      char b[64];
      snprintf(b, sizeof(b), "%s.local  %s", HOSTNAME, WiFi.localIP().toString().c_str());
      uiText("nova", b, true);
    }
  }
  if (!up && wifiUp) {
    Log.println("[ağ] WiFi koptu");
    wifiUp = false;
    lastWifiKick = now;
  }
  if (!up && now - lastWifiKick > 20000) {
    lastWifiKick = now;
    WiFi.disconnect();
    wifiBaslat(true);                            // 2.9.34: kayıtlı ağ bulunamazsa sıradaki denemede NovaTest
  }
  linkSetNetUp(up);

  if (now - lastRssi > 1000) {
    lastRssi = now;
    uiSetLink(up, up ? WiFi.RSSI() : -100);
  }
}

// ---------------------------------------------------------------- döngü işleri
static void pumpButton() {
  static bool lastBtn = true;
  static uint32_t btnAt = 0;
  bool btn = digitalRead(PIN_BUTTON);
  if (btn != lastBtn && millis() - btnAt > 40) {
    btnAt = millis();
    lastBtn = btn;
    if (!btn) linkButton();
  }
}

// ---------------------------------------------------------------- modem pingi (2.9.2, teşhis)
// Oturumda ping saniyelerce uzayınca gecikme evin ağından mı (WiFi, modem) yoksa dışarıdan mı (servis
// sağlayıcı, OpenAI) diye ayırmak için modeme 2 sn'de bir ICMP ping. [durum] satırına yazılır; davranışı değiştirmez.
static esp_ping_handle_t modemPing = nullptr;
static volatile uint32_t modemRtt = 0, modemRttMax = 0, modemOk = 0, modemLost = 0;
static void modemPingOk(esp_ping_handle_t h, void *) {
  uint32_t t = 0;
  esp_ping_get_profile(h, ESP_PING_PROF_TIMEGAP, &t, sizeof(t));
  modemRtt = t;
  if (t > modemRttMax) modemRttMax = t;
  modemOk = modemOk + 1;
}
static void modemPingKayip(esp_ping_handle_t, void *) { modemLost = modemLost + 1; }
static void modemPingBaslat() {
  if (modemPing) return;
  esp_ping_config_t c = ESP_PING_DEFAULT_CONFIG();
  if (!ipaddr_aton(WiFi.gatewayIP().toString().c_str(), &c.target_addr)) return;
  c.count = ESP_PING_COUNT_INFINITE;
  c.interval_ms = 2000;
  c.timeout_ms = 1500;
  esp_ping_callbacks_t cb = {};
  cb.on_ping_success = modemPingOk;
  cb.on_ping_timeout = modemPingKayip;
  if (esp_ping_new_session(&c, &cb, &modemPing) == ESP_OK) {
    esp_ping_start(modemPing);
    Log.printf("[ağ] modem pingi başladı (%s, 2 sn'de bir)\n", WiFi.gatewayIP().toString().c_str());
  } else {
    modemPing = nullptr;
  }
}

// lwIP kütüphanesinin gerçekten kullandığı TCP penceresi (2.9.3). Değer derlenmiş kütüphaneden okunur
// (başlık dosyasından değil): Arduino'nun hazır kütüphanesinde 5760/5744, yeniden derlenmişte 32768/16384.
static void tcpPencereYaz() {
  LOCK_TCPIP_CORE();
  struct tcp_pcb *p = tcp_new();
  unsigned wnd = p ? (unsigned)p->rcv_wnd : 0, snd = p ? (unsigned)p->snd_buf : 0;
  if (p) tcp_abort(p);
  UNLOCK_TCPIP_CORE();
  Log.printf("[ağ] TCP alma penceresi %u B, gönderme tamponu %u B (%s)\n", wnd, snd,
             wnd >= 16384 ? "büyütülmüş lwIP" : "Arduino'nun hazır lwIP'si: kötü ağda ses geride kalabilir");
}

static void pumpStatus() {
  uint32_t now = millis();
  bool active = linkState() != LINK_IDLE;
  uint32_t aralik = linkVerbose() ? (active ? STATUS_INTERVAL_MS : 6 * STATUS_INTERVAL_MS) : (active ? STATUS_SADE_MS : STATUS_UYKU_MS);
  static bool oncekiAktif = false;
  if (active && !oncekiAktif) lastStatus = now;  // oturumun ilk satırı bir aralık sonra: gerçek konuşmayı ölçsün
  oncekiAktif = active;
  if (now - lastStatus < aralik) return;
  lastStatus = now;
  char modem[64] = "";
  if (modemPing) {
    snprintf(modem, sizeof(modem), " | modem %u ms, en çok %u (%u cevap, %u kayıp)", (unsigned)modemRtt,
             (unsigned)modemRttMax, (unsigned)modemOk, (unsigned)modemLost);
    // 2.9.8: modeme ping (evin içi) normalde 1-15 ms. Yüzlerce ms ise gecikme evin WiFi'sinde ya da modemde
    // (kalabalık kanal, ağı dolduran başka cihaz), internette değil. Dakikada en çok bir kez yazılır.
    static uint32_t yavasYazildi = 0;
    if (active && modemRttMax >= MODEM_YAVAS_MS && (!yavasYazildi || now - yavasYazildi > 60000)) {
      yavasYazildi = now;
      Log.printf("[ağ] ev ağı yavaş: modeme ping en çok %u ms (normali 1-15 ms), WiFi %d dBm. Gecikme evin içinde "
                 "(WiFi kanalı, modem, ağı dolduran başka cihaz); Nova seni geç ve parça parça duyabilir\n",
                 (unsigned)modemRttMax, WiFi.RSSI());
    }
    modemRttMax = 0;
  }
  // 2.9.4: "iç RAM en düşük" yerine en büyük blok; en düşük değer artık aşama aşama [bellek] satırlarında
  Log.printf("[durum] pil %.2fV %%%d | wifi %d dBm%s | mik L=%u R=%u (%s) | bellek %u (en büyük blok %u), PSRAM %u\n",
                batVolts(), batPercent(), WiFi.RSSI(), modem, micLevelLeft(), micLevelRight(), micDiagText(),
                (unsigned)ESP.getFreeHeap(), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                (unsigned)ESP.getFreePsram());
  if (active) linkPrintStats();
  // 2.9.12: 280 B'ta [yankı] satırı kesiliyordu. Tampon PSRAM'de, bir kez ayrılır (yalnızca loop'tan çağrılır).
  static const size_t EB_N = 640;
  static char *eb = nullptr;
  if (!eb) eb = (char *)heap_caps_malloc(EB_N, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!eb) return;
  if (echoStatusText(eb, EB_N)) Log.printf("[yankı] %s, ses %%%d\n", eb, spkGetVolume());
  if (uiStatsText(eb, EB_N, true)) Log.printf("[ekran] %s\n", eb);
  static uint32_t lastStack = 0;
  if (!lastStack || now - lastStack >= (linkVerbose() ? 30000u : 300000u)) {
    lastStack = now;
    uint32_t playB = 0, micB = 0;
    audioStackFree(&playB, &micB);
    uint32_t netB = netH ? (uint32_t)uxTaskGetStackHighWaterMark(netH) : 0;
    uint32_t uiB = uiStackFree();
    uint32_t loopB = (uint32_t)uxTaskGetStackHighWaterMark(nullptr);
    Log.printf("[yığın] en az boş: net %u B, mik %u B, çal %u B, ekran %u B, döngü %u B\n",
               (unsigned)netB, (unsigned)micB, (unsigned)playB, (unsigned)uiB, (unsigned)loopB);
  }
  // 2.9.30: görevlerin işlemci payı; oturumda 10 sn'de bir (ekranın takılmasında çekirdeği kimin tuttuğu)
  static uint32_t lastGorev = 0;
  if (active && (!lastGorev || now - lastGorev >= 10000)) {
    gorevSatiri(!lastGorev);                     // oturumun ilk çağrısı yalnızca sayaçları alır
    lastGorev = now;
  } else if (!active) {
    lastGorev = 0;
  }
}

// Görevlerin işlemci payı (2.9.30): FreeRTOS çalışma süresi sayaçları (esp_timer, µs), bir önceki çağrıdan beri.
// İlk çağrı yalnızca sayaçları alır. Yüzde, bir çekirdeğin tamamına göre (IDLE0/IDLE1 o çekirdeğin boşu).
// ç0/ç1: görevin bağlı olduğu çekirdek; "-": bağsız (iki çekirdekte de koşabilir).
static void gorevSatiri(bool sadeceAl) {
  static const int EN = 48;
  struct Onceki { TaskHandle_t h; uint32_t t; };
  static TaskStatus_t *dizi = nullptr;
  static Onceki *onceki = nullptr;
  static int oncekiN = 0;
  static uint32_t oncekiToplam = 0;
  static char *satir = nullptr;
  if (!dizi) dizi = (TaskStatus_t *)heap_caps_malloc(sizeof(TaskStatus_t) * EN, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!onceki) onceki = (Onceki *)heap_caps_malloc(sizeof(Onceki) * EN, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!satir) satir = (char *)heap_caps_malloc(512, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!dizi || !onceki || !satir) return;
  uint32_t toplam = 0;
  UBaseType_t n = uxTaskGetSystemState(dizi, EN, &toplam);
  if (!n) return;
  uint32_t gecen = toplam - oncekiToplam;
  if (!sadeceAl && oncekiToplam && gecen >= 1000000) {
    struct Pay { int i; uint32_t d; };
    Pay pay[EN];
    int pn = 0;
    uint32_t bos0 = 0, bos1 = 0;
    for (UBaseType_t i = 0; i < n; i++) {
      uint32_t d = dizi[i].ulRunTimeCounter;
      for (int k = 0; k < oncekiN; k++)
        if (onceki[k].h == dizi[i].xHandle) { d = dizi[i].ulRunTimeCounter - onceki[k].t; break; }
      const char *ad = dizi[i].pcTaskName;
      if (!strcmp(ad, "IDLE0")) { bos0 = d; continue; }
      if (!strcmp(ad, "IDLE1")) { bos1 = d; continue; }
      pay[pn++] = {(int)i, d};
    }
    for (int a = 1; a < pn; a++) {
      Pay p = pay[a];
      int b = a - 1;
      while (b >= 0 && pay[b].d < p.d) { pay[b + 1] = pay[b]; b--; }
      pay[b + 1] = p;
    }
    int o = snprintf(satir, 512, "[görev] son %u sn işlemci: ç0 boş %%%u, ç1 boş %%%u |", (unsigned)((gecen + 500000) / 1000000),
                     (unsigned)((uint64_t)bos0 * 100 / gecen), (unsigned)((uint64_t)bos1 * 100 / gecen));
    for (int a = 0; a < pn && a < 12 && o > 0 && o < 480; a++) {
      uint32_t yuzde10 = (uint32_t)((uint64_t)pay[a].d * 1000 / gecen);
      if (yuzde10 < 5) break;                    // %0,5'in altı yazılmaz
      BaseType_t c = dizi[pay[a].i].xCoreID;
      o += snprintf(satir + o, 512 - o, " %s %u.%u%s", dizi[pay[a].i].pcTaskName, (unsigned)(yuzde10 / 10),
                    (unsigned)(yuzde10 % 10), c == 0 ? "(ç0)" : c == 1 ? "(ç1)" : "(-)");
    }
    if (o > 0) Log.printf("%s\n", satir);
  }
  oncekiN = 0;
  for (UBaseType_t i = 0; i < n && oncekiN < EN; i++) onceki[oncekiN++] = {dizi[i].xHandle, dizi[i].ulRunTimeCounter};
  oncekiToplam = toplam;
}


static void resolveUi() {
  UiState s;
  if (otaActive) {
    s = UI_OTA;
  } else if (!wifiUp) {
    s = UI_WIFI;
  } else {
    switch (linkState()) {
      case LINK_CONNECTING: s = UI_SERVER; break;
      case LINK_LISTEN:     s = linkBackendSince() ? UI_THINK : UI_LISTEN; break;   // arka model çalışırken
      case LINK_THINK:      s = UI_THINK; break;
      case LINK_SPEAK:      s = UI_SPEAK; break;
      default:              s = UI_IDLE; break;
    }
  }
  uiSetArkaModel(linkBackendSince());
  if (s != uiGetState()) uiSetState(s);
}

static void lowBatteryShutdown() {
  Log.println("[pil] kritik seviye, uykuya geçiliyor");
  linkSleep();
  hafiza::kaydet();
  uiSetState(UI_LOWBAT);
  delay(3000);
  audioStop();
  uiScreenOff();
  WiFi.disconnect(true);
  esp_deep_sleep_start();     // şalterden kapatıp açınca uyanır
}

// ---------------------------------------------------------------- bakım döngüsü
// Yalnızca WiFi + kayıt sayfası + kablosuz yükleme çalışır: kart bir sebeple normal açılamıyorsa
// kablo takmadan düzeltilmiş yazılım yüklenebilsin. Çıkış: yeni yazılım ya da 'R' (yeniden başlat).
static void maintenanceLoop(const char *screen, const char *const *lines, int nLines) {
  uiText("nova", screen, true);
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(HOSTNAME);
  agKip = prefs.getInt("agKip", 0) == 1 ? 1 : 0;   // 2.9.34: NovaTest seçiliyse güvenli kipte de oraya
  wifiBaslat(false);
  uint32_t lastMsg = 0;
  bool up = false;
  for (;;) {
    if (!up && WiFi.status() == WL_CONNECTED) {
      up = true;
      Log.printf("[ağ] WiFi bağlandı: %s\n", WiFi.localIP().toString().c_str());
      netStart(NetOtaHooks());
      char b[160];
      snprintf(b, sizeof(b), "%s  %s.local  %s", screen, HOSTNAME, WiFi.localIP().toString().c_str());
      uiText("nova", b, true);
    }
    netLoop();
    int c = Serial.available() ? Serial.read() : netReadCommand();
    if (c == 'R') {
      Log.println("[komut] yeniden başlatılıyor");
      delay(300);
      ESP.restart();
    }
    if (millis() - lastMsg > 15000) {
      lastMsg = millis();
      for (int i = 0; i < nLines; i++) Log.println(lines[i]);
    }
    delay(5);
  }
}

// WiFi güç tasarrufundan çıkarken erişim noktasının biriktirdiği paketler bir anda gelir ve sürücü iç RAM'den
// tampon alır; 2.6.0'da ilk şifreli bağlantı bu sırada iki kez "bellek ayrılamadı" ile düştü. Kısa bir bekleme.
static void wifiUyandir() {
#if BOSTA_WIFI_UYKU
  WiFi.setSleep(false);
  if (wifiUyuyor) {
    wifiUyuyor = false;
    delay(80);                                   // 2.9.37: 400 -> 80 (her uyanma bunu bekliyordu); bir işaret (beacon) arası yeter
  }
#endif
}

static void logMemBeforeConnect() {
  wifiUyandir();                                // ağ görevinde, bağlanmadan hemen önce
  tlsYedekBirak();
  // 2.9.9: yoklama ölçülen aşamanın dışında (inceleme A3); 3 x 17 KB'lık deneme ayırması oturumun en düşüğünü
  // bozuyordu. TLS PSRAM'deyse iç RAM bloğu sayılmaz, PSRAM'in en büyük bloğu yazılır.
  if (tlsPsramda()) {
    Log.printf("[bellek] bağlanmadan önce iç RAM: boş %u KB, en büyük blok %u KB | PSRAM en büyük blok %u KB (TLS orada)\n",
               (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
               (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024),
               (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM) / 1024));
  } else {
    // TLS iki ayrı ~16,7 KB'lık blok ister; 17 KB'lık kaç blok ayrılabildiği de yazılır (2'den azsa bağlanamaz)
    Log.printf("[bellek] bağlanmadan önce iç RAM: boş %u KB, en büyük blok %u KB, 17 KB'lık blok %d\n",
               (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
               (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024), tlsBlokSay());
  }
  if (ramAsama != RAM_OTURUM) ramAsamaBasla(RAM_OTURUM);   // bağlantı yenilemede ölçüm sürer
}

// ---------------------------------------------------------------- setup / loop
void setup() {
  Serial.setTxBufferSize(2048);                  // kayıt satırı 115200 baud'da ağ görevini bekletmesin (2.9.39)
  Serial.begin(115200);
  httpsBekleme = linkBostaDinle;
  // ESP-IDF'in kendi uyarıları (printf, UART0) konsol kilidini ilk yazışta kurar ve bunun için iç RAM
  // ister. 2.3.1'deki "tiT" çökmesi: iç RAM tükenmişken ağ görevi bir uyarı yazmak istedi, kilit
  // kurulamadı, abort. Kilit burada, bellek bolken kurulur.
  fputs("\n", stdout);
  fflush(stdout);
  netBegin();                        // Log'un kopyası (kayıt sayfası için) ve önceki çalışmadan kalanlar
  delay(200);
  Log.printf("\n=== Nova V2 firmware %s (nova_live: modele doğrudan) ===\n", FW_VERSION);
  Log.printf("PSRAM: %s | çekirdek %s\n", psramFound() ? "var" : "YOK (Tools > PSRAM > OPI PSRAM seç)", ESP_ARDUINO_VERSION_STR);
  netBootReport();
#ifdef NOVA_KIMLIK_NVS
  kimlikYukle();
  Log.printf("[kimlik] ESP-IDF derlemesi: kimlik NVS'ten okundu: WiFi \"%s\", anahtar %u karakter, panel şifresi %s, "
             "kişisel profil %u B\n", kimlikSsid(), (unsigned)strlen(kimlikKey()), kimlikPanel()[0] ? "var" : "YOK",
             (unsigned)strlen(kimlikKisisel()));
#endif
  heap_caps_register_failed_alloc_callback(ayirmaHatasi);
  Log.printf("[bellek] setup başında iç RAM: boş %u KB, şimdiye dek en düşük %u B\n",
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
             (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
  ramAsamaBasla(RAM_ACILIS);
#if TLS_PSRAM
  if (tlsPsramKur()) Log.println("[bellek] TLS belleği PSRAM'de (2.9.9); TLS yedeği tutulmuyor");
  else
#endif
  // Şifreli bağlantı için iç RAM'de iki blok, bellek henüz dağılmamışken (2.9.1)
  Log.printf("[bellek] TLS yedeği: %s\n", tlsYedekAl() ? "2 x 17 KB ayrıldı" : "AYRILAMADI");

  prefs.begin("nova", false);
  uiSetRenk(prefs.getUInt("renkSen", ekran::RENK_SEN), prefs.getUInt("renkNova", ekran::RENK_NOVA));
  deneyeAktar();
  int vol = prefs.getInt("vol", DEFAULT_VOLUME);
  int bri = prefs.getInt("bri", DEFAULT_BRIGHTNESS);

  pinMode(PIN_BUTTON, INPUT_PULLUP);
  normalParlaklik = bri;

  // 2.9.32: ekran DMA (deneme) panelden açılır; açıkken önceki çalışma çöktüyse kapatılır (2.9.30-31'deki çökme gibi)
  bool ekrDma = prefs.getBool("ekrDma", false);
  if (ekrDma && netCrashStreak() > 0) {
    ekrDma = false;
    prefs.putBool("ekrDma", false);
    Log.println("[ekran] önceki çalışma beklenmedik şekilde bitti: ekran DMA'sı kapatıldı (panelde yeniden açılabilir)");
  }
  uiSetDma(ekrDma);
  uiBegin();
  uiSetBrightness(bri);
  uiSetState(UI_BOOT);

  // PSRAM yoksa bellek yetmez: WiFi ve ses tamponları kurulamaz, kayıt anlamsız hatalarla dolar.
  // Çalışmaya çalışma, sebebi söyle; kablosuz yükleme yine açık.
  if (!psramFound()) {
    static const char *const L[] = {
      "[HATA] PSRAM bulunamadı: firmware yanlış kart ayarıyla yüklenmiş. Arduino IDE > Tools:",
      "[HATA]   PSRAM: OPI PSRAM | Flash Size: 16MB (128Mb) | Partition Scheme: Custom | Flash Mode: QIO 80MHz",
      "[HATA]   Ayarları düzeltip yeniden Upload'a bas (kablosuz yükleme bu durumda da çalışır)."};
    maintenanceLoop("PSRAM kapalı: Tools > PSRAM > OPI PSRAM seçip yeniden yükle.", L, 3);
  }
  // Art arda çöküyorsa güvenli kip: yalnızca WiFi + sayfa + kablosuz yükleme (ses, uyandırma, model yok).
  if (netCrashStreak() >= SAFE_MODE_CRASHES) {
    static const char *const L[] = {
      "[güvenli kip] kart art arda çöktüğü için yalnızca WiFi, kayıt sayfası ve kablosuz yükleme açık.",
      "[güvenli kip] Çökmenin sebebi yukarıdaki [önceki] / [çökme] satırlarında. Düzeltilmiş yazılımı yükle",
      "[güvenli kip] ya da 'R' ile yeniden başlat (normal açılmayı bir kez daha dener)."};
    maintenanceLoop("Güvenli kip: art arda çöktü. Yeni yazılım yükle ya da R.", L, 3);
  }

  // Uzun ömürlü büyük tamponlar PSRAM'de: iç RAM şifreli bağlantıya ve WiFi'ye kalsın
  toneBuf = (int16_t *)hookAlloc(TONE_BYTES);
  spkSetVolume(vol);
  audioOk = audioBegin();
  if (!audioOk) Log.println("[ses] I2S başlatılamadı!");

  LinkHooks hooks;
  hooks.nowMs = hookNow;
  hooks.rnd = hookRnd;
  hooks.idle = hookIdle;
  hooks.systemText = buildSystemText;
  hooks.bigAlloc = hookAlloc;
  hooks.wakeChime = wakeChime;
  hooks.readyChime = readyChime;
  hooks.beforeConnect = logMemBeforeConnect;
  hooks.idleAudio = hookIdleAudio;
  hooks.wakeCountOnly = hookWakeCountOnly;
  hooks.usage = hookUsage;
  hooks.echoCancel = micSetEchoCancel;
  hooks.echoActive = micEchoActive;
  // Aşama 5: cihaz araçları, hafıza, zamanlayıcılar
  hooks.toolsJson = ARAC_TANIMLARI;
  hooks.tool = hookTool;
  hooks.heard = hookHeard;
  hooks.line = hookLine;
  hooks.backendText = buildBackendText;
  eesKur();                                      // 2.9.34: EES475 test kipi (depo, ayarlar, koşucu)
  hooks.testKipi = eesAktif;
  hooks.testSes = [](int16_t *f, size_t n, bool b) { return ees475::kosucu.ses(f, n, b); };
  hooks.testOlay = [](int o, uint32_t d, const char *y) { ees475::kosucu.olay(o, d, y); };
  hooks.usNow = []() -> uint64_t { return (uint64_t)esp_timer_get_time(); };
  {
    AracOrtam o;
    o.ses = aracSes;
    o.sesAyarla = aracSesAyarla;
    o.parlaklik = aracParlaklik;
    o.parlaklikAyarla = aracParlaklikAyarla;
    o.ayar = aracAyar;
    o.durum = aracDurum;
    o.simdi = simdiEpoch;
    o.ms = aracMs;
    aracBegin(o);
    if (hafiza::begin(hafiza::flasDepo(), YEREL_SAAT_FARKI))
      Log.printf("[hafıza] %d not, %d zamanlayıcı/alarm\n", hafiza::notSayisi(), hafiza::zamanlayiciSayisi());
    else
      Log.println("[hafıza] HATA: bellek ayrılamadı; hafıza ve zamanlayıcılar çalışmayacak");
    // 2.7.0: bölüm tablosu (partitions.csv). Tablo yalnızca USB yüklemesiyle değişir.
    const esp_partition_t *uyg = esp_ota_get_running_partition();
    char dd[96];
    hafiza::flasDurum(dd, sizeof dd);
    Log.printf("[depo] yazılım bölümü %u KB, %s\n", uyg ? (unsigned)(uyg->size / 1024) : 0u, dd);
    if (uyg && uyg->size < 6u * 1024u * 1024u)
      Log.println("[depo] eski bölüm tablosu (3 MB): yeni tabloya geçmek için bir kez USB ile yükle, Partition Scheme: Custom");
    if (prefs.isKey("gundem")) {                 // son gündem özeti (saatine göre yeniden çekilip çekilmeyeceği belirlenir)
      String g = prefs.getString("gundem", "");
      if (g.length()) gundemSakla(g.c_str(), prefs.getLong64("gundemT", 0));
    }
  }
  {
    UsageTally u = usageLoad();
    if (u.sessions) usagePrint(u, "son kayıtlı gün");
  }
  wakeSetMode(prefs.getInt("wake", WAKE_DEFAULT_MODE));
  wakeSetEngine(prefs.getInt("wakeEng", WAKE_ENG_OZEL));
  if (wakeBegin()) {
    hooks.wakeArm = wakeArm;
    hooks.wakeFeed = wakeFeed;
    linkSetWakeEnabled(wakeMode() != WAKE_OFF);
    uiSetBootHint(wakeMode() == WAKE_OFF);
    Log.printf("[uyan] \"Hey Nova\": %s, %s\n", wakeModeName(wakeMode()), wakeEngineName(wakeEngine()));
  }
  if (!linkBegin(&transport, hooks)) Log.println("[bağ] bellek ayrılamadı!");
#ifdef NOVA_RTC
  // WebRTC derlemesi (Aşama 4, 2.9.20; Aşama 6/7, 2.9.26): panelden ya da 'T' ile WebRTC <-> WebSocket seçilebilir.
  {
    wsTasima = linkTasimaKullan(&rtcTasima);
    rtcHazir = rtcTasima.basla(wsTasima);
    rtcSecili = prefs.getBool("rtc", true);
    if (!rtcHazir || !rtcSecili) linkTasimaKullan(wsTasima);
    Log.printf("[bağ] etkin taşıma: %s%s\n", linkTasimaAdi(), rtcHazir ? " (panelden ya da 'T' ile değişir)" : "");
  }
#endif
  applyStoredVoice();
  applyStoredLive();                        // 2.9.35
  {
    int h = prefs.getInt("spHiz", sestarzi::NORMAL), e = prefs.getInt("spEnerji", sestarzi::NORMAL);
    sesHiz = sestarzi::gecerli(h) ? h : sestarzi::NORMAL;
    sesEnerji = sestarzi::gecerli(e) ? e : sestarzi::NORMAL;
  }
  Log.printf("[bağ] model: %s %s, ses %s, konuşma hızı %s, enerji %s\n", linkProviderName(), linkModelName(),
             linkVoiceName(), sestarzi::hizAdi(sesHiz), sestarzi::enerjiAdi(sesEnerji));
  // Yankı ölçümü ve araya girme (Aşama 3)
  temizSes = prefs.getInt("temizSes", 0);
  int echoD = prefs.getInt("echoD", -1);
  if (echoD >= 0) {
    float resid[4];
    if (prefs.getBytesLength("echoRs") == sizeof(resid)) prefs.getBytes("echoRs", resid, sizeof(resid));
    else for (int i = 0; i < 4; i++) resid[i] = prefs.getFloat("echoR", -20.0f);    // 2.4.0-2.4.1 kaydı: tek değer
    // 2.4.3 öncesi ölçüm kısılmamış girişle yapılmıştı: artık/referans oranı aynı pay kadar aşağı kayar
    if (prefs.getInt("echoV", 1) < 2) for (int i = 0; i < 4; i++) resid[i] -= ECHO_IN_HEADROOM_DB;
    echoSetCalibration(echoD, resid);
  }
  echoSetNlp(ECHO_NLP_DEFAULT);                 // 2.6.1: ayar kaldırıldı, hep normal (eski kayıt okunmaz)
  linkSetBargeIn(prefs.getBool("barge", ECHO_DEFAULT_ON != 0));
  if (echoD < 0) Log.println("[yankı] yankı ölçümü henüz yapılmadı (panelde \"Yankı ölç\")");
  // Ayarların tek satırlık özeti (hepsi kartta saklanır; sayfadan ya da sesle değişir)
  Log.printf("[ayarlar] uyandırma: %s | araya girme: %s | ses: %%%d | parlaklık: %%%d | konuşma sesi: %s\n",
             wakeModeName(wakeMode()), linkBargeIn() ? "açık" : "kapalı", spkGetVolume(), normalParlaklik, linkVoiceName());
  warnIfKeyMissing();
  xTaskCreatePinnedToCore(netTask, "nova_net", 16384, nullptr, 4, &netH, 0);

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);               // ses için düşük gecikme
  WiFi.setHostname(HOSTNAME);
  WiFi.setAutoReconnect(true);
  wifiBaslat(false);
  lastWifiKick = millis();
}

void loop() {
  static bool fine = false, confirmed = false;
  ayirmaHatasiYaz();
  if (!fine && millis() > 60000) { fine = true; netStartedFine(); }                    // çökme sayacı sıfırlanır
  if (!confirmed && wifiUp && millis() > 20000) { confirmed = true; netConfirmFirmware(); }
  netLoop();
  serialCommands();
  netTick();
  pumpButton();
  pumpBootChime();
  pumpMicHealth();
  pumpMicWatch();
  pumpZamanlayici();
  pumpBostaGuc();
  pumpKayitOlay();
  pumpOrnek();
  pumpUyanOlcum();
  pumpKayit();
  pumpStatus();
  resolveUi();
  if (batIsLow()) lowBatteryShutdown();
  delay(2);
}
