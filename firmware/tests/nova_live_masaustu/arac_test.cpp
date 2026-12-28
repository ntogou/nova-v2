// Masaüstü testi: hafıza (notlar, zamanlayıcılar, kayıt), cihaz araçları ve sesle ses komutu.
#include "hafiza.h"
#include "araclar.h"
#include "hava.h"
#include "notcikar.h"
const char *notBekleyenMetin();
#include "gundem.h"
#include "agistek.h"
#include "isiolcer.h"
#include "sestarzi.h"
#include "kisilik.h"
#include "sozkesme.h"
#include "utf8kopya.h"
#include "config.h"
#include "src/ArduinoJson-v7.4.2.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("  !! BASARISIZ (%s:%d): ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static std::string depoIcerik;
static int yazmalar = 0;
static bool depoOku(char *buf, size_t cap, size_t *len) {
  if (depoIcerik.empty() || depoIcerik.size() > cap) return false;
  memcpy(buf, depoIcerik.data(), depoIcerik.size());
  *len = depoIcerik.size();
  return true;
}
static bool depoYaz(const char *buf, size_t len) { depoIcerik.assign(buf, len); yazmalar++; return true; }

// Sahte cihaz
static int ses = 80, parlak = 80;
static int64_t simdiE = 0;
static uint32_t msNow = 100000;
static std::string sonAyar;
static int fSes() { return ses; }
static void fSesAyarla(int v) { ses = v; }
static int fParlak() { return parlak; }
static void fParlakAyarla(int v) { parlak = v; }
static bool fAyar(const char *ad, const char *d, char *msg, size_t cap) {
  sonAyar = std::string(ad) + "=" + d;
  snprintf(msg, cap, "ayar %s = %s", ad, d);
  return true;
}
static void fDurum(char *o, size_t c) { snprintf(o, c, "pil %%62"); }
static int64_t fSimdi() { return simdiE; }
static uint32_t fMs() { return msNow; }

static std::string arac(const char *ad, const char *args) {
  static char out[1024];
  out[0] = 0;
  aracCalistir(ad, args, out, sizeof(out));
  return out;
}
static bool has(const std::string &s, const char *k) { return s.find(k) != std::string::npos; }

