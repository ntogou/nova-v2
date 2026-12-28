// Özel uyandırma motoru (uyanma_mww.cpp) masaüstü testi: Nova'nın kartta çalışan kodu, TFLite Micro'nun başvuru
// çekirdekleriyle. WAV dosyalarını (16 kHz, 16 bit, mono) 80 ms'lik parçalar halinde besler (karttaki gibi).
//
//   t_mww                                    gömülü "Hey Nova" modeliyle test kümesi (test_ses/), sonuç GECTI/BASARISIZ
//   t_mww <model.tflite> <eşik 0-255> <pencere> [--dok çıktı] <wav...>
//                                            her dosyada kaç kez duyulduğu ve en yüksek ortalama; --dok: her özellik
//                                            (40 x int8) ve her olasılık ikili dosyaya (Python karşılaştırması için)
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>
#include "uyanma_mww.h"
#if __has_include("heynova_mww.h")
#include "heynova_mww.h"
#define GOMULU 1
#else
#define GOMULU 0
#endif

static FILE *dok = nullptr;
static void ozIzle(const int8_t *f) {
  if (dok) { fputc('F', dok); fwrite(f, 1, mww::OZELLIK, dok); }
}
static void olIzle(uint8_t p) {
  if (dok) { fputc('P', dok); fputc(p, dok); }
}

static bool wavOku(const char *yol, std::vector<int16_t> &out) {
  FILE *f = fopen(yol, "rb");
  if (!f) return false;
  std::vector<uint8_t> b;
  uint8_t t[65536];
  size_t k;
  while ((k = fread(t, 1, sizeof t, f)) > 0) b.insert(b.end(), t, t + k);
  fclose(f);
  if (b.size() < 44 || memcmp(b.data(), "RIFF", 4) || memcmp(b.data() + 8, "WAVE", 4)) return false;
  size_t p = 12;
  uint16_t kanal = 0, bit = 0;
  uint32_t hz = 0;
  while (p + 8 <= b.size()) {
    uint32_t boy;
    memcpy(&boy, b.data() + p + 4, 4);
    if (!memcmp(b.data() + p, "fmt ", 4)) {
      memcpy(&kanal, b.data() + p + 10, 2);
      memcpy(&hz, b.data() + p + 12, 4);
      memcpy(&bit, b.data() + p + 22, 2);
    } else if (!memcmp(b.data() + p, "data", 4)) {
      if (kanal != 1 || bit != 16 || hz != 16000) return false;
      size_t n = (boy < b.size() - p - 8 ? boy : b.size() - p - 8) / 2;
      out.resize(n);
      memcpy(out.data(), b.data() + p + 8, n * 2);
      return true;
    }
    p += 8 + boy + (boy & 1);
  }
  return false;
}

static void *al(size_t n) { return malloc(n); }

struct Sonuc { int duyulan; uint8_t enYuksek; };

static Sonuc calistir(mww::Motor &m, const std::vector<int16_t> &ses) {
  Sonuc s = {0, 0};
  for (size_t i = 0; i < ses.size(); i += 1280) {
    size_t k = ses.size() - i < 1280 ? ses.size() - i : 1280;
    if (m.besle(ses.data() + i, k)) s.duyulan++;
  }
  s.enYuksek = m.olcumAl().enYuksekOrt;
  return s;
}

