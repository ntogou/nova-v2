// Teşhis kaydı (2.9.6): araya girme açıkken yankı silmenin dört izi, son birkaç saniye, PSRAM'de.
//   0 ham    : mikrofon, yankı silmeden önce (yankı silmenin gördüğü ölçekte)
//   1 ref    : hizalanmış hoparlör referansı (Nova'nın sesi, yankı silmeye verildiği haliyle)
//   2 aec    : yankı silindikten sonra, kapıdan önce
//   3 model  : kapıdan sonra; modele giden ses (kapı kapalıyken sıfır)
// Soru: araya girerken söylenenler neden yanlış yazıya dökülüyor? 2 ile 0'ı dinlemek yankı silmenin
// (NLP) sesi bozup bozmadığını, 3 ile 2'yi dinlemek kapının hece kesip kesmediğini gösterir.
// Kapı açılırken gönderilen geriye dönük parçalar (ECHO_LOOKBACK_MS) 3'te yoktur: iz zamanla hizalıdır.
// Donanımdan bağımsız: masaüstü testi echo_test.cpp.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace seskayit {

enum { HAM = 0, REF = 1, AEC = 2, MODEL = 3, IZ_SAYISI = 4 };

struct Halka {
  int16_t *iz[IZ_SAYISI] = {nullptr, nullptr, nullptr, nullptr};
  uint32_t kap = 0;                 // iz başına örnek
  volatile uint32_t yazilan = 0;    // toplam yazılan örnek (iz başına)
  volatile bool donuk = false;      // okunurken yazma durur

  // al(bayt): bellek ayırıcı (kartta PSRAM). Biri başarısızsa hepsi bırakılır.
  bool kur(void *(*al)(size_t), void (*birak)(void *), uint32_t ornek) {
    if (iz[0]) return true;
    donuk = true;                   // kurulurken yazan görev dokunmasın
    for (int i = 0; i < IZ_SAYISI; i++) {
      iz[i] = (int16_t *)al((size_t)ornek * 2);
      if (!iz[i]) { sok(birak); return false; }
    }
    kap = ornek;
    yazilan = 0;
    donuk = false;
    return true;
  }
  // Kartta: önce donuk = true, bir parça süresi bekle (yazan görev bitirsin), sonra sok.
  void sok(void (*birak)(void *)) {
    donuk = true;
    for (int i = 0; i < IZ_SAYISI; i++) { if (iz[i]) birak(iz[i]); iz[i] = nullptr; }
    kap = 0;
    yazilan = 0;
  }
  bool hazir() const { return iz[0] != nullptr; }

  // Yankı silmenin bir parçası. acik: kapı açık mı (model izi kapalıyken sıfır).
  void yaz(const int16_t *ham, const int16_t *ref, const int16_t *aec, bool acik, int n) {
    if (!iz[0] || donuk || n <= 0) return;
    uint32_t w = yazilan;
    if (w >= 0x80000000u) w = w % kap + kap;     // sayaç taşmasın; halkadaki yer ve "dolu" bilgisi korunur
    for (int k = 0; k < n;) {
      uint32_t at = (w + (uint32_t)k) % kap;
      int parca = n - k;
      if ((uint32_t)parca > kap - at) parca = (int)(kap - at);
      memcpy(iz[HAM] + at, ham + k, (size_t)parca * 2);
      memcpy(iz[REF] + at, ref + k, (size_t)parca * 2);
      memcpy(iz[AEC] + at, aec + k, (size_t)parca * 2);
      if (acik) memcpy(iz[MODEL] + at, aec + k, (size_t)parca * 2);
      else memset(iz[MODEL] + at, 0, (size_t)parca * 2);
      k += parca;
    }
    yazilan = w + (uint32_t)n;
  }

  uint32_t ornekSayisi() const { return yazilan < kap ? yazilan : kap; }

  // En eskiden sayarak 'bas'tan itibaren n örnek. kazanc: ham/aec/model izlerini modele gönderilen ölçeğe
  // getirir (yankı silmenin girişi kırpılmasın diye kısılmıştı). iz < 0: dört iz yan yana (HAM, REF, AEC, MODEL).
  size_t oku(int hangi, uint32_t bas, int16_t *out, size_t n, float kazanc) const {
    uint32_t top = ornekSayisi();
    if (!iz[0] || bas >= top) return 0;
    if (n > top - bas) n = top - bas;
    uint32_t ilk = yazilan - top;   // en eski örneğin sırası
    for (size_t i = 0; i < n; i++) {
      uint32_t at = (ilk + bas + (uint32_t)i) % kap;
      if (hangi >= 0) out[i] = olcek(hangi, iz[hangi][at], kazanc);
      else for (int c = 0; c < IZ_SAYISI; c++) out[i * IZ_SAYISI + c] = olcek(c, iz[c][at], kazanc);
    }
    return n;
  }

  static int16_t olcek(int hangi, int16_t v, float kazanc) {
    if (hangi == REF) return v;
    float m = v * kazanc;
    return m > 32767.0f ? 32767 : (m < -32768.0f ? -32768 : (int16_t)(m < 0 ? m - 0.5f : m + 0.5f));
  }
};

// 44 baytlık WAV başlığı (16 bit PCM)
inline void wavBaslik(uint8_t *b, uint32_t ornek, int kanal, int hiz) {
  uint32_t veri = ornek * (uint32_t)kanal * 2;
  auto u32 = [&](int at, uint32_t v) { for (int i = 0; i < 4; i++) b[at + i] = (uint8_t)(v >> (8 * i)); };
  auto u16 = [&](int at, uint16_t v) { b[at] = (uint8_t)v; b[at + 1] = (uint8_t)(v >> 8); };
  memcpy(b, "RIFF", 4); u32(4, 36 + veri); memcpy(b + 8, "WAVEfmt ", 8);
  u32(16, 16); u16(20, 1); u16(22, (uint16_t)kanal); u32(24, (uint32_t)hiz);
  u32(28, (uint32_t)hiz * (uint32_t)kanal * 2); u16(32, (uint16_t)(kanal * 2)); u16(34, 16);
  memcpy(b + 36, "data", 4); u32(40, veri);
}

// Adres çubuğundaki iz adı: model, ham, ref, aec; "hepsi" = -1 (dört kanal)
inline int izCoz(const char *ad) {
  if (!ad || !*ad || !strcmp(ad, "model")) return MODEL;
  if (!strcmp(ad, "ham")) return HAM;
  if (!strcmp(ad, "ref")) return REF;
  if (!strcmp(ad, "aec")) return AEC;
  if (!strcmp(ad, "hepsi")) return -1;
  return -2;
}

}  // namespace seskayit