int main() {
  hafiza::Depo d;
  d.oku = depoOku;
  d.yaz = depoYaz;
  CHECK(hafiza::begin(d, YEREL_SAAT_FARKI), "begin");
  AracOrtam o;
  o.ses = fSes; o.sesAyarla = fSesAyarla; o.parlaklik = fParlak; o.parlaklikAyarla = fParlakAyarla;
  o.ayar = fAyar; o.durum = fDurum; o.simdi = fSimdi; o.ms = fMs;
  aracBegin(o);
  // 18.10.2026 14:30 Türkiye = 11:30 UTC
  simdiE = hafiza::yerelEpoch(2026, 10, 18, 14, 30);
  {
    int y, m, dd, h, mi, wd;
    hafiza::yerelTakvim(simdiE, &y, &m, &dd, &h, &mi, &wd);
    CHECK(y == 2026 && m == 10 && dd == 18 && h == 14 && mi == 30 && wd == 0, "takvim %d-%d-%d %d:%d gun %d", y, m, dd, h, mi, wd);
    CHECK(simdiE == 1792323000LL, "epoch %lld", (long long)simdiE);     // 2026-10-18T11:30:00Z
  }

  printf("== 1) hafıza: ekle, aynısı tekrar eklenmez, prompt bloğu\n");
  std::string r = arac("remember", "{\"text\":\"Kullanıcının kedisinin adı Pamuk.\",\"source\":\"user_asked\"}");
  CHECK(has(r, "kaydedildi (#1)"), "%s", r.c_str());
  r = arac("remember", "{\"text\":\"kullanıcının kedisinin adı pamuk\",\"source\":\"own_initiative\"}");
  CHECK(has(r, "zaten kayıtlı"), "%s", r.c_str());
  r = arac("remember", "{\"text\":\"Çayı şekersiz içer.\",\"source\":\"own_initiative\"}");
  CHECK(has(r, "#2"), "%s", r.c_str());
  r = arac("remember", "{\"text\":\"Kahvesini sütlü içer.\",\"source\":\"user_confirmed\"}");
  CHECK(hafiza::notSayisi() == 3, "not sayisi %d", hafiza::notSayisi());
  char blok[2048];
  hafiza::promptaYaz(blok, sizeof(blok));
  CHECK(has(blok, "- (18.10) Kullanıcının kedisinin adı Pamuk.") && has(blok, "Çayı şekersiz"), "%s", blok);
  char liste[2048];
  hafiza::listele(liste, sizeof(liste));
  CHECK(has(liste, "#2 (18.10, Nova) Çayı şekersiz içer.") && has(liste, "onayladın"), "%s", liste);
  printf("%s", liste);

  printf("== 2) kayıt ve yeniden yükleme\n");
  CHECK(hafiza::degisti() && hafiza::kaydet() && !hafiza::degisti() && yazmalar == 1, "kaydet");
  CHECK(hafiza::kaydet() && yazmalar == 1, "degismeden yazildi");
  CHECK(hafiza::begin(d, YEREL_SAAT_FARKI) && hafiza::notSayisi() == 3, "yeniden yukleme %d", hafiza::notSayisi());
  r = arac("remember", "{\"text\":\"Bir not daha\",\"source\":\"user_asked\"}");
  CHECK(has(r, "#4"), "numara surmedi: %s", r.c_str());

  printf("== 3) unut: kelimeyle, numarayla, çok eşleşme, hepsi\n");
  r = arac("forget", "{\"query\":\"pamuk\"}");
  CHECK(has(r, "silindi") && has(r, "Pamuk") && hafiza::notSayisi() == 3, "%s", r.c_str());
  r = arac("forget", "{\"query\":\"yok böyle bir şey\"}");
  CHECK(has(r, "eşleşen not yok"), "%s", r.c_str());
  r = arac("forget", "{\"query\":\"#2\"}");
  CHECK(has(r, "Çayı") && hafiza::notSayisi() == 2, "%s", r.c_str());
  for (int i = 0; i < 5; i++) {
    char t[64];
    snprintf(t, sizeof(t), "{\"text\":\"Proje notu %d\",\"source\":\"own_initiative\"}", i);
    arac("remember", t);
  }
  r = arac("forget", "{\"query\":\"proje\"}");
  CHECK(has(r, "daha belirgin") && hafiza::notSayisi() == 7, "%s", r.c_str());
  r = arac("forget", "{\"query\":\"all\"}");
  CHECK(has(r, "bütün notlar silindi (7)") && hafiza::notSayisi() == 0, "%s", r.c_str());
  hafiza::promptaYaz(blok, sizeof(blok));
  CHECK(blok[0] == 0, "bos hafiza blok verdi");

  printf("== 4) dolu hafıza ve uzun not\n");
  for (int i = 0; i < HAFIZA_MAX_NOT; i++) {
    char t[64];
    snprintf(t, sizeof(t), "{\"text\":\"Not %d\",\"source\":\"user_asked\"}", i);
    arac("remember", t);
  }
  r = arac("remember", "{\"text\":\"Bir fazlası\",\"source\":\"user_asked\"}");
  CHECK(has(r, "hafıza dolu"), "%s", r.c_str());
  arac("forget", "{\"query\":\"all\"}");
  std::string uzun = "{\"text\":\"";
  for (int i = 0; i < 120; i++) uzun += "ş";
  uzun += "\",\"source\":\"user_asked\"}";
  r = arac("remember", uzun.c_str());
  hafiza::listele(liste, sizeof(liste));
  {
    // Kesilen not geçerli UTF-8 olmalı (iki baytlık harf ortadan bölünmemeli)
    const char *p = strstr(liste, "ş");
    size_t n = 0;
    while (p && p[n] && p[n] != '\n') n++;
    CHECK(p && n % 2 == 0 && n <= HAFIZA_METIN, "uzun not %zu bayt", n);
  }
  arac("forget", "{\"query\":\"all\"}");

  printf("== 5) zamanlayıcı ve alarm\n");
  r = arac("set_timer", "{\"minutes\":10,\"label\":\"çay\"}");
  CHECK(has(r, "Zamanlayıcı kuruldu (#1): çay, 14:40 (10 dk sonra)"), "%s", r.c_str());
  r = arac("set_alarm", "{\"time\":\"08:00\",\"label\":\"uyan\"}");
  CHECK(has(r, "Alarm kuruldu (#2): uyan, yarın 08:00"), "%s", r.c_str());
  r = arac("set_alarm", "{\"time\":\"15:00\",\"label\":\"ilaç\"}");
  CHECK(has(r, "ilaç, 15:00 (30 dk sonra)"), "%s", r.c_str());
  r = arac("set_alarm", "{\"time\":\"09:15\",\"date\":\"2026-10-20\",\"label\":\"toplantı\"}");
  CHECK(has(r, "20.10 09:15"), "%s", r.c_str());
  r = arac("set_alarm", "{\"time\":\"25:00\",\"label\":\"x\"}");
  CHECK(has(r, "Hata"), "%s", r.c_str());
  for (const char *d : {"yarın", "28.10.2026", "2026-02-31"}) {           // 2.9.39: anlaşılmayan gün sessizce bugüne kurulmaz
    r = arac("set_alarm", (std::string("{\"time\":\"09:15\",\"date\":\"") + d + "\",\"label\":\"x\"}").c_str());
    CHECK(has(r, "Hata") && hafiza::zamanlayiciSayisi() == 4, "%s: %s", d, r.c_str());
  }
  r = arac("list_timers", "{}");
  CHECK(has(r, "#1 zamanlayıcı: çay (14:40, 10 dk sonra); #3 alarm: ilaç (15:00, 30 dk sonra); #2 alarm: uyan (yarın 08:00); #4 alarm: toplantı (20.10 09:15)"), "%s", r.c_str());
  r = arac("cancel_timer", "{\"query\":\"ilaç\"}");
  CHECK(has(r, "iptal edildi: ilaç") && hafiza::zamanlayiciSayisi() == 3, "%s", r.c_str());
  hafiza::Calan c;
  CHECK(!hafiza::calanVar(simdiE + 599, &c), "erken caldi");
  CHECK(hafiza::calanVar(simdiE + 600, &c) && c.id == 1 && !strcmp(c.etiket, "çay") && !c.kacirildi, "calmadi");
  CHECK(hafiza::kaydet() && hafiza::begin(d, YEREL_SAAT_FARKI) && hafiza::zamanlayiciSayisi() == 2, "zamanlayici kaydi");
  // Cihaz kapalıyken geçen alarm: kaçırıldı sayılır
  CHECK(hafiza::calanVar(simdiE + 86400 * 2, &c) && c.kacirildi, "kacirilan");
  simdiE = 0;
  r = arac("set_timer", "{\"minutes\":5,\"label\":\"x\"}");
  CHECK(has(r, "saati henüz"), "%s", r.c_str());
  simdiE = hafiza::yerelEpoch(2026, 10, 18, 14, 30);

  printf("== 6) ses ve parlaklık araçları\n");
  r = arac("set_volume", "{\"level\":40}");
  CHECK(ses == 40 && has(r, "%40"), "%s", r.c_str());
  r = arac("set_volume", "{\"change\":\"up\"}");
  CHECK(ses == 50, "ses %d", ses);
  r = arac("set_volume", "{\"change\":\"down\",\"step\":30}");
  CHECK(ses == 20, "ses %d", ses);
  r = arac("set_brightness", "{\"level\":0}");
  CHECK(parlak == 5, "parlaklik %d", parlak);
  r = arac("change_setting", "{\"setting\":\"wake_sensitivity\",\"value\":\"very_sensitive\"}");
  CHECK(sonAyar == "wake_sensitivity=very_sensitive", "%s", sonAyar.c_str());
  // 2.9.41: atılganlık (speech_eagerness) sesle değişir. Ses modeli aracı görmez: ayarın adı talimatta da geçmeli
  r = arac("change_setting", "{\"setting\":\"speech_eagerness\",\"value\":\"low\"}");
  CHECK(sonAyar == "speech_eagerness=low", "%s", sonAyar.c_str());
  CHECK(strstr(ARAC_TANIMLARI, "\"voice\",\"speech_eagerness\"]"), "atilganlik arac taniminda yok");
  CHECK(strstr(GPTLIVE_NOTU, "eagerness") && strstr(CIHAZ_NOTU, "eagerness"), "atilganlik talimatta yok");
  CHECK(!strstr(CIHAZ_NOTU, "sözünü \"Görüşürüz.\" ile bitir"), "talimat tesekkurde vedalas diyor");
  CHECK(sestarzi::atilganCoz("low") == 1 && sestarzi::atilganCoz("orta") == 2 && sestarzi::atilganCoz("high") == 3 &&
        sestarzi::atilganCoz("varsayilan") == 0 && sestarzi::atilganCoz("cok") == -1, "atilganlik degerleri");
  r = arac("bilinmeyen_arac", "{}");
  CHECK(has(r, "Hata"), "%s", r.c_str());

  printf("== 7) sesle ses komutu (yerel yedek) ve model aracıyla çift değişiklik yok\n");
  struct { const char *s; int bas; int bek; } K[] = {
      {"Sesi kıs", 80, 60}, {"sesini biraz açar mısın", 80, 90}, {"sesi yüzde 40 yap", 80, 40},
      {"Sesi sonuna kadar aç", 50, 100}, {"Ses seviyesini 30 yap", 80, 30}, {"sesi çok yüksek kısar mısın", 80, 50},
      {"Sesin çok güzel", 80, -1}, {"Ses açık mı", 80, -1}, {"bugün hava nasıl", 80, -1}, {"sesi azalt", 10, 0},
      {"Nova sesini yükselt", 60, 80}, {"sessiz ol", 80, -1}, {"sesli kitap aç", 80, -1},
  };
  for (auto &k : K) {
    int v = sesliSesKomutu(k.s, k.bas);
    CHECK(v == k.bek, "'%s' (%d) -> %d, beklenen %d", k.s, k.bas, v, k.bek);
  }
  ses = 80;
  int v = sesliSesKomutu("sesi kıs", ses);
  fSesAyarla(v);
  aracYerelSesYapildi(v);
  msNow += 3000;
  r = arac("set_volume", "{\"change\":\"down\"}");
  CHECK(ses == 60 && has(r, "zaten"), "cift degisti: ses %d, %s", ses, r.c_str());
  msNow += 30000;
  r = arac("set_volume", "{\"change\":\"down\"}");
  CHECK(ses == 50, "sonraki istek uygulanmadi: %d", ses);

  printf("== 8) araç tanımları geçerli JSON\n");
  JsonDocument td;
  CHECK(!deserializeJson(td, ARAC_TANIMLARI) && td.as<JsonArray>().size() == 10, "arac tanimlari");
  for (JsonVariant t : td.as<JsonArray>()) CHECK(t["type"] == "function" && t["name"].is<const char *>() && t["parameters"]["type"] == "object", "arac bicimi");

  printf("== 9) hava durumu cevabı Türkçe özete çevrilir, eskiyince verilmez\n");
  {
    const char *J = "{\"latitude\":39.93,\"current\":{\"time\":\"2026-10-18T14:30\",\"interval\":900,\"temperature_2m\":19.4,"
                    "\"apparent_temperature\":18.2,\"relative_humidity_2m\":61,\"weather_code\":2,\"wind_speed_10m\":12.3},"
                    "\"daily\":{\"time\":[\"2026-10-18\",\"2026-10-19\",\"2026-10-20\"],\"weather_code\":[2,63,0],"
                    "\"temperature_2m_max\":[22.1,20.4,23.0],\"temperature_2m_min\":[14.2,15.0,13.6],\"precipitation_probability_max\":[10,70,0]}}";
    char oz[700];
    CHECK(havaCoz(J, strlen(J), "Ankara", oz, sizeof(oz)), "hava cozulmedi");
    printf("%s\n", oz);
    CHECK(has(oz, "Ankara, saat 14:30") && has(oz, "şu an 19°C (hissedilen 18), parçalı bulutlu, nem %61, rüzgâr 12 km/sa.") &&
          has(oz, "Bugün: 14–22°C, en kötü hâli parçalı bulutlu, yağış ihtimali %10.") &&
          has(oz, "Yarın: 15–20°C, en kötü hâli yağmurlu, yağış ihtimali %70.") && has(oz, "Salı: 14–23°C, en kötü hâli açık") &&
          has(oz, "(Günlük durum o günün en kötü hâli, bütün gün öyle demek değil; şimdiki hava \"şu an\" kısmında.)"), "hava ozeti");
    // 22 Kasım kaydı: şu an açık, gün "kapalı" (günün en kötüsü). Özet bugünü "kapalı" diye vermemeli.
    const char *J2 = "{\"current\":{\"time\":\"2026-11-22T15:30\",\"temperature_2m\":17.0,\"apparent_temperature\":16.0,"
                     "\"relative_humidity_2m\":55,\"weather_code\":1,\"wind_speed_10m\":8},\"daily\":{\"time\":[\"2026-11-22\"],"
                     "\"weather_code\":[3],\"temperature_2m_max\":[18],\"temperature_2m_min\":[10]}}";
    char oz3[700];
    CHECK(havaCoz(J2, strlen(J2), "Ankara", oz3, sizeof(oz3)), "hava 2 cozulmedi");
    CHECK(has(oz3, "şu an 17°C (hissedilen 16), çoğunlukla açık") && has(oz3, "Bugün: 10–18°C, en kötü hâli kapalı.") &&
          !has(oz3, "Bugün: 10–18°C, kapalı"), "bugun celiskili: %s", oz3);
    // Kısa tamponda not sığmazsa özet yine geçerli, not yarım kalmaz
    char oz2[300];
    CHECK(havaCoz(J, strlen(J), "Ankara", oz2, sizeof(oz2)) && !has(oz2, "(Günlük durum o gün"),
          "not kisa tamponda");
    CHECK(!havaCoz("{\"hata\":1}", 11, "x", oz, sizeof(oz)), "bozuk cevap kabul edildi");
    havaSakla("ozet", 1000);
    char hy[100];
    CHECK(havaYazi(hy, sizeof(hy), 1000 + 60000) && !strcmp(hy, "ozet"), "hava yazisi");
    CHECK(!havaYazi(hy, sizeof(hy), 1000 + HAVA_ESKI_MS + 1), "eski hava verildi");
    // ekranın kısa hali
    CHECK(!havaKisa(hy, sizeof(hy), 1000 + 60000), "ozetten kisa hal cikti: %s", hy);   // "ozet": şu an yok
    havaSakla(oz, 5000);
    CHECK(havaKisa(hy, sizeof(hy), 6000) && !strcmp(hy, UI_TR("19° parçalı bulut", "19° partly cloudy")), "kisa: %s", hy);
    CHECK(!havaKisa(hy, sizeof(hy), 5000 + HAVA_ESKI_MS + 1), "eski kisa verildi");
    havaSakla("Hava durumu (Ankara, saat 09:00 itibarıyla): şu an -3°C (hissedilen -7), gök gürültülü fırtınalı, nem %90.", 5000);
    CHECK(havaKisa(hy, sizeof(hy), 6000) && !strcmp(hy, UI_TR("-3° fırtına", "-3° storm")), "eksi: %s", hy);
    havaSakla("Hava durumu (Ankara, saat 09:00 itibarıyla): şu an 7°C (hissedilen 5), değişken, nem %90.", 5000);
    CHECK(havaKisa(hy, sizeof(hy), 6000) && !strcmp(hy, "7°"), "degisken: %s", hy);
    havaSakla("Hava durumu (Ankara, saat 09:00 itibarıyla): şu an 10°C (hissedilen 9), kapalı, nem %90.", 5000);
    CHECK(havaKisa(hy, sizeof(hy), 6000) && !strcmp(hy, UI_TR("10° kapalı", "10° overcast")), "kapali: %s", hy);
    havaSakla("Hava durumu (Ankara, saat 09:00 itibarıyla): şu an 7°C (hissedilen 5), değişken, nem %90.", 5000);
    char kucuk[3];   // "7°" 3 bayt + sonlandırıcı sığmaz
    CHECK(!havaKisa(kucuk, sizeof(kucuk), 6000) && !kucuk[0], "kucuk tampon");
  }
  printf("== 9b) araç etiketleri (ekranda düşünürken)\n");
  CHECK(!strcmp(aracEtiketi("remember"), UI_TR("not alıyor", "taking a note")) &&
        !strcmp(aracEtiketi("set_alarm"), UI_TR("alarm kuruyor", "setting an alarm")) &&
        !strcmp(aracEtiketi("bilinmeyen"), "") && !strcmp(aracEtiketi(nullptr), ""), "etiketler");

  printf("== 10) oturum sonu not çıkarma: istek gövdesi geçerli JSON, cevap hafızaya uygulanır\n");
  {
    arac("forget", "{\"query\":\"all\"}");
    arac("remember", "{\"text\":\"Kullanıcının köpeğinin adı Karabaş.\",\"source\":\"user_asked\"}");
    // Kısa konuşma sıraya alınmaz
    notKonusmaEkle(true, "Görüşürüz");
    notKonusmaEkle(false, "Görüşürüz.");
    CHECK(!notOturumBitti() && !notBekliyor(), "kisa konusma siraya alindi");
    notKonusmaEkle(true, "İki tane su kaplumbağam var, adları Badem ve Fındık. \"Onları\" da yaz.");
    notKonusmaEkle(false, "Not aldım.");
    CHECK(notOturumBitti() && notBekliyor(), "konusma siraya alinmadi");
    char notlar[2048];
    hafiza::numaraliListe(notlar, sizeof(notlar));
    CHECK(has(notlar, "#") && has(notlar, "Karabaş"), "%s", notlar);
    static char g[32768];
    size_t gl = notIstekGovdesi("gpt-6-luna", notlar, "Kullanıcı: Badem ve \"Fındık\"\nNova: Not aldım.\n", g, sizeof(g));
    JsonDocument gd;
    CHECK(gl > 0 && !deserializeJson(gd, g, gl), "govde JSON degil: %.200s", g);
    CHECK(gd["model"] == "gpt-6-luna" && gd["store"] == false && gd["text"]["format"]["type"] == "json_schema" &&
          gd["text"]["format"]["strict"] == true && has(gd["input"] | "", "Karabaş") && has(gd["input"] | "", "\"Fındık\"") &&
          gd["text"]["format"]["schema"]["required"][1] == "sil", "govde alanlari");
    // Responses API cevabı (yapılandırılmış çıktı output_text içinde, JSON yazısı olarak)
    const char *CEVAP = "{\"id\":\"resp_1\",\"status\":\"completed\",\"output\":[{\"type\":\"reasoning\",\"summary\":[]},"
                        "{\"type\":\"message\",\"role\":\"assistant\",\"content\":[{\"type\":\"output_text\",\"text\":"
                        "\"{\\\"ekle\\\":[{\\\"metin\\\":\\\"Kullanıcının Badem ve Fındık adında iki su kaplumbağası var.\\\",\\\"kaynak\\\":\\\"user_asked\\\"},"
                        "{\\\"metin\\\":\\\"Kullanıcının köpeğinin adı Karabaş.\\\",\\\"kaynak\\\":\\\"own_initiative\\\"}],\\\"sil\\\":[]}\"}]}]}";
    char rapor[600];
    int n = notCevabiUygula(CEVAP, strlen(CEVAP), 20261018, rapor, sizeof(rapor));
    CHECK(n == 1 && hafiza::notSayisi() == 2 && has(rapor, "Badem ve Fındık"), "uygulama: %d, %s", n, rapor);
    printf("   %s\n", rapor);
    hafiza::listele(liste, sizeof(liste));
    CHECK(has(liste, "(18.10, senin isteğin) Kullanıcının Badem ve Fındık"), "%s", liste);
    // Silme
    const char *SIL = "{\"output\":[{\"type\":\"message\",\"content\":[{\"type\":\"output_text\",\"text\":\"{\\\"ekle\\\":[],\\\"sil\\\":[\\\"#1\\\"]}\"}]}]}";
    n = notCevabiUygula(SIL, strlen(SIL), 20261018, rapor, sizeof(rapor));
    CHECK(n == 1 && hafiza::notSayisi() == 1 && has(rapor, "Karabaş"), "silme: %d, %s", n, rapor);
    // 2.9.39: model yalnızca "#numara" ile siler
    int n0 = hafiza::notSayisi();
    for (const char *q : {"hepsi", "Kullanıcı", "#", "#1a"}) {
      std::string j = std::string("{\"output\":[{\"type\":\"message\",\"content\":[{\"type\":\"output_text\",\"text\":\"{\\\"ekle\\\":[],\\\"sil\\\":[\\\"") + q + "\\\"]}\"}]}]}";
      notCevabiUygula(j.c_str(), j.size(), 20261018, rapor, sizeof(rapor));
      CHECK(hafiza::notSayisi() == n0, "model '%s' ile not sildi", q);
    }
    const char *BOS = "{\"output\":[{\"type\":\"message\",\"content\":[{\"type\":\"output_text\",\"text\":\"{\\\"ekle\\\":[],\\\"sil\\\":[]}\"}]}]}";
    n = notCevabiUygula(BOS, strlen(BOS), 20261018, rapor, sizeof(rapor));
    CHECK(n == 0 && has(rapor, "yeni not yok"), "bos: %s", rapor);
    const char *HATA = "{\"error\":{\"message\":\"model yok\"},\"status\":\"failed\"}";
    CHECK(notCevabiUygula(HATA, strlen(HATA), 0, rapor, sizeof(rapor)) < 0 && has(rapor, "model yok"), "hata: %s", rapor);
    arac("forget", "{\"query\":\"all\"}");
  }

  printf("== 2.9.40) dolu bekleyenin arkasına yeni konuşma: en eskisi atılır, yenisi tam kalır; ağ hatası bellek düzenini değiştirmez\n");
  {
    for (int d = 0; d < 60; d++) {                 // farklı boylar: kesme noktası Türkçe harfin ortasına da denk gelsin
      for (int i = 0; i < 90; i++) notKonusmaEkle(true, (std::string("Şöyle güzel bir günde çok uzun uzadıya konuştuğum ığdır") + std::string(i % 7 + d % 5, 'x')).c_str());
      notOturumBitti();
      for (int i = 0; i < 3 + d % 9; i++) notKonusmaEkle(false, "Öyle mi, çok iyi.");
      notKonusmaEkle(true, "Hatırla: yedek anahtar çekmecede duruyor.");
      notOturumBitti();
      std::string b = notBekleyenMetin();
      size_t p = b.find("Hatırla: yedek anahtar çekmecede duruyor.");
      CHECK(p != std::string::npos && b.compare(0, 11, "Kullanıcı") >= 0 && (b.rfind("Kullanıcı: ", 0) == 0 || b.rfind("Nova: ", 0) == 0) && b.size() < 8192,
            "bekleyen (%zu): basi '%.30s'", b.size(), b.c_str());
      if (p == std::string::npos) break;
    }
    CHECK(tlsAgHatasi(false, 0) && tlsAgHatasi(false, -0x7F00) && tlsAgHatasi(true, -1) && tlsAgHatasi(true, -0x52) && tlsAgHatasi(true, -0x7280), "ag hatasi");
    CHECK(!tlsAgHatasi(true, -0x7F00) && !tlsAgHatasi(true, -0x7180), "bellek/sifre hatasi ag sayildi");
  }

  printf("== 11) HTTP cevabı ayırma ve parçalı (chunked) gövde\n");
  {
    char h1[] = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n\r\n{\"a\":1}";
    char *g = nullptr; size_t gl = 0;
    CHECK(httpAyir(h1, strlen(h1), &g, &gl) == 200 && gl == 7 && !strncmp(g, "{\"a\":1}", 7), "duz cevap");
    char h2[] = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n4\r\n{\"a\"\r\n3\r\n:12\r\n1\r\n}\r\n0\r\n\r\n";
    CHECK(httpAyir(h2, strlen(h2), &g, &gl) == 200 && gl == 8 && !strcmp(g, "{\"a\":12}"), "parcali: %zu '%s'", gl, g);
    char h3[] = "HTTP/1.1 401 Unauthorized\r\n\r\n{}";
    CHECK(httpAyir(h3, strlen(h3), &g, &gl) == 401, "401");
    char h4[] = "cop";
    CHECK(httpAyir(h4, strlen(h4), &g, &gl) == -1, "cop");
  }

  printf("== 12) eski yerden taşınan kayıt hemen yeni yere yazılır (2.7.0 bölüm tablosu)\n");
  {
    arac("remember", "{\"text\":\"Salyangozlarin adi Test.\",\"source\":\"user_asked\"}");
    CHECK(hafiza::kaydet(), "kaydet");
    std::string eski = depoIcerik;
    hafiza::Depo t = d;
    t.tasindi = []() { return true; };
    CHECK(hafiza::begin(t, YEREL_SAAT_FARKI) && hafiza::notSayisi() == 1, "tasima yukleme %d", hafiza::notSayisi());
    CHECK(hafiza::degisti(), "tasinan kayit kirli sayilmadi (yeni yere yazilmaz)");
    int y0 = yazmalar;
    CHECK(hafiza::kaydet() && yazmalar == y0 + 1 && depoIcerik == eski, "tasinan kayit ayni yazilmadi");
    CHECK(hafiza::begin(d, YEREL_SAAT_FARKI) && !hafiza::degisti(), "normal yuklemede kirli");
    arac("forget", "{\"query\":\"all\"}");
    hafiza::kaydet();
  }

  printf("== 13) gündem: istek gövdesi, cevap çözme, bağlantı temizleme, saatler, talimat bloğu\n");
  {
    static char g[4096];
    size_t gl = gundemIstekGovdesi("gpt-6-luna", "18.10.2026 Pazar, saat 13:05", g, sizeof(g));
    JsonDocument j;
    CHECK(gl > 0 && !deserializeJson(j, g, gl), "govde JSON degil");
    CHECK(j["background"] == true && j["tools"][0]["type"] == "web_search" && j["max_tool_calls"] == GUNDEM_MAX_ARAMA &&
          j["tools"][0]["user_location"]["country"] == "TR" && has(j["input"] | "", "18.10.2026") &&
          has(j["instructions"] | "", "Teknoloji") && !j["store"].is<bool>(), "govde alanlari: %s", g);
    CHECK(gundemIstekGovdesi("m", "x", g, 200) == 0, "sigmayan govde");

    // temizleme
    char t1[] = "**Genel:**\n- Fed faizi indirdi ([reuters.com](https://www.reuters.com/x?utm_source=openai)).\n"
                "- [OpenAI](https://openai.com) yeni model duyurdu (apnews.com).\n\n"
                "## Teknoloji:\n-  Çip satışları %3.5 arttı  ; bkz https://example.com/a  \n- \n";
    gundemTemizle(t1);
    CHECK(!strcmp(t1, "Genel:\n- Fed faizi indirdi.\n- OpenAI yeni model duyurdu.\nTeknoloji:\n- Çip satışları %3.5 arttı; bkz"),
          "temizle: [%s]", t1);
    char t2[] = "GPT-5.5 (3.5 kat hızlı) geldi (bbc.co.uk/news).";
    gundemTemizle(t2);
    CHECK(!strcmp(t2, "GPT-5.5 (3.5 kat hızlı) geldi."), "temizle2: [%s]", t2);

    // oluşturma cevabı: kuyrukta
    GundemCevap c;
    char oz[GUNDEM_CAP + 1], hata[240] = "";
    const char *K = "{\"id\":\"resp_abc123\",\"object\":\"response\",\"status\":\"queued\",\"output\":[]}";
    CHECK(gundemCevapCoz(K, strlen(K), &c, oz, sizeof(oz), hata, sizeof(hata)) && !strcmp(c.id, "resp_abc123") &&
          !strcmp(c.durum, "queued") && !c.metinVar, "kuyruk: %s %s", c.id, c.durum);
    // yoklama cevabı: bitti, arama + mesaj
    const char *B = "{\"id\":\"resp_abc123\",\"status\":\"completed\",\"output\":[{\"type\":\"reasoning\",\"summary\":[]},"
                    "{\"type\":\"web_search_call\",\"status\":\"completed\",\"action\":{\"type\":\"search\",\"query\":\"haber\"}},"
                    "{\"type\":\"message\",\"content\":[{\"type\":\"output_text\",\"text\":\"Genel:\\n- Deprem oldu "
                    "([aa.com.tr](https://aa.com.tr/x)).\\nTeknoloji:\\n- Yeni çip.\",\"annotations\":[{\"type\":\"url_citation\","
                    "\"url\":\"https://aa.com.tr/x\",\"title\":\"AA\",\"start_index\":20,\"end_index\":50}]}]}]}";
    CHECK(gundemCevapCoz(B, strlen(B), &c, oz, sizeof(oz), hata, sizeof(hata)) && c.metinVar &&
          !strcmp(oz, "Genel:\n- Deprem oldu.\nTeknoloji:\n- Yeni çip."), "bitti: [%s]", oz);
    const char *F = "{\"id\":\"resp_x\",\"status\":\"failed\",\"error\":{\"message\":\"kota\"},\"output\":[]}";
    hata[0] = 0;
    CHECK(gundemCevapCoz(F, strlen(F), &c, oz, sizeof(oz), hata, sizeof(hata)) && !c.metinVar && has(hata, "failed") &&
          has(hata, "kota"), "basarisiz: %s", hata);
    const char *E = "{\"error\":{\"message\":\"Unsupported parameter: max_tool_calls\"}}";
    CHECK(!gundemCevapCoz(E, strlen(E), &c, oz, sizeof(oz), hata, sizeof(hata)) && has(hata, "max_tool_calls"), "hata: %s", hata);

    // saatler (8, 13, 19 yerel)
    int64_t s1205 = hafiza::yerelEpoch(2026, 10, 18, 12, 5), s1305 = hafiza::yerelEpoch(2026, 10, 18, 13, 5);
    int64_t s0810 = hafiza::yerelEpoch(2026, 10, 18, 8, 10), s0700 = hafiza::yerelEpoch(2026, 10, 18, 7, 0);
    int64_t dun1930 = hafiza::yerelEpoch(2026, 10, 17, 19, 30), dun1830 = hafiza::yerelEpoch(2026, 10, 17, 18, 30);
    CHECK(gundemZamani(0, s1205, YEREL_SAAT_FARKI), "hic cekilmedi");
    CHECK(!gundemZamani(s0810, s1205, YEREL_SAAT_FARKI), "08:10'da cekildi, 12:05'te tekrar");
    CHECK(gundemZamani(s0810, s1305, YEREL_SAAT_FARKI), "13:05'te yenilenmedi");
    CHECK(!gundemZamani(dun1930, s0700, YEREL_SAAT_FARKI), "dun 19:30'dan sonra sabah 7'de cekildi");
    CHECK(gundemZamani(dun1830, s0700, YEREL_SAAT_FARKI), "dun 18:30'dan sonra 19 kacirildi");
    CHECK(!gundemZamani(s1305, 0, YEREL_SAAT_FARKI), "saat bilinmiyor");

    // saklama ve talimat bloğu
    char yb[GUNDEM_CAP + 96];
    CHECK(gundemYazi(yb, sizeof(yb), s1305, YEREL_SAAT_FARKI) == 0, "bos gundem yazildi");
    gundemSakla("Genel:\n- Deprem oldu.", s0810);
    CHECK(gundemYazi(yb, sizeof(yb), s1205, YEREL_SAAT_FARKI) && has(yb, "bugün saat 08:10 itibarıyla") && has(yb, "Deprem"), "blok: %s", yb);
    CHECK(gundemYazi(yb, sizeof(yb), hafiza::yerelEpoch(2026, 10, 19, 7, 0), YEREL_SAAT_FARKI) == 0, "14 saatten eski verildi");
    gundemSakla("Genel:\n- X.", dun1930);
    CHECK(gundemYazi(yb, sizeof(yb), s0700, YEREL_SAAT_FARKI) && has(yb, "dün saat 19:30"), "dun: %s", yb);
    std::string uzun(GUNDEM_CAP * 2, 'a');
    uzun[GUNDEM_CAP - 1] = (char)0xC5; uzun[GUNDEM_CAP] = (char)0x9F;   // "ş" sınırda bölünmesin
    gundemSakla(uzun.c_str(), s0810);
    CHECK(strlen(gundemMetni()) == GUNDEM_CAP - 1, "kesme %zu", strlen(gundemMetni()));
    CHECK(gundemVakti() == s0810, "vakit");
    gundemSakla("", s0810);
    CHECK(gundemVakti() == 0, "bos metin vakit sifirlamadi");
  }

  printf("== ısı ölçer: BTHome v2, pvvx, ATC1441 yayınları çözülür; stok ve şifreli tanınır (2.9.4)\n");
  {
    const uint8_t mac[6] = {0xC3, 0xB2, 0xA1, 0x38, 0xC1, 0xA4};     // NimBLE sırası (ilk bayt en az anlamlı)
    // pvvx BTHome v2: bayraklar, servis verisi (paket no, pil %90, 21,64 °C, %55,32, 3,004 V), ad
    const uint8_t bth[] = {0x02, 0x01, 0x06, 0x11, 0x16, 0xD2, 0xFC, 0x40, 0x00, 0x7F, 0x01, 0x5A, 0x02, 0x74, 0x08,
                           0x03, 0x9C, 0x15, 0x0C, 0xBC, 0x0B, 0x0B, 0x09, 'A', 'T', 'C', '_', 'A', '1', 'B', '2', 'C', '3'};
    IsiOkuma o;
    const char *d = nullptr;
    CHECK(isiolcerCoz(bth, sizeof(bth), mac, -71, o, &d), "bthome okunmadi");
    CHECK(o.var && fabsf(o.sicaklik - 21.64f) < 0.001f && fabsf(o.nem - 55.32f) < 0.001f, "bthome %f %f", o.sicaklik, o.nem);
    CHECK(o.pil == 90 && o.pilMv == 3004 && o.rssi == -71 && !strcmp(o.bicim, "BTHome v2"), "bthome pil %d %d", o.pil, o.pilMv);
    CHECK(o.mac[0] == 0xA4 && o.mac[5] == 0xC3, "mac sirasi");
    char y[96];
    isiolcerYazi(o, y, sizeof(y));
    CHECK(!strcmp(y, "21.6°C, nem %55, ölçer pili %90 (3.00 V)"), "yazi '%s'", y);
    // BTHome parça parça: önce sıcaklık, sonra nem (aynı okumada birleşir)
    const uint8_t p1[] = {0x09, 0x16, 0xD2, 0xFC, 0x40, 0x00, 0x01, 0x02, 0x10, 0x09};
    const uint8_t p2[] = {0x09, 0x16, 0xD2, 0xFC, 0x40, 0x00, 0x02, 0x03, 0x88, 0x13};
    IsiOkuma b;
    CHECK(isiolcerCoz(p1, sizeof(p1), mac, -60, b, &d) && !b.var, "yalniz sicaklikla tam sayildi");
    CHECK(isiolcerCoz(p2, sizeof(p2), mac, -60, b, &d) && b.var && fabsf(b.sicaklik - 23.2f) < 0.01f &&
          fabsf(b.nem - 50.0f) < 0.01f, "parcali %d %f %f", b.var, b.sicaklik, b.nem);
    // şifreli BTHome: okunmaz, sebebi söylenir
    const uint8_t enc[] = {0x0B, 0x16, 0xD2, 0xFC, 0x41, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88};
    IsiOkuma e; d = nullptr;
    CHECK(!isiolcerCoz(enc, sizeof(enc), mac, -60, e, &d) && d && !strcmp(d, "şifreli"), "sifreli tanınmadi");
    // pvvx custom (UUID 0x181A, 15 bayt)
    const uint8_t pv[] = {0x12, 0x16, 0x1A, 0x18, 0xC3, 0xB2, 0xA1, 0x38, 0xC1, 0xA4, 0x74, 0x08, 0x9C, 0x15, 0xBC, 0x0B, 0x5A, 0x01, 0x00};
    IsiOkuma v;
    CHECK(isiolcerCoz(pv, sizeof(pv), mac, -65, v, &d) && v.var && fabsf(v.sicaklik - 21.64f) < 0.001f && v.pil == 90 &&
          v.pilMv == 3004 && !strcmp(v.bicim, "pvvx"), "pvvx %f %d", v.sicaklik, v.pil);
    // ATC1441 (UUID 0x181A, 13 bayt, büyük uçlu)
    const uint8_t at[] = {0x10, 0x16, 0x1A, 0x18, 0xA4, 0xC1, 0x38, 0xA1, 0xB2, 0xC3, 0x00, 0xD8, 0x37, 0x5A, 0x0B, 0xBC, 0x07};
    IsiOkuma a;
    CHECK(isiolcerCoz(at, sizeof(at), mac, -65, a, &d) && a.var && fabsf(a.sicaklik - 21.6f) < 0.001f && a.nem == 55 &&
          a.pilMv == 3004 && !strcmp(a.bicim, "ATC1441"), "atc %f %f %d", a.sicaklik, a.nem, a.pilMv);
    // eksi sıcaklık (BTHome, -5,25 °C)
    const uint8_t ek[] = {0x07, 0x16, 0xD2, 0xFC, 0x40, 0x02, 0xF2, 0xFD, 0x06, 0x16, 0xD2, 0xFC, 0x40, 0x2E, 0x28};
    IsiOkuma k;
    CHECK(isiolcerCoz(ek, sizeof(ek), mac, -65, k, &d) && k.var && fabsf(k.sicaklik + 5.26f) < 0.001f && k.nem == 40,
          "eksi %f %f", k.sicaklik, k.nem);
    // Xiaomi'nin kendi yazılımı: tanınır, okunmaz
    const uint8_t mi[] = {0x02, 0x01, 0x06, 0x15, 0x16, 0x95, 0xFE, 0x58, 0x58, 0x5B, 0x05, 0x01, 0xC3, 0xB2, 0xA1, 0x38, 0xC1,
                          0xA4, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE};
    IsiOkuma m; d = nullptr;
    CHECK(!isiolcerCoz(mi, sizeof(mi), mac, -70, m, &d) && d && !strcmp(d, "stok"), "stok tanınmadi");
    // bozuk paketler: çökmez, okumaz
    const uint8_t boz1[] = {0x1F, 0x16, 0xD2, 0xFC, 0x40, 0x02};
    const uint8_t boz2[] = {0x05, 0x16, 0xD2, 0xFC, 0x40, 0x02};          // sıcaklığın yarısı yok
    const uint8_t boz3[] = {0x07, 0x16, 0xD2, 0xFC, 0x40, 0x53, 0x02, 0x10};   // boyu bilinmeyen nesne: dur
    IsiOkuma z; d = nullptr;
    CHECK(!isiolcerCoz(boz1, sizeof(boz1), mac, 0, z, &d) && !isiolcerCoz(boz2, sizeof(boz2), mac, 0, z, &d) &&
          !isiolcerCoz(boz3, sizeof(boz3), mac, 0, z, &d) && !d && !z.var, "bozuk paket okundu");
    CHECK(!isiolcerCoz(bth, 0, mac, 0, z, &d), "bos paket");
  }

  printf("== araya girme: onay sesi mi, gerçek söz mü (2.9.7)\n");
  {
    const char *onay[] = {"hı hı", "Hı hı.", "evet", "Evet evet", "tamam tamam", "Mm-hmm", "yeah", "ok", "Aynen.", "hmm",
                          "Hıhı", "", "  , . ", "peki", "Doğru", "anladım", "Okay",
                          "Hım", "hım hım", "Değil mi?", "di mi", "dimi", "Öyle mi", "aynen öyle", "evet, değil mi"};
    for (const char *t : onay) CHECK(!sozkesme::gercekSoz(t), "onay gercek soz sayildi: '%s'", t);
    const char *gercek[] = {"dur", "Neye", "Bunları", "öyle değil", "dur bir saniye", "değil", "Değil ki", "di", "mi", "hı hı ama", "Stop", "bekle",
                            "Sineğe diyorum", "Tamam. Mm-hmm ama bekle", "evet de", "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"};
    for (const char *t : gercek) CHECK(sozkesme::gercekSoz(t), "gercek soz onay sayildi: '%s'", t);
    CHECK(!sozkesme::gercekSoz(nullptr), "bos isaretci");
    // 2.9.37: yarım gelen döküm. Onaya dönüşebilecek parça bekletilir, dönüşemeyecek olan hemen keser
    using namespace sozkesme;
    const char *bekle[] = {" Değ", " Değil", " Değil ", " Değil m", " D", " Tam", "Evet, değ", " Do"};
    for (const char *t : bekle) CHECK(karar(t, false) == BEKLE, "beklemedi (%d): '%s'", karar(t, false), t);
    const char *hemen[] = {" Dur", " Sus", " Kes", " Bekle", " Hayır", " Değil ki", " Değ ", " Tamam ama", " Stop"};
    for (const char *t : hemen) CHECK(karar(t, false) == GERCEK, "hemen kesmedi (%d): '%s'", karar(t, false), t);
    const char *onayY[] = {" Hım", " Değil mi", " Değil mi?", " Evet", " Öyle mi"};
    for (const char *t : onayY) CHECK(karar(t, false) == ONAY_SOZU, "onay degil (%d): '%s'", karar(t, false), t);
    CHECK(karar(" Değ", true) == GERCEK && karar(" Değil", true) == GERCEK, "devami gelmeyen yarim soz");
  }

  printf("== konuşma tarzı: panel değerleri ve talimat satırı (2.9.5)\n");
  {
    char k[24], t[256];
    hafiza::katla("Hızlı", k, sizeof(k));
    CHECK(sestarzi::hizCoz(k) == sestarzi::YUKSEK, "hizli: '%s'", k);
    hafiza::katla("YAVAŞ", k, sizeof(k));
    CHECK(sestarzi::hizCoz(k) == sestarzi::DUSUK, "yavas: '%s'", k);
    hafiza::katla("Canlı", k, sizeof(k));
    CHECK(sestarzi::enerjiCoz(k) == sestarzi::YUKSEK, "canli: '%s'", k);
    CHECK(sestarzi::hizCoz("slow") == 0 && sestarzi::hizCoz("normal") == 1 && sestarzi::hizCoz("fast") == 2, "hiz ingilizce");
    CHECK(sestarzi::enerjiCoz("calm") == 0 && sestarzi::enerjiCoz("lively") == 2, "enerji ingilizce");
    CHECK(sestarzi::hizCoz("turbo") == -1 && sestarzi::enerjiCoz("") == -1, "taninmayan deger");
    CHECK(!sestarzi::gecerli(-1) && !sestarzi::gecerli(3) && sestarzi::gecerli(1), "gecerli");
    CHECK(sestarzi::talimat(1, 1, t, sizeof(t)) == 0 && t[0] == 0, "ikisi normalken satir eklendi: %s", t);
    size_t n = sestarzi::talimat(0, 2, t, sizeof(t));
    CHECK(n == strlen(t) && !strncmp(t, "\n\nKonuşma tarzı", 17) && strstr(t, "yavaş") && strstr(t, "enerjik") && t[n - 1] != ' ',
          "yavas+canli: '%s'", t);
    n = sestarzi::talimat(2, 1, t, sizeof(t));
    CHECK(n && strstr(t, "hızlı") && !strstr(t, "Sesin"), "yalniz hiz: '%s'", t);
    CHECK(sestarzi::talimat(0, 0, t, 40) == 0 && t[0] == 0, "kucuk tamponda yarim satir kaldi");
  }

  printf("== harf sınırında kopyalama ve ekleme (2.9.9, inceleme C1/B2)\n");
  {
    char b[8];
    CHECK(utf8Kopyala(b, sizeof(b), "abc") == 3 && !strcmp(b, "abc"), "kisa yazi");
    CHECK(utf8Kopyala(b, sizeof(b), "şşşş") == 6 && !strcmp(b, "şşş"), "iki baytlik harf ortadan bolundu: '%s'", b);
    CHECK(utf8Kopyala(b, sizeof(b), "aşşşş") == 7 && !strcmp(b, "aşşş"), "sinirda tam harf: '%s'", b);
    CHECK(utf8Kopyala(b, sizeof(b), "ab€€") == 5 && !strcmp(b, "ab€"), "uc baytlik harf: '%s'", b);
    CHECK(utf8Kopyala(b, sizeof(b), nullptr) == 0 && b[0] == 0, "bos isaretci");
    CHECK(utf8Kopyala(b, 1, "abc") == 0 && b[0] == 0, "tek baytlik tampon");
    char e[16] = "";
    utf8Ekle(e, sizeof(e), "\n", "çay");
    CHECK(!strcmp(e, "çay"), "bos tampona ayracsiz ekleme: '%s'", e);
    utf8Ekle(e, sizeof(e), "\n", "ilaç ilaç");
    CHECK(!strcmp(e, "çay\nilaç ila"), "sigmayan ekleme harf sinirinda: '%s'", e);
    CHECK(strlen(e) < sizeof(e), "tasma");
    const char *k = "abşç€";                       // a b ş(2) ç(2) €(3) = 9 bayt
    CHECK(utf8Kirp(k, 9) == 9 && utf8Kirp(k, 8) == 6 && utf8Kirp(k, 7) == 6 && utf8Kirp(k, 6) == 6 && utf8Kirp(k, 5) == 4 &&
          utf8Kirp(k, 3) == 2 && utf8Kirp(k, 2) == 2 && utf8Kirp(k, 0) == 0, "kirpma");
  }

  printf("== yankı: Nova'nın son sözünün tekrarı mı (2.9.11, sozkesme::SonSozler)\n");
  {
    sozkesme::SonSozler y;
    CHECK(!y.yankiMi(" Bulut", 1000, 8000), "bos halkada yanki");
    y.ekle("Benim bulutlarımın nasıl oluştuğunu", 1000);
    y.ekle(" senin için de öyle", 1500);
    CHECK(y.yankiMi(" Bulut", 2000, 8000), "Bulut yanki sayilmadi");
    CHECK(y.yankiMi("Bulutlarının nasıl oluştuğumu", 2500, 8000), "kayan dokum yanki sayilmadi");
    CHECK(y.yankiMi(" Senin", 2000, 8000) && y.yankiMi("Senin için de", 2000, 8000), "Senin yanki sayilmadi");
    CHECK(!y.yankiMi(" ama dur", 2000, 8000), "gercek soz yanki sayildi");
    CHECK(!y.yankiMi("Bulut dedin ama", 2000, 8000), "yeni kelimeli soz yanki sayildi");
    CHECK(!y.yankiMi(" Bulut", 12000, 8000), "eski soz yanki sayildi");
    CHECK(!y.yankiMi(" ve", 2000, 8000) && !y.yankiMi(" .", 2000, 8000), "kisa kelime yanki sayildi");
    CHECK(!y.yankiMi(" Neden", 2000, 8000), "Neden ~ nasil benzer sayildi");
    for (int i = 0; i < 100; i++) y.ekle("dolgu kelime", 3000);   // halka taşar, eskiler gider
    CHECK(!y.yankiMi(" Bulut", 3000, 8000), "halka tasinca eski kelime kaldi");
    y.temizle();
    CHECK(!y.yankiMi(" dolgu", 3000, 8000), "temizle calismadi");
  }

  printf("\nSONUC: %s (%d hata)\n", fails ? "BASARISIZ" : "GECTI", fails);
  return fails ? 1 : 0;
}
