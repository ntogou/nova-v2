// Masaüstü testi (2.9.34, EES475): G.711 µ-law kodlayıcı/çözücü, 16 -> 8 kHz süzgeç, 8 -> 24 kHz çevirici ve
// GPT-Live'ın audio/pcmu yolu (gptlive.cpp).
//
//   ./t_g711 [doğrulama klasörü]
// Klasör verilirse içindeki başvuru vektörleriyle (*_8k.pcm, *_ref.ulaw, *_dec.pcm) bayt bayt karşılaştırılır.
#include "g711.h"
#include "gptlive.h"
#include "proto.h"
#include <stdio.h>
#include <string>
#include <vector>
#include <math.h>
#include <filesystem>
#include <time.h>

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("  !! BASARISIZ (%s:%d): ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static std::vector<uint8_t> oku(const std::string &yol) {
  std::vector<uint8_t> v;
  FILE *f = fopen(yol.c_str(), "rb");
  if (!f) return v;
  uint8_t b[4096];
  size_t n;
  while ((n = fread(b, 1, sizeof(b), f)) > 0) v.insert(v.end(), b, b + n);
  fclose(f);
  return v;
}

// Klasörde adı verilen ekle biten ilk dosya
static std::string bul(const std::string &k, const std::string &ek) {
  for (auto &d : std::filesystem::directory_iterator(k)) {
    std::string a = d.path().filename().string();
    if (a.size() >= ek.size() && !a.compare(a.size() - ek.size(), ek.size(), ek)) return d.path().string();
  }
  return "";
}

static float rms(const int16_t *x, size_t n) {
  double s = 0;
  for (size_t i = 0; i < n; i++) s += (double)x[i] * x[i];
  return n ? (float)sqrt(s / n) : 0;
}

// Bir sinüsün süzgeçten geçtikten sonraki seviyesi (dB, girişe göre). Geçici kısım atılır.
static float decimDb(float hz) {
  Decimator16to8 d;
  const size_t N = 1280 * 8;
  std::vector<int16_t> in(N), out(N / 2);
  for (size_t i = 0; i < N; i++) in[i] = (int16_t)lrintf(10000.0f * sinf(2 * 3.14159265f * hz * i / 16000.0f));
  for (size_t o = 0; o < N; o += 1280) d.process(&in[o], 1280, &out[o / 2]);
  return 20.0f * log10f((rms(&out[N / 4], N / 4) + 1e-3f) / rms(&in[N / 2], N / 2));
}

static float up8Db(float hz) {
  Upsampler8to24 u;
  const size_t N = 640 * 8;
  std::vector<int16_t> in(N), out(N * 3);
  for (size_t i = 0; i < N; i++) in[i] = (int16_t)lrintf(10000.0f * sinf(2 * 3.14159265f * hz * i / 8000.0f));
  for (size_t o = 0; o < N; o += 640) u.process(&in[o], 640, &out[o * 3]);
  return 20.0f * log10f((rms(&out[N * 3 / 2], N * 3 / 2) + 1e-3f) / rms(&in[N / 2], N / 2));
}

struct Sink : ModelSink {
  std::vector<int16_t> ses;
  std::vector<size_t> parcalar;
  void onSetupComplete() override {}
  void onAudio(const uint8_t *pcm, size_t bytes) override {
    parcalar.push_back(bytes);
    const int16_t *s = (const int16_t *)pcm;
    ses.insert(ses.end(), s, s + bytes / 2);
  }
  void onText(bool, const char *) override {}
  void onGenerationComplete() override {}
  void onTurnComplete() override {}
  void onInterrupted() override {}
  void onVoiceActivity(bool, int32_t) override {}
  void onGoAway(int) override {}
  void onResume(const char *, bool) override {}
  void onUsage(long) override {}
  void onError(const char *) override {}
  void onOther(const char *, const char *, size_t) override {}
};

