#define lav lav_o
#include "lav_basvuru.h"
#undef lav
// Ekran çiziminin ve yazı tamponunun masaüstü testi (Lav, 2.9.38)
// Derleme: build.sh (AddressSanitizer ile; tampon dışına yazma hemen yakalanır)
#include "ekran.h"
#include "lav.h"
#include <chrono>
#include "pencere.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
#include <chrono>

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("  !! BASARISIZ (%s:%d): ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static bool gecerliUtf8(const char *s) {
  const unsigned char *p = (const unsigned char *)s;
  while (*p) {
    int n = *p < 0x80 ? 1 : (*p & 0xE0) == 0xC0 ? 2 : (*p & 0xF0) == 0xE0 ? 3 : (*p & 0xF8) == 0xF0 ? 4 : 0;
    if (!n) return false;
    for (int i = 1; i < n; i++) if ((p[i] & 0xC0) != 0x80) return false;
    p += n;
  }
  return true;
}

static int farkli(const uint16_t *t, int x0, int y0, int x1, int y1) {   // zeminden farklı piksel sayısı
  int n = 0;
  for (int y = y0; y < y1; y++)
    for (int x = x0; x < x1; x++) n += t[y * ekran::GEN + x] != t[0];
  return n;
}

// Çizim durumludur (yaylar, geçişler): v'yi verilen süre boyunca 30 kare/sn oynatır, son kareyi bırakır
static void oyna(uint16_t *t, ekran::Veri &v, float sn) {
  for (int i = 0; i < (int)(sn * 30 + 0.5f); i++) { v.t += 1 / 30.0f; ekran::ciz(t, v); }
}

