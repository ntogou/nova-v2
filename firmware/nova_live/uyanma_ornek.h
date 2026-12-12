// Uyandırma örneği kaydı (2.9.31): özel "Hey Nova" modelinin eğitimi için Nova'nın kendi mikrofonundan,
// uyandırma motoruna giden sesin aynısı (16 kHz mono, MIC_UPLINK_GAIN_Q8 uygulanmış) PSRAM'e kaydedilir,
// panelden WAV olarak indirilir (başlık: seskayit::wavBaslik).
//   sözlü:  kullanıcı "Hey Nova"yı birkaç saniyede bir söyler (eğitimde pozitif örnek)
//   sözsüz: oda sesi, normal konuşma, televizyon; "Hey Nova" yok (yanlış uyanma için negatif örnek)
// Kayıt sürerken uyandırma motoru duyduğunu yine söyler ama oturum açılmaz: o anın saniyesi kayda yazılır.
// Böylece hazır modelin kaç sözden kaçını duyduğu (kaçırma oranı) da ölçülmüş olur.
//
// Yazan: ağ görevi (uykudaki mikrofon döngüsü). Okuyan: panel (ana döngü), yalnızca HAZIR'da.
// Donanımdan bağımsız: masaüstü testi test_main.cpp.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace uyornek {

enum Durum : uint8_t { BOS = 0, KAYIT = 1, HAZIR = 2 };

struct Kayit {
  int16_t *buf = nullptr;
  uint32_t kap = 0;                 // örnek
  volatile uint32_t n = 0;          // yazılan örnek
  volatile uint8_t durum = BOS;
  bool sozlu = true;
  uint16_t duyulan = 0;             // kayıt sürerken motorun duyduğu söz sayısı
  uint32_t kirpik = 0;              // ±32767'ye dayanan örnek (yükseltme çok mu?)
  int16_t tepe = 0;
  uint64_t kare = 0;                // karelerin toplamı (ortalama seviye için)
  uint32_t bittiMs = 0;
  bool indirildi = false;

  // Tampon ilk kayıtta bir kez ayrılır, sonraki kayıtlarda yeniden kullanılır. Sürmekte olan kayıt varsa false.
  bool baslat(bool sozluMu, uint32_t ornek, void *(*al)(size_t)) {
    if (durum == KAYIT) return false;
    if (!buf || kap != ornek) {
      if (buf) return false;        // boyu değişmez; birak() ile bırakılmadan yeniden ayrılmaz
      buf = (int16_t *)al((size_t)ornek * 2);
      if (!buf) return false;
      kap = ornek;
    }
    sozlu = sozluMu;
    n = 0;
    duyulan = 0;
    kirpik = 0;
    tepe = 0;
    kare = 0;
    indirildi = false;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);   // tampon ve sayaçlar yazan görevden önce görünsün
    durum = KAYIT;
    return true;
  }

  // Bir mikrofon parçası. Kayıt bu parçayla dolduysa true (bir kez).
  bool yaz(const int16_t *p, size_t k) {
    if (durum != KAYIT || !buf) return false;
    uint32_t w = n, sigar = kap - w;
    if (k > sigar) k = sigar;
    for (size_t i = 0; i < k; i++) {
      int16_t v = p[i];
      int32_t a = v < 0 ? -(int32_t)v : v;
      if (a >= 32767) kirpik++;
      if (a > tepe) tepe = (int16_t)(a > 32767 ? 32767 : a);
      kare += (uint64_t)((int32_t)v * (int32_t)v);
    }
    memcpy(buf + w, p, k * 2);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);   // veri sayaçtan önce
    n = w + (uint32_t)k;
    if (n >= kap) {
      durum = HAZIR;
      return true;
    }
    return false;
  }

  // Motor bir söz duydu: kayıttaki saniyesi (ms) döner, kayıt yoksa -1.
  int32_t duyuldu(uint32_t hz) {
    if (durum != KAYIT) return -1;
    duyulan++;
    return (int32_t)((uint64_t)n * 1000 / hz);
  }

  // Elle durdurma ya da oturum açılması: o ana kadarki kısım indirilebilir kalır (boşsa BOS).
  void durdur(uint32_t simdiMs) {
    if (durum != KAYIT) return;
    durum = n ? HAZIR : BOS;
    bittiMs = simdiMs;
  }

  void birak(void (*ver)(void *)) {
    durum = BOS;
    if (buf && ver) ver(buf);
    buf = nullptr;
    kap = 0;
    n = 0;
  }

  // Ortalama seviye (RMS, tam ölçeğe göre dBFS); boşsa -99
  float seviyeDb() const;
};

}  // namespace uyornek

#include <math.h>
inline float uyornek::Kayit::seviyeDb() const {
  if (!n) return -99.0f;
  double rms = sqrt((double)kare / (double)n);
  return rms < 1.0 ? -99.0f : (float)(20.0 * log10(rms / 32768.0));
}