int main(int argc, char **argv) {
  printf("Test 1: G.711 tablo ve kodlayıcı (ITU-T sınır değerleri)\n");
  CHECK(g711::kodla(0) == 0xFF, "0 -> %02X", g711::kodla(0));
  CHECK(g711::kodla(-1) == 0x7F, "-1 -> %02X", g711::kodla(-1));
  CHECK(g711::kodla(32767) == 0x80, "32767 -> %02X", g711::kodla(32767));
  CHECK(g711::kodla(-32768) == 0x00, "-32768 -> %02X", g711::kodla(-32768));
  CHECK(g711::coz(0xFF) == 0 && g711::coz(0x7F) == 0, "sifir kodlari");
  CHECK(g711::coz(0x80) == 32124 && g711::coz(0x00) == -32124, "uclar: %d %d", g711::coz(0x80), g711::coz(0x00));
  int tekrar = 0;
  for (int i = 0; i < 256; i++) if (g711::kodla(g711::coz((uint8_t)i)) == (uint8_t)i) tekrar++;
  CHECK(tekrar >= 255, "coz->kodla geri donusu %d/256", tekrar);   // 0x7F (-0) 0xFF'e döner

  if (argc > 1) {
    std::string k = argv[1];
    printf("Test 2: başvuru vektörleri (%s)\n", k.c_str());
    std::vector<uint8_t> pcm = oku(bul(k, "_8k.pcm")), ref = oku(bul(k, "_ref.ulaw")), refDec = oku(bul(k, "_dec.pcm"));
    CHECK(pcm.size() == 82560 && ref.size() == 41280 && refDec.size() == 82560, "dosya boylari %zu %zu %zu", pcm.size(),
          ref.size(), refDec.size());
    size_t n = pcm.size() / 2;
    std::vector<uint8_t> u(n);
    std::vector<int16_t> dc(n);
    for (size_t i = 0; i < n; i++) {
      int16_t x = (int16_t)(pcm[2 * i] | (pcm[2 * i + 1] << 8));
      u[i] = g711::kodla(x);
      dc[i] = g711::coz(u[i]);
    }
    size_t esit = 0, esitDec = 0;
    for (size_t i = 0; i < n && i < ref.size(); i++) if (u[i] == ref[i]) esit++;
    for (size_t i = 0; i < n && 2 * i + 1 < refDec.size(); i++)
      if (dc[i] == (int16_t)(refDec[2 * i] | (refDec[2 * i + 1] << 8))) esitDec++;
    printf("  kodlayıcı: %zu / %zu bayt aynı, çözücü: %zu / %zu örnek aynı\n", esit, ref.size(), esitDec, refDec.size() / 2);
    CHECK(esit == ref.size() && n == ref.size(), "kodlayici basvuruyla ayni degil");
    CHECK(esitDec == refDec.size() / 2, "cozucu basvuruyla ayni degil");
    FILE *f = fopen("t_g711_cikti.ulaw", "wb");
    if (f) { fwrite(u.data(), 1, u.size(), f); fclose(f); }
    f = fopen("t_g711_cikti_dec.pcm", "wb");
    if (f) { fwrite(dc.data(), 2, dc.size(), f); fclose(f); }
  } else {
    printf("Test 2: atlandı (doğrulama klasörü verilmedi)\n");
  }

  printf("Test 3: 16 -> 8 kHz kenar yumuşatma süzgeci\n");
  float g300 = decimDb(300), g1k = decimDb(1000), g3k = decimDb(3000), g35 = decimDb(3500), g45 = decimDb(4500),
        g5k = decimDb(5000), g6k = decimDb(6000), g7k = decimDb(7000);
  printf("  300 Hz %.2f dB, 1 kHz %.2f, 3 kHz %.2f, 3,5 kHz %.1f, 4,5 kHz %.1f, 5 kHz %.1f, 6 kHz %.1f, 7 kHz %.1f\n", g300, g1k,
         g3k, g35, g45, g5k, g6k, g7k);
  CHECK(fabsf(g300) < 0.1f && fabsf(g1k) < 0.1f, "gecis bandi duz degil");
  CHECK(g3k > -1.5f, "3 kHz fazla kisiliyor: %.2f dB", g3k);
  CHECK(g35 < -4.0f && g35 > -8.0f, "3,5 kHz -6 dB civarinda olmali: %.1f", g35);
  CHECK(g45 < -50.0f && g5k < -50.0f && g6k < -50.0f && g7k < -50.0f, "katlanan bant yeterince bastirilmiyor");

  printf("Test 4: 8 -> 24 kHz çevirici\n");
  float u300 = up8Db(300), u1k = up8Db(1000), u3k = up8Db(3000);
  printf("  300 Hz %.2f dB, 1 kHz %.2f, 3 kHz %.2f\n", u300, u1k, u3k);
  CHECK(fabsf(u300) < 0.2f && fabsf(u1k) < 0.2f && u3k > -2.0f, "cevirici gecis bandi");
  {
    // Görüntü (imge) bastırma: 1 kHz giriş -> çıkışta 7 kHz ve 9 kHz (8 kHz'in yansıması) olmamalı
    Upsampler8to24 u;
    const size_t N = 8000;
    std::vector<int16_t> in(N), out(3 * N);
    for (size_t i = 0; i < N; i++) in[i] = (int16_t)lrintf(10000.0f * sinf(2 * 3.14159265f * 1000.0f * i / 8000.0f));
    u.process(in.data(), N, out.data());
    double re = 0, im = 0;
    for (size_t i = 3000; i < 3 * N; i++) {
      double w = 2 * 3.14159265358979 * 7000.0 * i / 24000.0;
      re += out[i] * cos(w);
      im += out[i] * sin(w);
    }
    double a7 = 2 * sqrt(re * re + im * im) / (3 * N - 3000);
    printf("  1 kHz girişte 7 kHz imgesi: %.1f dB\n", 20 * log10(a7 / 10000.0 + 1e-9));
    CHECK(a7 / 10000.0 < 0.003, "7 kHz imgesi bastirilmiyor");
  }

  printf("Test 5: GPT-Live audio/pcmu yolu (kurulum, giden, gelen)\n");
  {
    static char out[64 * 1024];
    gptlive::setBicim(gptlive::BICIM_G711);
    CHECK(gptlive::bicimNo() == gptlive::BICIM_G711, "bicim secilmedi");
    CHECK(gptlive::etkinBicim() != gptlive::BICIM_G711, "bicim reset'ten once gecerli olmamali");
    gptlive::reset();
    CHECK(gptlive::etkinHiz() == 8000, "hiz %d", gptlive::etkinHiz());
    ModelConfig c;
    c.model = "gpt-live-1.1";
    c.systemText = "deneme";
    size_t n = gptlive::buildSetup(out, sizeof(out), c);
    std::string s(out, n);
    CHECK(s.find("\"audio/pcmu\"") != std::string::npos && s.find("\"rate\"") == std::string::npos, "kurulum: %s", s.c_str());
    // Giden: 1 kHz sinüs, 80 ms (1280 örnek, 16 kHz) -> 640 µ-law bayt -> 856 base64 karakter
    int16_t mic[1280];
    for (int i = 0; i < 1280; i++) mic[i] = (int16_t)lrintf(8000.0f * sinf(2 * 3.14159265f * 1000.0f * i / 16000.0f));
    n = gptlive::buildAudio(out, sizeof(out), mic, 1280);
    s.assign(out, n);
    size_t a = s.find("\"audio\":\"") + 9, e = s.find('"', a);
    CHECK(s.find("session.input_audio.append") != std::string::npos && e - a == 856, "giden mesaj: %zu karakter", e - a);
    // Gelen: aynı mesajın sesini output_audio.delta olarak çöz (yankı: µ-law -> 8 kHz -> 24 kHz)
    std::string m = "{\"type\":\"session.output_audio.delta\",\"delta\":\"" + s.substr(a, e - a) + "\"}";
    Sink sk;
    gptlive::handle(m.c_str(), m.size(), sk);
    CHECK(sk.ses.size() == 640 * 3, "gelen ornek %zu (beklenen 1920)", sk.ses.size());
    bool esit = true;
    for (size_t i = 1; i < sk.parcalar.size(); i++) if (sk.parcalar[i] != sk.parcalar[0]) esit = false;
    CHECK(esit, "parcalar esit boyda degil");
    float r = rms(&sk.ses[960], 960);
    printf("  giden 640 B -> 856 karakter; gelen 1920 örnek (24 kHz), %zu parça, seviye %.0f (giriş %.0f)\n", sk.parcalar.size(),
           r, 8000.0f / sqrtf(2.0f));
    CHECK(fabsf(20 * log10f(r / (8000.0f / sqrtf(2.0f)))) < 1.0f, "seviye degisti");
    // 100 ms'lik (800 µ-law) sunucu parçası: tek parça mı, eşit iki parça mı
    std::string b64;
    {
      static const char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
      std::vector<uint8_t> u(800, 0xFF);
      for (size_t i = 0; i < u.size(); i += 3) {
        uint32_t v = (u[i] << 16) | (u[i + 1] << 8) | (i + 2 < u.size() ? u[i + 2] : 0);
        b64 += T[(v >> 18) & 63];
        b64 += T[(v >> 12) & 63];
        b64 += i + 1 < u.size() ? T[(v >> 6) & 63] : '=';
        b64 += i + 2 < u.size() ? T[v & 63] : '=';
      }
    }
    Sink sk2;
    m = "{\"type\":\"session.output_audio.delta\",\"delta\":\"" + b64 + "\"}";
    gptlive::handle(m.c_str(), m.size(), sk2);
    CHECK(sk2.ses.size() == 2400, "100 ms -> %zu ornek", sk2.ses.size());
    CHECK(sk2.parcalar.size() == 2 && sk2.parcalar[0] == sk2.parcalar[1], "100 ms parcalari: %zu", sk2.parcalar.size());
    // Geri basınç katsayısı
    const Provider *P = gptlive::provider();
    CHECK(P->rxKat2 && P->rxKat2() == 12, "rxKat2 %d", P->rxKat2 ? P->rxKat2() : -1);
    // Biçime dönüş
    gptlive::setBicim(gptlive::BICIM_PCM16);
    gptlive::reset();
    n = gptlive::buildSetup(out, sizeof(out), c);
    s.assign(out, n);
    CHECK(s.find("\"rate\":16000") != std::string::npos && P->rxKat2() == 3, "pcm16 kurulumu");
    gptlive::setBicim(gptlive::BICIM_PCM24);
    gptlive::reset();
    n = gptlive::buildSetup(out, sizeof(out), c);
    s.assign(out, n);
    CHECK(s.find("\"rate\":24000") != std::string::npos && P->rxKat2() == 2, "pcm24 kurulumu");
    P->setLowRate(true);
    CHECK(P->lowRate() && P->rxKat2() == 3, "kotu ag kipi pcm24'te 16 kHz");
    P->setLowRate(false);
    gptlive::setBicim(gptlive::BICIM_G711);
    gptlive::reset();
    P->setLowRate(true);
    CHECK(!P->lowRate() && gptlive::etkinHiz() == 8000, "kotu ag kipi G.711'i degistirmemeli");
    P->setLowRate(false);
  }

  printf("Test 6: kodlama süresi (masaüstü, 80 ms'lik parça)\n");
  {
    static char out[16 * 1024];
    int16_t mic[1280];
    for (int i = 0; i < 1280; i++) mic[i] = (int16_t)(i * 37);
    auto t0 = clock();
    for (int k = 0; k < 2000; k++) gptlive::buildAudio(out, sizeof(out), mic, 1280);
    printf("  G.711 (süzgeç + µ-law + base64): %.3f ms / parça (x86)\n", (clock() - t0) * 1000.0 / CLOCKS_PER_SEC / 2000);
  }

  printf("\nSONUC: %s (%d hata)\n", fails ? "BASARISIZ" : "GECTI", fails);
  return fails ? 1 : 0;
}