int main(int argc, char **argv) {
  if (argc >= 5) {
    std::vector<uint8_t> model;
    FILE *f = fopen(argv[1], "rb");
    if (!f) { printf("model açılamadı: %s\n", argv[1]); return 2; }
    uint8_t t[65536];
    size_t k;
    while ((k = fread(t, 1, sizeof t, f)) > 0) model.insert(model.end(), t, t + k);
    fclose(f);
    // TFLite flatbuffer'ı 16 bayt hizalı ister
    uint8_t *hiza = (uint8_t *)aligned_alloc(16, (model.size() + 15) & ~(size_t)15);
    memcpy(hiza, model.data(), model.size());
    mww::Model md;
    md.veri = hiza;
    md.boy = model.size();
    md.esik = (uint8_t)atoi(argv[2]);
    md.pencere = (uint8_t)atoi(argv[3]);
    md.arena = 65536;
    int ilk = 4;
    if (!strcmp(argv[4], "--dok") && argc >= 7) { dok = fopen(argv[5], "wb"); ilk = 6; }
    mww::Motor m;
    m.ozellikIzle = ozIzle;
    m.olasilikIzle = olIzle;
    for (int i = ilk; i < argc; i++) {
      std::vector<int16_t> ses;
      if (!wavOku(argv[i], ses)) { printf("%s: okunamadı (16 kHz mono 16 bit olmalı)\n", argv[i]); continue; }
      if (!m.kur(md, al, free)) { printf("kurulamadı: %s\n", m.hata()); return 2; }   // her dosya temiz başlar
      Sonuc s = calistir(m, ses);
      printf("%s\t%d\t%.3f\tarena %zu\n", argv[i], s.duyulan, s.enYuksek / 255.0, m.arenaKullanilan());
      if (dok) fputc('E', dok);
    }
    m.kaldir();
    if (dok) fclose(dok);
    return 0;
  }
#if GOMULU
  // Gömülü model + test_ses/ (neg_*.wav: hiç duyulmamalı; poz_*.wav: en az dörtte üçü duyulmalı)
  // poz_* yapay ve yabancı sesler. v4 gerçek kayıtlarla eğitildi; normal eşik (0,97) yanlış uyanmaya göre seçildi, 8 yapay
  // sesten ikisi 0,88 ve 0,91'de kalıyor. Gerçek duyma oranı akış sınavıyla ölçülür (eğitim notu heynova_mww.h'de).
  int hata = 0, poz = 0, duyuldu = 0;
  mww::Model md = heynova::model();
  mww::Motor m;
  {                                              // 2.9.40: her konuşmada motor kaldırılıp kurulur, bellek sızmamalı (kartta kurulum başına 732 B sızıyordu)
    for (int i = 0; i < 3; i++) { m.kur(md, al, free); m.kaldir(); }
    size_t once = mallinfo2().uordblks;
    for (int i = 0; i < 20; i++) { m.kur(md, al, free); m.kaldir(); }
    size_t sizan = mallinfo2().uordblks - once;
    if (sizan) { hata++; printf("  !! BASARISIZ: 20 kur/kaldırda %zu bayt sızdı\n", sizan); }
  }
  if (!m.kur(md, al, free)) { printf("HATA: gömülü model kurulamadı: %s\n", m.hata()); return 1; }
  printf("model %zu B, eşik %.2f, pencere %u, tensör alanı %zu B (bildirilen %zu)\n", md.boy, md.esik / 255.0,
         md.pencere, m.arenaKullanilan(), md.arena);
  // Not: masaüstünde (64 bit) tensör alanı karttakinden farklı; kartta kurulum satırı gerçeğini yazar.
  const char *dizin = argc > 1 ? argv[1] : "test_ses";
  for (int tur = 0; tur < 2; tur++) {
    for (int i = 0; i < 100; i++) {
      char yol[256];
      snprintf(yol, sizeof yol, "%s/%s_%02d.wav", dizin, tur ? "neg" : "poz", i);
      std::vector<int16_t> ses;
      if (!wavOku(yol, ses)) continue;
      m.kur(md, al, free);
      Sonuc s = calistir(m, ses);
      bool iyi = tur ? s.duyulan == 0 : s.duyulan >= 1;
      if (!tur) { poz++; duyuldu += iyi; }
      printf("%s %s: duyulan %d, en yüksek ortalama %.2f\n", iyi ? "  " : tur ? "HATA" : "az", yol, s.duyulan, s.enYuksek / 255.0);
      if (tur && !iyi) hata++;
    }
  }
  m.kaldir();
  if (!poz || duyuldu * 4 < poz * 3) hata++;
  printf("\nyapay sesler: %d / %d duyuldu\n", duyuldu, poz);
  printf("SONUC: %s (%d hata)\n", hata ? "BASARISIZ" : "GECTI", hata);
  return hata ? 1 : 0;
#else
  printf("gömülü model yok (heynova_mww.h)\n");
  return 1;
#endif
}