int main() {
  char g[1024];
  printf("== 1) temizle: boşluklar, satır sonları, emoji, Türkçe harfler\n");
  {
    char o[200];
    ekran::temizle("  Merhaba\n\ndünya\t !  ", o, sizeof(o), true);
    CHECK(!strcmp(o, "Merhaba dünya ! "), "[%s]", o);
    ekran::temizle("Çok güzel 😄 şey… “tamam” – ok", o, sizeof(o), false);
    CHECK(!strcmp(o, "Çok güzel şey… “tamam” – ok"), "[%s]", o);
    ekran::temizle("a\xC5", o, sizeof(o), false);              // yarım harf atılır
    CHECK(!strcmp(o, "a"), "[%s]", o);
    ekran::temizle("x\x80y\xFFz", o, sizeof(o), false);
    CHECK(!strcmp(o, "xyz"), "[%s]", o);
    ekran::temizle("ğğğğğğğğğğ", o, 9, false);                  // küçük tamponda harf bölünmez
    CHECK(gecerliUtf8(o) && strlen(o) <= 8, "[%s]", o);
    ekran::temizle(nullptr, o, sizeof(o), false);
    CHECK(o[0] == 0, "null");
  }

  printf("== 2) ekle: vurgu son parçada, dolunca baştan kelime sınırında kırpılır\n");
  {
    char b[101] = "";
    int v = -1;
    ekran::ekle(b, 100, "Keşke.", &v, g, sizeof(g));
    CHECK(v == 0 && !strcmp(b, "Keşke."), "ilk: %d [%s]", v, b);
    ekran::ekle(b, 100, " Ama biri uyuyacaksa", &v, g, sizeof(g));
    CHECK(v == (int)strlen("Keşke.") && !strcmp(b + v, " Ama biri uyuyacaksa"), "ikinci: %d [%s]", v, b);
    ekran::ekle(b, 100, " o sensin.", &v, g, sizeof(g));
    for (int i = 0; i < 40; i++) {
      ekran::ekle(b, 100, " Akşama yağmur var, şşş.", &v, g, sizeof(g));
      CHECK(strlen(b) <= 100 && gecerliUtf8(b), "tur %d: %zu", i, strlen(b));
      CHECK(v >= 0 && v <= (int)strlen(b) && !strcmp(b + v, " Akşama yağmur var, şşş."), "vurgu tur %d: %d", i, v);
    }
    CHECK(b[0] != ' ', "kirpma bosluk birakti [%s]", b);
    // tek parça tampondan uzun
    std::string uzun;
    for (int i = 0; i < 60; i++) uzun += "çğış ";
    ekran::ekle(b, 100, uzun.c_str(), &v, g, sizeof(g));
    CHECK(strlen(b) <= 100 && gecerliUtf8(b) && v == 0, "uzun: %zu %d", strlen(b), v);
    // ardışık boşluk iki parça arasında da teke iner
    char c[50] = "";
    ekran::ekle(c, 49, "bir ", nullptr, g, sizeof(g));
    ekran::ekle(c, 49, " iki", nullptr, g, sizeof(g));
    CHECK(!strcmp(c, "bir iki"), "[%s]", c);
  }

  printf("== 3) bütün durumlar çizilir; uzun ve tuhaf yazılar taşmaz\n");
  {
    std::vector<uint16_t> t(ekran::GEN * ekran::YUK + 64, 0xBEEF);   // sondaki 64 nöbetçi
    std::string cokUzun;
    for (int i = 0; i < 40; i++) cokUzun += "Uzuuuuuuuuuuuuuuuuuuuuuuuuuuunkelime ";
    const char *yazilar[] = {"", "Kısa.", cokUzun.c_str(), "😄😄😄", "ğĞıİşŞçÇöÖüÜâîû…·°–’"};
    ekran::Durum durumlar[] = {ekran::ACILIS, ekran::WIFI, ekran::BAGLANIYOR, ekran::UYKU, ekran::DINLIYOR,
                               ekran::DUSUNUYOR, ekran::KONUSUYOR, ekran::GUNCELLEME, ekran::PIL_BITTI};
    int kare = 0;
    double enUzunMs = 0;
    for (auto d : durumlar)
      for (auto y : yazilar)
        for (int k = 0; k < 4; k++) {
          ekran::Veri v;
          v.durum = d;
          v.t = k * 917.3f;
          v.mik = k / 3.0f; v.ses = 1.0f - k / 3.0f;
          v.pil = k == 0 ? -1 : k * 40;          // 120 de denenir
          v.wifi = k & 1; v.rssi = -40 - k * 15;
          v.saat = k == 0 ? -1 : 23; v.dakika = 59; v.gun = 31; v.ay = k == 3 ? 13 : 12; v.haftaGunu = 6;
          // konuşma ekranı: boş, üç söz ve sekiz söz (hepsi aynı yazı; uzun kelime, emoji, Türkçe harfler)
          ekran::Mesaj m[8];
          for (int i = 0; i < 8; i++) { m[i].kim = (uint8_t)(i & 1); m[i].s = y; }
          v.sohbet = k == 0 ? nullptr : m; v.sohbetN = k == 0 ? 0 : (k == 1 ? 3 : 8);
          v.hava = y; v.etkinlik = y; v.bildirim = k == 2 ? y : "";
          v.etkinlikSn = k - 1; v.bootIpucu = k == 3; v.ota = k * 50;
          auto a = std::chrono::steady_clock::now();
          ekran::ciz(t.data(), v);
          double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count();
          if (ms > enUzunMs) enUzunMs = ms;
          kare++;
        }
    bool nobet = true;
    for (int i = 0; i < 64; i++) nobet &= t[ekran::GEN * ekran::YUK + i] == 0xBEEF;
    CHECK(nobet, "tampon disina yazildi");
    printf("   %d kare çizildi, en uzunu %.2f ms (masaüstünde)\n", kare, enUzunMs);
  }

  const int G = ekran::GEN, Y = ekran::YUK;
  auto govde = [&](const std::vector<uint16_t> &t) { return farkli(t.data(), 0, 0, 160, 82); };
  auto ayni = [&](const std::vector<uint16_t> &a, const std::vector<uint16_t> &b, int y0, int y1) {
    return !memcmp(&a[y0 * G], &b[y0 * G], (size_t)(y1 - y0) * G * 2);
  };
  // Bölgede rengi (r,g,b oranı) verilen tona yakın piksel sayısı
  auto say = [&](const std::vector<uint16_t> &t, bool mor, int x0, int y0, int x1, int y1) {
    int n = 0;
    for (int y = y0; y < y1; y++)
      for (int x = x0; x < x1; x++) {
        uint16_t p = t[y * G + x];
        int r = (p >> 11) * 255 / 31, gg = ((p >> 5) & 63) * 255 / 63, b = (p & 31) * 255 / 31;
        n += mor ? (b > 45 && b > r && b > gg * 2) : (r > 90 && r > b * 3 && gg > b);
      }
    return n;
  };

  printf("== 4) uyku ekranı: saat, tarih, hava, not\n");
  {
    std::vector<uint16_t> t(G * Y), t2(G * Y);
    ekran::Veri v;
    v.durum = ekran::UYKU; v.saat = 3; v.dakika = 15; v.gun = 20; v.ay = 10; v.haftaGunu = 2; v.pil = 79; v.bootIpucu = false;
    oyna(t.data(), v, 3);
    CHECK(farkli(t.data(), 30, 18, 130, 46) > 400, "saat cizilmedi");
    CHECK(farkli(t.data(), 40, 80, 120, 91) > 60, "tarih cizilmedi");
    CHECK(farkli(t.data(), 4, 105, 100, 128) == 0 && farkli(t.data(), 120, 105, 156, 128) > 20, "pil yuzdesi yok ya da hava yeri dolu");
    CHECK(say(t, true, 0, 50, 60, 80) > 60 && say(t, false, 100, 50, 160, 80) > 60, "saatin altindaki sivi yok");
    v.hava = "18° parçalı bulut";
    oyna(t.data(), v, 0.1f);
    CHECK(farkli(t.data(), 4, 105, 100, 128) > 60, "hava cizilmedi");
    v.bildirim = "Mikrofonlardan ses gelmiyor.";
    oyna(t2.data(), v, 1);
    CHECK(farkli(t2.data(), 0, 105, 160, 128) > 60 && !ayni(t, t2, 105, 128), "uykuda not yok");
    v.bildirim = ""; v.saat = -1;
    oyna(t.data(), v, 1.5f);
    CHECK(farkli(t.data(), 40, 84, 120, 93) == 0, "saat yokken tarih yazildi");
  }

  printf("== 5) uyanma ve uykuya dönüş akıcı: gövde bir karede sıçramaz, sonra ekran durulur\n");
  {
    std::vector<uint16_t> t(G * Y), once(G * Y);
    ekran::Veri v;
    v.saat = 21; v.dakika = 47; v.durum = ekran::UYKU; v.bootIpucu = false;
    oyna(t.data(), v, 3);
    CHECK(!ekran::hareketli(), "uykuda gecis bitmedi");
    int enCok = 0;
    bool goruldu = false;
    for (int i = 0; i < 180; i++) {                        // 1 sn uyku, 2 sn dinleme, 3 sn uyku
      once = t;
      v.durum = i < 30 || i >= 90 ? ekran::UYKU : ekran::DINLIYOR;
      v.t += 1 / 30.0f;
      ekran::ciz(t.data(), v);
      goruldu |= i >= 90 && ekran::hareketli();
      int n = abs(govde(t) - govde(once));
      if (n > enCok) enCok = n;
      int acik = 0;                                        // rakamların açık tonu; gövde o kadar açık değil
      for (int k = 18 * G; k < 46 * G; k++) acik += ((t[k] >> 5) & 63) > 34 && (t[k] & 31) > 16;
      if (i == 33) CHECK(acik > 150, "uyaninca saat birden kayboldu");   // 0,1 sn: rakamlar daha yeni eriyor
      if (i == 89) CHECK(farkli(t.data(), 60, 108, 156, 128) == 0 && govde(t) > 1500, "uyaninca govde yok");
    }
    printf("   gövde alanı bir karede en çok %d piksel değişti\n", enCok);
    CHECK(enCok < 1000, "govde sicradi (%d)", enCok);
    CHECK(goruldu && !ekran::hareketli(), "uykuya donus gecisi bildirilmedi ya da bitmedi");
    CHECK(farkli(t.data(), 30, 18, 130, 46) > 400, "saat geri gelmedi");
  }

  printf("== 6) konuşma: ses gövdeyi büyütür, renk konuşanındır, ikisi birden iki renk\n");
  {
    std::vector<uint16_t> t(G * Y);
    ekran::Mesaj m[3] = {{0, "How is the weather"}, {1, "Sunny and warm today."}, {0, "Great thanks"}};
    ekran::Veri v;
    v.sohbet = m; v.sohbetN = 3; v.durum = ekran::DINLIYOR;
    oyna(t.data(), v, 3);
    int sessiz = govde(t);
    CHECK(say(t, false, 0, 0, 160, 82) < sessiz / 20, "sessiz dinlemede Nova'nin rengi var");
    v.mik = 0.9f; oyna(t.data(), v, 2);
    CHECK(govde(t) > sessiz * 5 / 4, "kullanici sesinde govde buyumedi %d/%d", govde(t), sessiz);
    CHECK(say(t, true, 0, 0, 160, 82) > govde(t) / 2, "kullanicinin rengi yok");
    CHECK(say(t, true, 0, 94, 160, 108) > 20 && say(t, false, 0, 94, 160, 108) == 0, "kullanicinin sozu kendi renginde degil");
    v.durum = ekran::KONUSUYOR; v.mik = 0; v.ses = 0.9f; v.sohbetN = 2;
    oyna(t.data(), v, 2);
    CHECK(say(t, false, 0, 0, 160, 82) > govde(t) / 2 && say(t, true, 0, 0, 160, 82) < govde(t) / 20, "Nova'nin rengi yok");
    CHECK(say(t, false, 0, 94, 160, 108) > 20 && say(t, true, 0, 82, 160, 94) > 20, "sozler kisilerin renginde degil");
    v.mik = 0.9f; oyna(t.data(), v, 2);
    CHECK(say(t, true, 0, 0, 160, 82) > govde(t) / 8 && say(t, false, 0, 0, 160, 82) > govde(t) / 8, "ikisi birden iki renk degil");
    v.durum = ekran::DUSUNUYOR; v.etkinlik = "searching…"; v.etkinlikSn = 4; v.mik = 0; v.ses = 0;
    oyna(t.data(), v, 2);
    CHECK(farkli(t.data(), 0, 94, 160, 108) > 40 && farkli(t.data(), 0, 108, 160, 128) > 40, "etkinlik ve suresi yok");
    // Gövde bandının dışına taşmaz, yazıya değmez (en yüksek ses, 20 sn)
    ekran::Veri w;
    w.durum = ekran::KONUSUYOR; w.mik = w.ses = 1; w.sohbet = m; w.sohbetN = 2;
    int tasan = 0;
    for (int i = 0; i < 600; i++) {
      w.t = i / 30.0f; w.ses = i % 11 < 6; w.mik = i % 17 < 8;
      ekran::ciz(t.data(), w);
      tasan += farkli(t.data(), 0, 78, 160, 82) + farkli(t.data(), 0, 0, 160, 1);
    }
    CHECK(tasan == 0, "govde bandindan tasti (%d piksel)", tasan);
  }

  printf("== 7) yazı: kullanıcının sözü cevap boyunca kalır, araya giren söz ekranı değiştirmez, uykuda silinir\n");
  {
    std::vector<uint16_t> a(G * Y), b(G * Y);
    ekran::Mesaj m[4] = {{0, "Will it rain tonight"}, {1, "Yes,"}, {0, "hm"}, {1, "x"}};
    ekran::Veri v;
    v.durum = ekran::KONUSUYOR; v.sohbet = m; v.sohbetN = 2;
    oyna(a.data(), v, 3);
    CHECK(farkli(a.data(), 4, 82, 156, 94) > 80, "kullanicinin sozu Nova konusurken gorunmuyor");
    m[1].s = "Yes, after six.";
    oyna(b.data(), v, 1);
    CHECK(ayni(a, b, 82, 94) && !ayni(a, b, 95, 106), "cevap buyurken ust satir kaydi ya da cevap ilerlemedi");
    auto denge = [&](const std::vector<uint16_t> &t, int y0, int y1) {      // sol boşluk - sağ boşluk
      int x0 = G, x1 = -1;
      for (int yy = y0; yy < y1; yy++) for (int x = 0; x < G; x++) if (t[yy * G + x] != t[0]) { if (x < x0) x0 = x; if (x > x1) x1 = x; }
      return x1 < 0 ? 999 : x0 - (G - 1 - x1);
    };
    CHECK(abs(denge(b, 82, 94)) <= 3 && abs(denge(b, 96, 105)) <= 3, "yazi ortali degil (%d, %d)", denge(b, 82, 94), denge(b, 96, 105));
    m[1].s = "Yes, after six. It gets heavier at night";
    oyna(a.data(), v, 3);
    CHECK(farkli(a.data(), 0, 108, 160, 120) > 40 && farkli(a.data(), 0, 120, 160, 128) == 0, "ikinci satir yok ya da alt kenara yapisti");
    m[1].s = "Yes, after six. It gets heavier at night, and tomorrow morning it should be clear again, so take an umbrella.";
    oyna(a.data(), v, 3);
    CHECK(!ayni(a, b, 95, 128), "yeni sayfa gelmedi");
    v.sohbetN = 3; v.novaOnde = true;                      // araya "hm" girdi, Nova sürüyor
    oyna(b.data(), v, 3);
    CHECK(ayni(a, b, 95, 128), "araya giren soz Nova'nin yazisini degistirdi");
    CHECK(!ayni(a, b, 82, 95), "araya giren soz gorunmedi");
    v.novaOnde = false; v.durum = ekran::DINLIYOR;         // söz sırası kullanıcıda
    oyna(a.data(), v, 3);
    CHECK(!ayni(a, b, 95, 106) && say(a, true, 0, 95, 160, 106) > 5, "kullanicinin sirasinda Nova'nin yazisi kaldi");
    v.durum = ekran::UYKU; v.saat = 1; v.bootIpucu = false;
    oyna(a.data(), v, 3);
    CHECK(farkli(a.data(), 0, 93, 110, 128) == 0, "oturum kapaninca son sozler kaldi");
    v.durum = ekran::DINLIYOR; v.sohbetN = 0;              // yeni oturum: eskisinin sözü sönerken bile görünmez
    for (int i = 0; i < 30; i++) {
      oyna(a.data(), v, 1 / 30.0f);
      CHECK(say(a, true, 0, 95, 160, 128) + say(a, false, 0, 95, 160, 128) == 0, "yeni oturumda eski soz gorundu (kare %d)", i);
    }
    ekran::Veri w;                                         // bağlanırken konuşma daveti
    w.durum = ekran::DINLIYOR; w.baglaniyor = true;
    oyna(a.data(), w, 2);
    CHECK(farkli(a.data(), 0, 82, 100, 94) > 60 && farkli(a.data(), 0, 95, 100, 108) > 40, "baglanirken davet yok");
    w.baglaniyor = false;
    oyna(b.data(), w, 2);
    CHECK(farkli(b.data(), 0, 82, 160, 94) == 0, "baglanti kurulunca 'baglaniyor' kaldi");
    // Uzun bakım notunun bütün sayfaları sırayla gösterilir
    w.durum = ekran::ACILIS; w.t = 0;
    w.bildirim = "Safe mode: crashed repeatedly. Upload new firmware or press R. nova.local 192.168.1.23";
    int degisim = 0;
    oyna(a.data(), w, 3);
    for (int i = 0; i < 3; i++) { oyna(b.data(), w, 4); degisim += !ayni(a, b, 95, 128); a = b; }
    CHECK(degisim >= 2, "uzun notun yalniz bir sayfasi gosterildi (%d)", degisim);
  }

  printf("== 8) kişi renkleri: varsayılan çift, panelden gelen renk, siyah ve saat başı sarması\n");
  {
    std::vector<uint16_t> t(G * Y);
    ekran::Mesaj m[2] = {{0, "yarın ne yapıyoruz"}, {1, "Sahile inelim"}};
    ekran::Veri v;
    v.durum = ekran::KONUSUYOR; v.ses = 0.7f; v.sohbet = m; v.sohbetN = 2;
    oyna(t.data(), v, 2);
    int tam = 0;                                           // Nova'nın rengi ekranda olduğu gibi bulunur
    for (uint16_t p : t) tam += p == ekran::rgb(ekran::RENK_NOVA >> 16, (ekran::RENK_NOVA >> 8) & 255, ekran::RENK_NOVA & 255);
    CHECK(tam > 50, "varsayilan Nova rengi ekranda yok (%d)", tam);
    ekran::renkler(0x20D0A0, 0x3050FF);
    oyna(t.data(), v, 0.1f);
    CHECK(say(t, false, 0, 0, 160, 128) == 0, "yeni renkte turuncu piksel var");
    ekran::renkler(0, 0);
    v.durum = ekran::DINLIYOR; v.ses = 0; v.mik = 0.8f;
    oyna(t.data(), v, 2);
    int parlak = 0;
    for (int i = 0; i < 80 * G; i++) parlak += ((t[i] >> 5) & 63) > 12;
    CHECK(parlak > 800, "siyah secilince govde gorunmuyor (%d)", parlak);
    ekran::renkler(ekran::RENK_SEN, ekran::RENK_NOVA);
    v.t = 3599.9f; oyna(t.data(), v, 0.05f);
    v.t = 0; oyna(t.data(), v, 1);                         // v.t saatte bir başa döner
    CHECK(govde(t) > 1500, "saat basinda govde kayboldu");
  }

  printf("== 2.9.38: değişen pikseller az pencerede: hepsi örtülür, satır satır göndermekten ucuz\n");
  {
    std::vector<uint16_t> a(G * Y), panel(G * Y);
    ekran::Mesaj m[2] = {{0, "yarın ne yapıyoruz"}, {1, "Sahile inelim"}};
    ekran::Veri v;
    v.durum = ekran::KONUSUYOR; v.sohbet = m; v.sohbetN = 2;
    ekran::ciz(panel.data(), v);
    long yeniUs = 0, eskiUs = 0, pen = 0, px = 0;
    for (int i = 1; i <= 200; i++) {
      v.t = i * 0.05f; v.ses = 0.5f + 0.5f * sinf(i * 0.7f); v.mik = i > 120 ? 0.6f : 0;
      ekran::ciz(a.data(), v);
      for (int y = 0; y < Y; y++) {                        // 2.9.37: satır başına en az bir pencere
        int s = -1, e = -1;
        for (int x = 0; x < G; x++) if (a[y * G + x] != panel[y * G + x]) { if (s < 0) s = x; e = x; }
        if (s >= 0) eskiUs += 100 + e - s + 1;
      }
      int sonY = -1;
      pencere::topla(a.data(), panel.data(), G, Y, [&](const pencere::Kutu &k) {
        CHECK(k.x0 >= 0 && k.x1 < G && k.x0 <= k.x1 && k.y0 > sonY && k.y1 < Y && k.y0 <= k.y1, "kutu bozuk");
        sonY = k.y1;
        for (int y = k.y0; y <= k.y1; y++) memcpy(&panel[y * G + k.x0], &a[y * G + k.x0], (size_t)(k.x1 - k.x0 + 1) * 2);
        pen++; px += pencere::alan(k); yeniUs += 100 + pencere::alan(k);
      });
      CHECK(panel == a, "kare %d: panel eksik kaldi", i);
      if (fails) break;
    }
    printf("   kare başına %.1f pencere, %ld piksel, ~%.1f ms (satır satır ~%.1f ms)\n", pen / 200.0, px / 200, yeniUs / 200e3, eskiUs / 200e3);
    CHECK(yeniUs * 3 < eskiUs * 2, "pencere toplama kazandirmadi");
  }

  printf("== hızlı gövde (4 px ızgara) başvuru çizimle gözle aynı\n");
  {
    static lav::Govde g; static lav_o::Govde o;
    g.kur(); o.kur();
    g.renkler(0x470061, 0xFF5900); o.renkler(0x470061, 0xFF5900);
    auto saat = [](auto &G) {                        // ekran::ciz gibi: rakamlar geçişten önce hep kurulu
      G.saatBasla();
      for (int k = 0; k < 4; k++) for (int y = 19; y < 45; y++) for (int x = 0; x < 18; x++)
        if (x < 4 || x > 13 || y < 23 || y > 40) G.saatNokta(34 + k * 24 + (k > 1) * 6 + x, y, 15);
      G.saatBitir();
    };
    saat(g); saat(o);
    long solEski = 0, solYeni = 0;                   // gövde sol kenara değince iki çizim de orayı boyar
    static uint16_t h[160 * 128], y[160 * 128];
    const lav::Hal H[] = {lav::H_DINLE, lav::H_KONUS, lav::H_DUSUN, lav::H_UYKU, lav::H_KONUS, lav::H_OTA, lav::H_PIL};
    long boyali = 0, cok = 0; double top = 0; int enKare = 0;
    unsigned toh = 7;
    auto rast = [&]() { toh = toh * 1103515245u + 12345u; return (toh >> 16) & 32767; };
    lav::Hal hal = lav::H_DINLE; int kalan = 0; bool bag = false;
    float a = 0, b = 0, ha = 0, hb = 0;
    for (int i = 0; i < 6000 && fails < 5; i++) {    // rastgele durum, süre ve ses: gövde sol kenara da değer
      if (!kalan--) { hal = H[rast() % 7]; kalan = 5 + rast() % 120; bag = rast() % 5 == 0; }
      if (rast() % 3 == 0) { ha = rast() % 4 ? rast() / 32768.0f : 0; hb = rast() % 4 ? rast() / 32768.0f : 0; }
      a += (ha - a) * .4f; b += (hb - b) * .4f;
      float dt = .03f + rast() % 100 / 1000.0f;
      g.hareket(hal, a, b, bag, i % 101, dt);
      o.hareket((lav_o::Hal)hal, a, b, bag, i % 101, dt);
      bool ge = o.er > 0 && o.er < 1;
      g.alanKur(ge); g.isikKur(); o.alanKur(ge); o.isikKur();
      for (int k = 0; k < 160 * 128; k++) h[k] = y[k] = 0x0821;
      g.boya(h, ge); o.boya(y, ge);
      int kc = 0;
      for (int k = 0; k < 160 * 128; k++) {
        int p = h[k], q = y[k];
        int r = abs((p >> 11) - (q >> 11)) * 8, ye = abs(((p >> 5) & 63) - ((q >> 5) & 63)) * 4, m = abs((p & 31) - (q & 31)) * 8;
        int en = r > ye ? r : ye; if (m > en) en = m;
        if (k >= 160 * 80) CHECK(p == 0x0821, "kare %d: govde bandindan tasti", i);
        if (k % 160 < 2 && k < 160 * 80) { solEski += q != 0x0821; solYeni += p != 0x0821; }
        boyali += q != 0x0821; kc += en > 32; top += (r + ye + m) / 3.0;
      }
      cok += kc; if (kc > enKare) enKare = kc;
    }
    double ort = boyali ? top / boyali : 99, yuzde = boyali ? 100.0 * cok / boyali : 99;
    CHECK(boyali > 6000L * 1000, "govde cizilmedi (%ld)", boyali);
    CHECK(ort < 1.0, "ortalama fark %.2f/255", ort);
    CHECK(yuzde < 0.15, "belirgin farkli piksel %%%.3f", yuzde);
    CHECK(enKare < 90, "bir karede %d belirgin farkli piksel", enKare);
    CHECK(solEski > 200 && solYeni * 2 > solEski, "sol kenar bos: eski %ld, yeni %ld", solEski, solYeni);
    printf("   ortalama fark %.2f/255, >32/255 farklı %%%.3f, karede en çok %d piksel\n", ort, yuzde, enKare);
    printf("   sol kenarda boyalı: eski %ld, yeni %ld\n", solEski, solYeni);
  }

  printf("\nSONUC: %s (%d hata)\n", fails ? "BASARISIZ" : "GECTI", fails);
  return fails ? 1 : 0;
}
