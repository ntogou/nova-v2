// Masaüstü testi: yankı silmenin donanımdan bağımsız parçaları (gecikme bulma, kapı, 24->16 kHz indirici)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "echo_math.h"
#include "resample.h"
#include "seskayit.h"
#include "loudness.h"
#include <algorithm>
#include <vector>

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("  !! BASARISIZ (%s:%d): ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint32_t rs = 12345;
static int16_t rnd(int amp) { rs = rs * 1664525u + 1013904223u; return (int16_t)((int32_t)(rs >> 16) % (2 * amp) - amp); }

int main() {
  printf("== 1) gecikme bulma: beyaz gürültü, yankı 0,3 kat, gecikme farklı değerlerde, ortam gürültüsüyle\n");
  const int DMAX = 4800, W = 16384, N = W + DMAX;
  int16_t *ref = new int16_t[N], *mic = new int16_t[W];
  const int delays[] = {17, 640, 1337, 1500, 4783};
  for (int t = 0; t < 5; t++) {
    int d = delays[t];
    for (int i = 0; i < N; i++) ref[i] = rnd(3000);
    // mic[k] = 0.3 * ref[k + DMAX - d] (+ yansıma) + gürültü
    for (int k = 0; k < W; k++) {
      float e = 0.3f * ref[k + DMAX - d] + (k + DMAX - d - 40 >= 0 ? 0.1f * ref[k + DMAX - d - 40] : 0);
      mic[k] = (int16_t)(e + rnd(300));
    }
    echomath::LagResult r = echomath::findLag(mic, ref, W, DMAX, [] {});
    CHECK(r.lag == d, "gecikme %d bulunamadi: %d (guven %.1f)", d, r.lag, r.quality);
    CHECK(r.quality > 8, "guven dusuk: %.1f", r.quality);
    printf("   gecikme %4d -> %4d, guven %.0f\n", d, r.lag, r.quality);
  }
  printf("== 2) yankı yoksa (yalnızca gürültü) güven düşük\n");
  for (int k = 0; k < W; k++) mic[k] = rnd(300);
  echomath::LagResult r0 = echomath::findLag(mic, ref, W, DMAX, [] {});
  CHECK(r0.quality < 8, "yankisiz kayitta guven yuksek: %.1f", r0.quality);
  printf("   guven %.1f\n", r0.quality);

  printf("== 3) kapı: Nova susarken açık; konuşurken artık yankıda kapalı, kullanıcı sesinde açık, sonra bir süre açık\n");
  echomath::EchoGate g;
  g.set(-30.0f, 8.0f, 8);                       // artık referansın 30 dB altı, pay 8 dB -> eşik ref * 10^(-22/20)
  CHECK(g.decide(10, 50), "Nova susarken kapi kapali");
  CHECK(!g.decide(5000, 5000 * 0.03f), "artik yankida kapi acik");       // -30 dB
  CHECK(!g.decide(5000, 5000 * 0.07f), "esigin altinda acik");           // -23 dB
  CHECK(g.decide(5000, 5000 * 0.2f), "kullanici sesinde kapi kapali");   // -14 dB
  int open = 0;
  for (int i = 0; i < 12; i++) open += g.decide(5000, 100) ? 1 : 0;
  CHECK(open == 8, "acik kalma %d parca (8 olmali)", open);
  CHECK(!g.decide(5000, 160), "taban esigi: Nova cok kisikken artik gecmemeli");

  printf("== 3b) kapı canlı orana uyar: ölçüm -30 dB, konuşmada artık -15 dB (2.8.0 kaydındaki gibi)\n");
  {
    echomath::EchoGate h;
    h.set(-30.0f, 8.0f, 8);
    unsigned sd = 12345;
    auto jit = [&]() { sd = sd * 1103515245u + 12345u; return ((sd >> 16) % 600) / 100.0f - 3.0f; };   // ±3 dB
    int acikIlk = 0, acikSon = 0;
    for (int i = 0; i < 300; i++) {                       // ~10 sn Nova konuşuyor, kullanıcı susuyor
      float ref = 3000 + 2000 * ((i * 7) % 5) / 4.0f;
      float out = ref * powf(10.0f, (-15.0f + jit()) / 20.0f);
      bool o = h.decide(ref, out);
      if (i < 30) acikIlk += o;
      if (i >= 200) acikSon += o;
    }
    printf("   ilk 1 sn açık %d/30, son 3 sn açık %d/100, canlı oran %.1f dB, eşik %.1f dB\n", acikIlk, acikSon, h.liveDb, h.thresholdDb());
    CHECK(acikSon <= 5, "Nova tek basina konusurken kapi hala acik: %d/100", acikSon);
    CHECK(h.liveDb > -19 && h.liveDb < -10, "canli oran %.1f", h.liveDb);
    // kullanıcı Nova'nın üstüne yüksek sesle konuşuyor: çıkış referansın 2 dB altı
    int acik = 0;
    for (int i = 0; i < 60; i++) acik += h.decide(4000, 4000 * 0.8f);   // ~2 sn araya girme
    CHECK(acik == 60, "kullanici sesinde kapi kapali kaldi: %d/60", acik);
    for (int i = 0; i < 9; i++) h.decide(4000, 4000 * 0.18f);   // açık kalma bitsin
    // hece bitti: referans bir anda sıfıra düştü ama odadaki yankı birkaç parça daha geliyor
    int kuyruk = 0;
    float yanki = 4000 * 0.18f;
    for (int i = 0; i < 6; i++, yanki *= 0.6f) kuyruk += h.decide(0, yanki);
    CHECK(kuyruk == 0, "yanki kuyrugu kapidan gecti: %d/6", kuyruk);
    // Nova tamamen sustu (zarf söndü): kapı açık
    for (int i = 0; i < 40; i++) h.decide(0, 20);
    CHECK(h.decide(0, 300), "Nova sustuktan sonra kapi kapali");
    // yeniden kurulumda (aynı ölçüm) canlı oran korunur, ölçüm değişince baştan
    float l = h.liveDb;
    h.set(-30.0f, 8.0f, 8);
    CHECK(h.liveDb == l, "ayni olcumle canli oran sifirlandi");
    h.set(-28.0f, 8.0f, 8);
    CHECK(h.liveDb == -28.0f, "yeni olcumde canli oran baştan baslamadi: %.1f", h.liveDb);
    // Tek parçalık zayıf patlamalı harf ("B", eşiğin +1,5 dB üstü) kapıyı açmaz; ardışık 2 parça açar (2.8.2)
    h.set(-26.0f, 8.0f, 8);                                // eşik -18 dB (ref * 0,126)
    CHECK(!h.decide(4000, 4000 * 0.145f), "tek parcalik patlamali harf kapiyi acti");
    CHECK(!h.decide(4000, 4000 * 0.05f), "sonraki sessiz parca acik");
    CHECK(!h.decide(4000, 4000 * 0.145f), "ikinci tekil parca ilk adimda acti");
    CHECK(h.decide(4000, 4000 * 0.155f), "ardisik ikinci parca kapiyi acmadi");
  }

  printf("== 3e) net söz (2.9.16): Nova tek başına ve sızan yankıda hiç, kullanıcının net sözünde 3. parçada\n");
  {
    echomath::EchoGate h;
    h.set(-30.0f, 8.0f, 8);
    h.netDb = 10.0f; h.netNeed = 3;
    unsigned sd = 4242;
    auto jit = [&]() { sd = sd * 1103515245u + 12345u; return ((sd >> 16) % 600) / 100.0f - 3.0f; };
    for (int i = 0; i < 300; i++) h.decide(4000, 4000 * powf(10.0f, (-15.0f + jit()) / 20.0f));   // öğrenme
    int yanlis = 0;
    for (int i = 0; i < 600; i++) {                      // 20 sn Nova tek başına
      h.decide(4000, 4000 * powf(10.0f, (-15.0f + jit()) / 20.0f));
      yanlis += h.net;
    }
    CHECK(yanlis == 0, "Nova tek basinayken net soz: %d/600", yanlis);
    // sızan yankı eşiğin 5 dB üstünde 6 parça: kapı açılır ama net değil
    float esik = h.thresholdDb();
    bool kapi = false, net = false;
    for (int i = 0; i < 6; i++) { kapi |= h.decide(4000, 4000 * powf(10.0f, (esik + 5.0f) / 20.0f)); net |= h.net; }
    CHECK(kapi && !net, "eşiğin 5 dB üstündeki sızıntı: kapı %d net %d", (int)kapi, (int)net);
    for (int i = 0; i < 20; i++) h.decide(4000, 4000 * powf(10.0f, -15.0f / 20.0f));
    // kullanıcı eşiğin 15 dB üstünde konuşuyor (28 Kasım WAV'ı: yankı silme sonrası -7…-14 dBFS, sızıntı -35…-46)
    esik = h.thresholdDb();
    int ilk = -1;
    for (int i = 0; i < 6; i++) {
      h.decide(4000, 4000 * powf(10.0f, (esik + 15.0f) / 20.0f));
      if (h.net && ilk < 0) ilk = i;
    }
    CHECK(ilk == 2, "net soz %d. parcada (2 olmali)", ilk);
    bool sustu = false;                                  // Nova sustu (zarf sönerken de): net söz aranmaz
    for (int i = 0; i < 30; i++) { h.decide(10, 4000); sustu |= h.net; }
    CHECK(!sustu, "Nova susarken net soz");
  }

  printf("== 3d) kullanıcı eşiğin biraz altında konuşunca eşik tırmanmaz, sonra normal sesle açılır (2.9.0)\n");
  {
    echomath::EchoGate h;
    h.set(-30.0f, 8.0f, 8);
    unsigned sd = 4242;
    auto jit = [&]() { sd = sd * 1103515245u + 12345u; return ((sd >> 16) % 600) / 100.0f - 3.0f; };
    for (int i = 0; i < 300; i++) h.decide(4000, 4000 * powf(10.0f, (-15.0f + jit()) / 20.0f));   // öğrenme
    float esik0 = h.thresholdDb();
    int acik = 0;
    for (int i = 0; i < 94; i++) acik += h.decide(4000, 4000 * powf(10.0f, (esik0 - 2.5f + jit() * 0.3f) / 20.0f));   // ~3 sn kısık söz
    float esik1 = h.thresholdDb();
    printf("   eşik önce %.1f dB, 3 sn kısık sözden sonra %.1f dB (açık %d/94)\n", esik0, esik1, acik);
    CHECK(esik1 - esik0 < 1.5f, "kisik sozde esik tirmandi: %.1f -> %.1f", esik0, esik1);
    int ilk = -1;
    for (int i = 0; i < 6; i++) if (h.decide(4000, 4000 * powf(10.0f, (esik0 + 3.0f) / 20.0f)) && ilk < 0) ilk = i;
    CHECK(ilk >= 0 && ilk <= 1, "normal seste kapi acilmadi (%d)", ilk);
    // Nova tek başına konuşurken kapı yine kapalı kalır
    for (int i = 0; i < 40; i++) h.decide(4000, 4000 * powf(10.0f, -15.0f / 20.0f));
    int yanlis = 0;
    for (int i = 0; i < 300; i++) yanlis += h.decide(4000, 4000 * powf(10.0f, (-15.0f + jit()) / 20.0f));
    CHECK(yanlis <= 6, "Nova tek basina konusurken kapi acik: %d/300", yanlis);
  }

  printf("== 3f) ses açılınca / yer değişince kapı yeniden öğrenir (2.9.41; 28 Aralık kaydı: %%80'den %%100'e, kapı 60 sn açık kaldı)\n");
  for (int kip = 0; kip < 2; kip++) {                       // 0: ses ayarı haber verir, 1: haber yok (raf, pil)
    echomath::EchoGate h;
    h.set(-49.0f, 8.0f, 8);
    unsigned sd = 777;
    auto jit = [&]() { sd = sd * 1103515245u + 12345u; return ((sd >> 16) % 800) / 100.0f - 4.0f; };
    for (int i = 0; i < 900; i++) h.decide(3000, 3000 * powf(10.0f, (-45.0f + jit()) / 20.0f));
    h.liveDb = -45.0f;                                      // en kötü hal: çok aşağıda öğrenilmiş
    if (kip == 0) h.yenidenOgren();
    int acik = 0;
    for (int i = 0; i < 400; i++) { bool o = h.decide(4500, 4500 * powf(10.0f, (-20.0f + jit()) / 20.0f)); if (i >= 200) acik += o; }
    printf("   kip %d: 6 sn sonra açık %d/200, canlı %.1f dB\n", kip, acik, h.liveDb);
    CHECK(acik <= 20, "kip %d: Nova tek basina konusurken kapi hala acik: %d/200", kip, acik);
  }

  printf("== 4) 24 -> 16 kHz indirici: 1 kHz geçer, 10 kHz (16 kHz'te katlanırdı) süzülür, blok sınırında süreklilik\n");
  Downsampler24to16 ds;
  int16_t in[240], out[160];
  double p1 = 0, p10 = 0;
  long n1 = 0;
  float prevPh = 0;
  for (int b = 0; b < 100; b++) {
    for (int i = 0; i < 240; i++) in[i] = (int16_t)(10000 * sinf(2 * 3.14159265f * 1000.0f * (b * 240 + i) / 24000.0f));
    ds.process(in, 240, out);
    if (b > 2) for (int i = 0; i < 160; i++) { p1 += (double)out[i] * out[i]; n1++; }
  }
  float rms1 = sqrtf(p1 / n1);
  CHECK(fabsf(rms1 - 7071) < 150, "1 kHz seviyesi %.0f (7071 olmali)", rms1);
  Downsampler24to16 ds2;
  long n10 = 0;
  for (int b = 0; b < 100; b++) {
    for (int i = 0; i < 240; i++) in[i] = (int16_t)(10000 * sinf(2 * 3.14159265f * 10000.0f * (b * 240 + i) / 24000.0f));
    ds2.process(in, 240, out);
    if (b > 2) for (int i = 0; i < 160; i++) { p10 += (double)out[i] * out[i]; n10++; }
  }
  float db10 = 20 * log10f(sqrtf(p10 / n10) / 7071.0f);
  CHECK(db10 < -50, "10 kHz yeterince suzulmedi: %.1f dB", db10);
  printf("   1 kHz rms %.0f, 10 kHz %.1f dB\n", rms1, db10);
  // Süreklilik: tek seferde 480 ile 2 x 240 aynı sonucu vermeli
  Downsampler24to16 a, b2;
  int16_t big[480], o1[320], o2[320];
  for (int i = 0; i < 480; i++) big[i] = rnd(8000);
  a.process(big, 480, o1);
  b2.process(big, 240, o2);
  b2.process(big + 240, 240, o2 + 160);
  CHECK(!memcmp(o1, o2, sizeof(o1)), "blok bolununce sonuc degisti");
  (void)prevPh;

  printf("== 5) teşhis kaydı (2.9.6): dört iz, halka, donma, WAV başlığı\n");
  {
    seskayit::Halka k;
    static int ayrilan = 0;
    auto al = [](size_t n) -> void * { ayrilan++; return malloc(n); };
    auto birak = [](void *p) { ayrilan--; free(p); };
    CHECK(k.kur(al, birak, 1000) && k.hazir() && ayrilan == 4 && k.ornekSayisi() == 0, "kurulmadi");
    int16_t h[300], r[300], a[300], o[4 * 1200];
    // 7 parça x 300 = 2100 örnek: halka (1000) iki kez döner. Değer = sıra numarası (iz başına farklı).
    uint32_t sira = 0;
    for (int p = 0; p < 7; p++) {
      for (int i = 0; i < 300; i++) { h[i] = (int16_t)(sira + i); r[i] = (int16_t)(-(int)(sira + i)); a[i] = (int16_t)((sira + i) / 2); }
      k.yaz(h, r, a, (p % 2) == 0, 300);        // kapı: çift parçalar açık
      sira += 300;
    }
    CHECK(k.ornekSayisi() == 1000, "ornek %u", (unsigned)k.ornekSayisi());
    CHECK(k.oku(seskayit::HAM, 0, o, 1000, 1.0f) == 1000, "okunamadi");
    bool sirali = true;
    for (int i = 0; i < 1000; i++) if (o[i] != (int16_t)(1100 + i)) { sirali = false; break; }
    CHECK(sirali, "en eskiden sirali degil: ilk %d (1100 olmali)", o[0]);
    // model izi: örnek 1100..1199 parça 3'te (kapalı) -> 0; 1200..1499 parça 4 (açık) -> aec değeri
    k.oku(seskayit::MODEL, 0, o, 1000, 1.0f);
    CHECK(o[0] == 0 && o[99] == 0 && o[100] == (int16_t)(1200 / 2) && o[399] == (int16_t)(1499 / 2) && o[400] == 0,
          "model izi kapiya uymuyor: %d %d %d %d %d", o[0], o[99], o[100], o[399], o[400]);
    // dört kanal yan yana, kazanç ref'e uygulanmaz, kırpılır
    CHECK(k.oku(-1, 999, o, 10, 2.0f) == 1, "son ornek: tek ornek kalmaliydi");
    CHECK(o[0] == (int16_t)(2099 * 2) && o[1] == (int16_t)(-2099) && o[2] == (int16_t)(2099 / 2 * 2) && o[3] == o[2],
          "karisik: %d %d %d %d", o[0], o[1], o[2], o[3]);
    int16_t yuksek[1] = {30000}, z[1] = {0};
    k.yaz(yuksek, z, yuksek, true, 1);
    k.oku(-1, 999, o, 1, 2.0f);
    CHECK(o[0] == 32767 && o[2] == 32767, "kirpilmadi: %d %d", o[0], o[2]);
    // donukken yazılmaz
    k.donuk = true;
    uint32_t y0 = k.yazilan;
    k.yaz(h, r, a, true, 300);
    CHECK(k.yazilan == y0, "donukken yazildi");
    k.donuk = false;
    // sayaç taşmaya yaklaşınca yer korunur
    k.yazilan = 0x80000000u + 37;
    uint32_t eskiYer = k.yazilan % k.kap;
    for (int i = 0; i < 300; i++) h[i] = 7;
    k.yaz(h, r, a, true, 300);
    CHECK(k.yazilan < 0x80000000u && (k.yazilan - 300) % k.kap == eskiYer && k.ornekSayisi() == 1000, "tasma: yer kaydi");
    k.oku(seskayit::HAM, 700, o, 300, 1.0f);
    CHECK(o[0] == 7 && o[299] == 7, "tasmadan sonra son ornekler yanlis");
    // WAV başlığı
    uint8_t w[44];
    seskayit::wavBaslik(w, 1000, 4, 16000);
    CHECK(!memcmp(w, "RIFF", 4) && !memcmp(w + 8, "WAVEfmt ", 8) && !memcmp(w + 36, "data", 4), "wav imzalar");
    CHECK(w[22] == 4 && (w[24] | w[25] << 8 | w[26] << 16) == 16000 && w[34] == 16 && w[32] == 8, "wav bicim");
    CHECK((uint32_t)(w[40] | w[41] << 8 | w[42] << 16 | w[43] << 24) == 8000 &&
          (uint32_t)(w[4] | w[5] << 8 | w[6] << 16 | w[7] << 24) == 8036, "wav uzunluk");
    CHECK(seskayit::izCoz("model") == 3 && seskayit::izCoz("") == 3 && seskayit::izCoz("ham") == 0 && seskayit::izCoz("ref") == 1 &&
          seskayit::izCoz("aec") == 2 && seskayit::izCoz("hepsi") == -1 && seskayit::izCoz("x") == -2, "iz adlari");
    k.sok(birak);
    CHECK(!k.hazir() && ayrilan == 0 && k.ornekSayisi() == 0 && k.oku(0, 0, o, 1, 1.0f) == 0, "birakilmadi");
    // ayırma yarıda başarısızsa hepsi bırakılır
    static int kalan = 2;
    auto azAl = [](size_t n) -> void * { if (kalan-- <= 0) return nullptr; ayrilan++; return malloc(n); };
    CHECK(!k.kur(azAl, birak, 1000) && !k.hazir() && ayrilan == 0, "yarim ayirma birakilmadi");
  }

  printf("== 6) referans hizası (2.9.12): titreşimde sabit, gerçek atlamada yeni değer\n");
  {
    echomath::RefHiza h;
    CHECK(!h.besle(100, false) && h.deger == 100 && !h.oturdu, "oturmadan once ortancayi izlemeli");
    CHECK(!h.besle(103, false) && h.deger == 103, "oturmadan once ortancayi izlemeli (2)");
    CHECK(!h.besle(101, true) && h.deger == 101 && h.oturdu, "gecmis dolunca oturmali");
    // görev gecikmesi titreşimi: ±16 örnek içinde, 2000 ölçüm
    int32_t enCok = 0;
    for (int i = 0; i < 2000; i++) {
      int32_t j = rnd(17);                       // -17..16
      if (j < -16) j = -16;
      if (j > enCok) enCok = j;
      if (-j > enCok) enCok = -j;
      CHECK(!h.besle(101 + j, true), "titresimde deger degismemeli (%d)", (int)j);
    }
    CHECK(h.deger == 101 && h.atlama == 0, "titresimden sonra 101 kalmali: %ld, atlama %u", (long)h.deger, (unsigned)h.atlama);
    int32_t sp = h.sapmaAl();
    CHECK(sp == enCok && h.sapmaAl() == 0, "sapma %ld, beklenen %ld; okununca sifirlanmali", (long)sp, (long)enCok);
    // tek tük büyük sapmalar (ardışık değil): değişmez
    for (int i = 0; i < 200; i++) CHECK(!h.besle(i % 3 == 0 ? 101 + 40 : 101 + 2, true), "tek sapmada degismemeli");
    CHECK(h.deger == 101 && h.atlama == 0, "tek sapmalardan sonra 101 kalmali");
    // 2.9.21: işlemci yükü altında ortanca uzun süre 30-60 örnek kayıyor (29 Kasım 02:11, WebRTC): değişmez
    for (int i = 0; i < 400; i++) CHECK(!h.besle(101 + ((i / 15) & 1 ? 47 : -30) + rnd(5), true), "yuk titresiminde degismemeli");
    CHECK(h.deger == 101 && h.atlama == 0, "yuk titresiminden sonra 101 kalmali: %ld", (long)h.deger);
    // gerçek atlama: 160 örnek (10 ms boşalma); 9 ölçüm yetmez, 10. ölçümde geçer
    for (int i = 0; i < 9; i++) CHECK(!h.besle(261 + (i & 1), true), "9 olcumde gecmemeli");
    CHECK(h.deger == 101, "9 olcumde degismemeli");
    CHECK(h.besle(261, true) && h.deger == 261 && h.atlama == 1, "10. olcumde 261'e gecmeli: %ld", (long)h.deger);
    for (int i = 0; i < 100; i++) CHECK(!h.besle(261 + rnd(10), true), "yeni degerde titresim");
    CHECK(h.deger == 261 && h.atlama == 1, "yeni degerde kalmali");
    // aşağı yönde atlama da (bir blok)
    for (int i = 0; i < 10; i++) h.besle(101, true);
    CHECK(h.deger == 101 && h.atlama == 2, "asagi atlama: %ld", (long)h.deger);
    // sıfırlama (mikrofon saati yeniden kuruldu): geçmiş dolana kadar yine izler
    h.sifirla();
    CHECK(!h.besle(5000, false) && h.deger == 5000 && !h.oturdu, "sifirlaninca izlemeli");
    CHECK(!h.besle(5003, true) && h.deger == 5003 && h.oturdu && h.atlama == 2, "sifirlamadan sonra oturma atlama sayilmaz");
  }

  printf("== 7) 1 kHz alçak geçiren (bant ölçümü)\n");
  {
    const int NB = 16000;
    int16_t *x = new int16_t[NB];
    struct { float hz, lo, hi; } d[] = {{200, 0.95f, 1.01f}, {1000, 0.40f, 0.60f}, {4000, 0.0f, 0.01f}, {7000, 0.0f, 0.002f}};
    for (auto &t : d) {
      for (int i = 0; i < NB; i++) x[i] = (int16_t)lroundf(10000.0f * sinf(2 * (float)M_PI * t.hz * i / 16000.0f));
      echomath::AltBant b;
      double hep, lo = 0, all = 0;
      for (int k = 0; k < NB; k += 512) {
        int n = NB - k < 512 ? NB - k : 512;
        double l = b.enerji(x + k, n, hep);
        if (k >= 2048) { lo += l; all += hep; }   // süzgecin oturması için ilk 128 ms atlanır
      }
      float oran = (float)(lo / all);
      CHECK(oran >= t.lo && oran <= t.hi, "%.0f Hz: alt bant orani %.4f (beklenen %.3f-%.3f)", t.hz, oran, t.lo, t.hi);
    }
    // parçalara bölmek tek seferde işlemekle aynı sonucu verir (süzgeç durumu sürer)
    for (int i = 0; i < NB; i++) x[i] = rnd(8000);
    echomath::AltBant b1, b2;
    double h1, h2, l1 = b1.enerji(x, NB, h1), l2 = 0, a2 = 0;
    for (int k = 0; k < NB; k += 500) { int n = NB - k < 500 ? NB - k : 500; l2 += b2.enerji(x + k, n, h2); a2 += h2; }
    CHECK(fabs(l1 - l2) <= 1e-6 * l1 && fabs(h1 - a2) <= 1e-9 * h1, "parcali islem farkli: %.6g / %.6g", l1, l2);
    delete[] x;
  }

  printf("== 8) hızlı kesme sayacı (2.9.28): Nova'nın kelime arası boşlukları sözü bölmez, \"hı hı\" 550 ms'ye varmaz\n");
  {
    // Parça 32 ms. Nova'nın referansı 4000, her 6. parça kelime arası (20 < farMin). Yankı -30 dB (eşiğin altı).
    // Kullanıcı eşiğin 18 dB üstünde, her 5. parçası sessiz harf (eşiğin 2 dB üstü).
    const uint32_t P = 32;
    auto kur = [](echomath::EchoGate &g, echomath::NetSozSayac &c) {
      g = echomath::EchoGate();
      g.set(-30.0f, 8.0f, 8);
      g.netDb = 10.0f;
      g.netNeed = 3;
      c = echomath::NetSozSayac();
      c.devamDb = 5.0f;
    };
    auto ref = [](int i) { return i % 6 == 5 ? 20.0f : 4000.0f; };
    // tek parça: kullanıcı sesi (dB, eşiğe göre; -99 = yok), yankı + kullanıcı
    auto parca = [&](echomath::EchoGate &g, echomath::NetSozSayac &c, int i, float kulDb, float &esikSon) {
      float r = ref(i);
      float yanki = r * 0.0316f;
      float esikTahmin = g.esik > 0 ? g.esik : 300.0f;
      float kul = kulDb > -90 ? esikTahmin * powf(10.0f, kulDb / 20.0f) : 0.0f;
      float out = sqrtf(yanki * yanki + kul * kul);
      g.decide(r, out);
      esikSon = g.esik;
      return c.adim(g.refEnv > g.farMin, g.net, g.netRun, out, g.esik, P);
    };
    echomath::EchoGate g;
    echomath::NetSozSayac c;
    float e = 0;
    // a) 1 sn gerçek söz (Nova konuşurken): 550'yi geçmeli
    kur(g, c);
    int i = 0;
    for (; i < 90; i++) parca(g, c, i, -99, e);                     // ~3 sn yalnızca Nova
    CHECK(c.sozMs == 0, "yalnizca yankida sayac %u", c.sozMs);
    uint32_t enCok = 0, gecti = 0;
    for (int k = 0; k < 32; k++, i++) {                              // ~1 sn söz
      uint32_t v = parca(g, c, i, k % 5 == 4 ? 2.0f : 18.0f, e);
      if (v > enCok) enCok = v;
      if (!gecti && v >= 550) gecti = (uint32_t)(k + 1) * P;
    }
    CHECK(enCok >= 550, "1 sn sozde sayac en cok %u ms (550 olmali)", enCok);
    CHECK(gecti && gecti <= 800, "550'ye %u ms'de vardi", gecti);
    printf("   1 sn söz: sayaç en çok %u ms, 550'ye %u ms'de vardı\n", enCok, gecti);
    // b) yalnızca yankı 2 sn: sıfıra döner, artmaz
    for (int k = 0; k < 64; k++, i++) parca(g, c, i, -99, e);
    CHECK(c.sozMs == 0, "sozden sonra yankida sayac sifirlanmadi: %u", c.sozMs);
    // c) "hı hı": 320 ms
    enCok = 0;
    for (int k = 0; k < 10; k++, i++) { uint32_t v = parca(g, c, i, 18.0f, e); if (v > enCok) enCok = v; }
    for (int k = 0; k < 20; k++, i++) { uint32_t v = parca(g, c, i, -99, e); if (v > enCok) enCok = v; }
    CHECK(enCok > 0 && enCok < 550, "hi hi (320 ms) sayac %u", enCok);
    printf("   \"hı hı\" 320 ms: sayaç en çok %u ms\n", enCok);
    // d) iki "hı" (256 ms + 160 ms boşluk + 256 ms): boşluk sayılmaz, 550'ye varmaz
    enCok = 0;
    for (int k = 0; k < 8; k++, i++) { uint32_t v = parca(g, c, i, 18.0f, e); if (v > enCok) enCok = v; }
    for (int k = 0; k < 5; k++, i++) { uint32_t v = parca(g, c, i, -99, e); if (v > enCok) enCok = v; }
    for (int k = 0; k < 8; k++, i++) { uint32_t v = parca(g, c, i, 18.0f, e); if (v > enCok) enCok = v; }
    for (int k = 0; k < 20; k++, i++) parca(g, c, i, -99, e);
    CHECK(enCok > 256 && enCok < 550, "iki hi sayac %u (256-550 olmali)", enCok);
    printf("   iki \"hı\" (boşluk 160 ms): sayaç en çok %u ms\n", enCok);
    // e) "hı" sonrası sızan yankı: eşiğin 3 dB üstü her 3. parçada, eşiğin 7 dB üstü her 9. parçada (288 ms arayla)
    enCok = 0;
    for (int k = 0; k < 8; k++, i++) parca(g, c, i, 18.0f, e);
    for (int k = 0; k < 90; k++, i++) {
      uint32_t v = parca(g, c, i, k % 9 == 8 ? 7.0f : (k % 3 == 2 ? 3.0f : -99), e);
      if (v > enCok) enCok = v;
    }
    CHECK(enCok < 550, "sizan yanki sayaci %u ms'ye tasidi", enCok);
    printf("   \"hı\" + 3 sn sızan yankı: sayaç en çok %u ms\n", enCok);
    // f) Nova gerçekten susunca (referans 0, zarf söner) sayaç sıfır
    for (int k = 0; k < 5; k++, i++) parca(g, c, i, 18.0f, e);
    for (int k = 0; k < 40; k++) { g.decide(0, 0); c.adim(g.refEnv > g.farMin, g.net, g.netRun, 0, g.esik, P); }
    CHECK(c.sozMs == 0, "Nova sustuktan sonra sayac %u", c.sozMs);
    CHECK(e > 0, "esik hic yazilmadi");
  }

  printf("== 9) hoparlör tavanı (2.9.41): %%100'de tepe %%80'inkini geçmez, gürlük kaybı küçük\n");
  {
    auto cal = [](float vol, float outMax, float genlik, float &tepe) {
      Loudness l;
      l.setup(24000.0f, 150.0f, 14.0f, 0.7079f, 3.0f, 100.0f);
      l.setVolume(vol);
      l.setOutMax(outMax);
      double e = 0; tepe = 0;
      for (int i = 0; i < 48000; i++) {                       // konuşmaya benzer: 180 Hz'in katları, hece zarfı
        float t = i / 24000.0f, s = 0;
        for (int k = 1; k <= 12; k++) s += sinf(2 * (float)M_PI * 180.0f * k * t) / k;
        int16_t x = (int16_t)(genlik * s * (0.55f - 0.45f * cosf(2 * (float)M_PI * 4.0f * t))), y;
        l.process(&x, &y, 1);
        if (i < 2400) continue;
        if (abs(y) > tepe) tepe = abs(y);
        e += (double)y * y;
      }
      return (float)(10 * log10(e / 45600));
    };
    float t100, t100k, t80, t80k, tk0, tk1;
    float r100 = cal(1.0f, 1.0f, 6000, t100), r100k = cal(1.0f, 0.45f, 6000, t100k);
    float r80 = cal(0.64f, 1.0f, 6000, t80), r80k = cal(0.64f, 0.45f, 6000, t80k);
    float k0 = cal(1.0f, 1.0f, 300, tk0), k1 = cal(1.0f, 0.45f, 300, tk1);
    printf("   %%100: tepe %.0f -> %.0f, ortalama %+.1f dB | %%80: tepe %.0f -> %.0f, ortalama %+.1f dB\n", t100, t100k, r100k - r100, t80, t80k, r80k - r80);
    CHECK(t100 > 20000, "deney sinyali tavana varmiyor: %.0f", t100);
    CHECK(t100k <= 0.451f * 32767, "%%100 tepe %.0f", t100k);
    CHECK(r100k - r100 > -2.0f, "gurluk kaybi %.1f dB", r100k - r100);
    CHECK(r80k - r80 > -0.4f, "%%80'de ses degisti: %.1f dB", r80k - r80);
    CHECK(k0 == k1 && tk0 == tk1, "kisik ses degisti");
  }

  printf("== 10) 'a' ölçümünün ses kademeleri (2.9.41)\n");
  {
    using echomath::SesKademe;
    const SesKademe bozuk[4] = {{60, true, -18, 22, 12}, {80, true, -14, 24, 13}, {90, true, -12, 21, 9.5f}, {100, true, -10, 15, 4}};
    CHECK(echomath::temizSes(bozuk, 4) == 90, "bozulan ses: %d", echomath::temizSes(bozuk, 4));
    const SesKademe duz[4] = {{60, true, -18, 17, 9}, {80, true, -14, 21, 12}, {90, true, -12, 22, 13}, {100, true, -10, 22, 12}};
    CHECK(echomath::temizSes(duz, 4) == 100, "bozulmayan ses: %d", echomath::temizSes(duz, 4));
    const SesKademe tiz[4] = {{60, true, -18, 22, 13}, {80, true, -14, 22, 6}, {90, true, -12, 22, 13}, {100, true, -10, 22, 13}};
    CHECK(echomath::temizSes(tiz, 4) == 60, "yalniz 1 kHz ustu bozuldu, sonrasi sayilmaz: %d", echomath::temizSes(tiz, 4));
    const SesKademe eksik[4] = {{60, true, -18, 22, 13}, {80, false, -14, 22, 13}, {90, true, -12, 22, 13}, {100, true, -10, 22, 13}};
    CHECK(echomath::temizSes(eksik, 4) == 60, "olculmeyen kademe gecildi");
    // Deneme sesi GPT-Live'ın seviyesinde ve konuşmaya benzer: enerjisinin çoğu 1 kHz altında, tepesi ortalamanın çok üstünde
    echomath::DenemeSesi d;
    std::vector<int16_t> s(24000 * 3);
    double e = 0, ust = 0; int tepe = 0; float lp = 0;
    for (auto &v : s) { v = d.sonraki(); e += (double)v * v; tepe = std::max(tepe, abs(v)); lp += 0.23f * (v - lp); ust += (v - lp) * (double)(v - lp); }
    float ort = 10 * log10(e / s.size() / (32768.0 * 32768.0)), tp = 20 * log10(tepe / 32768.0);
    printf("   ortalama %.1f dBFS, tepe %.1f dBFS, tiz payı %.0f%%\n", ort, tp, 100 * ust / e);
    CHECK(ort > -28 && ort < -21, "deneme sesinin ortalamasi %.1f dBFS", ort);
    CHECK(tp < -2 && tp - ort > 12, "deneme sesinin tepesi %.1f dBFS", tp);
    CHECK(ust / e > 0.05 && ust / e < 0.6, "tiz payi %.2f", ust / e);
  }

  printf("\nSONUC: %s (%d hata)\n", fails ? "BASARISIZ" : "GECTI", fails);
  return fails ? 1 : 0;
}
