// G.711 µ-law ve 8 kHz yolu (2.9.34, EES475 test kipi: ws_g711_8k). Donanıma bağlı değil, masaüstünde sınanır.
//
//   Giden:  mikrofon 16 kHz -> Decimator16to8 (63 katsayılı FIR, kesim ~3,5 kHz, 2:1) -> g711::kodla -> base64
//   Gelen:  base64 -> g711::coz (256 girişli tablo) -> Upsampler8to24 (x3, kesim ~3,6 kHz) -> hoparlör (24 kHz)
//
// Kodlayıcı ve çözücü Python başvurusuyla bayt bayt aynı (doğrulama vektörleri: 41.280 / 41.280). Yankı silmenin referansı
// 16 kHz'te kalır (hoparlör yolu 24 kHz değişmedi).
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <math.h>

namespace g711 {

static const int32_t ULAW_BIAS = 0x84;
static const int32_t ULAW_CLIP = 32635;

inline uint8_t kodla(int16_t pcm) {
  static const int16_t segSon[8] = {0xFF, 0x1FF, 0x3FF, 0x7FF, 0xFFF, 0x1FFF, 0x3FFF, 0x7FFF};
  int32_t x = (int32_t)pcm;            // -32768 taşmasın diye int32
  uint8_t maske;
  if (x < 0) { x = -x; maske = 0x7F; } else { maske = 0xFF; }
  if (x > ULAW_CLIP) x = ULAW_CLIP;
  x += ULAW_BIAS;
  int seg = 0;
  while (seg < 7 && x > segSon[seg]) seg++;
  uint8_t mant = (uint8_t)((x >> (seg + 3)) & 0x0F);
  return (uint8_t)(((seg << 4) | mant) ^ maske);
}

inline int16_t cozHesap(uint8_t u) {
  uint8_t v = (uint8_t)~u;
  int32_t t = (((v & 0x0F) << 3) + ULAW_BIAS) << ((v & 0x70) >> 4);
  return (int16_t)((v & 0x80) ? (ULAW_BIAS - t) : (t - ULAW_BIAS));
}

// Çözücü: başvurunun 256 girişli tablosuyla aynı değerler (masaüstü testi 256 girişin hepsini karşılaştırır). Tablo
// tutulmaz (kartta 512 B iç RAM); hesap birkaç işlem.
inline int16_t coz(uint8_t u) { return cozHesap(u); }

inline float bessel0(float x) {
  float sum = 1, term = 1;
  for (int k = 1; k < 25; k++) {
    term *= (x / (2 * k)) * (x / (2 * k));
    sum += term;
  }
  return sum;
}

}  // namespace g711

// 16 kHz -> 8 kHz: kenar yumuşatma süzgeci (63 katsayılı simetrik Kaiser pencereli sinc, beta 6 ~ 60 dB,
// -6 dB noktası 3,5 kHz) + iki örnekte bir. Süzgeçsiz atlamada 4-8 kHz'teki "s, ş, ç" 0-4 kHz'e katlanır.
// n çift olmalı; n giriş için n/2 çıkış yazar. Bloklar arasında geçmişi tutar.
class Decimator16to8 {
 public:
  static const int kTaps = 63;
  static const int kHist = kTaps - 1;
  Decimator16to8() { reset(); }
  void reset() { memset(hist_, 0, sizeof(hist_)); }

  size_t process(const int16_t *in, size_t n, int16_t *out) {
    const float *h = table();
    size_t outN = n / 2;
    for (size_t m = 0; m < outN; m++) {
      long idx = (long)(2 * m + 1);      // en yeni giriş örneği (çıkış her iki girişte bir)
      float acc = 0;
      for (int k = 0; k < kTaps; k++) {
        long j = idx - k;
        float x = j >= 0 ? (float)in[j] : (float)hist_[kHist + j];
        acc += h[k] * x;
      }
      int32_t v = (int32_t)lrintf(acc);
      if (v > 32767) v = 32767; else if (v < -32768) v = -32768;
      out[m] = (int16_t)v;
    }
    if (n >= (size_t)kHist) {
      memcpy(hist_, in + n - kHist, kHist * sizeof(int16_t));
    } else {
      memmove(hist_, hist_ + n, (kHist - n) * sizeof(int16_t));
      memcpy(hist_ + kHist - n, in, n * sizeof(int16_t));
    }
    return outN;
  }

  // Süzgecin bir frekanstaki kazancı (masaüstü testi için)
  static float kazanc(float hz, float fs = 16000.0f) {
    const float *h = table();
    float re = 0, im = 0, w = 2.0f * 3.14159265358979f * hz / fs;
    for (int k = 0; k < kTaps; k++) { re += h[k] * cosf(w * k); im -= h[k] * sinf(w * k); }
    return sqrtf(re * re + im * im);
  }

 private:
  int16_t hist_[kHist];

  static const float *table() {
    static float h[kTaps];
    static bool ready = false;
    if (!ready) {
      const float beta = 6.0f, fc = 3500.0f / 16000.0f, mid = (kTaps - 1) / 2.0f, pi = 3.14159265358979f;
      float sum = 0;
      for (int i = 0; i < kTaps; i++) {
        float t = i - mid;
        float s = fabsf(t) < 1e-6f ? 2 * fc : sinf(2 * pi * fc * t) / (pi * t);
        float r = t / mid;
        h[i] = s * g711::bessel0(beta * sqrtf(1 - r * r > 0 ? 1 - r * r : 0)) / g711::bessel0(beta);
        sum += h[i];
      }
      for (int i = 0; i < kTaps; i++) h[i] /= sum;   // düz kazanç 1
      ready = true;
    }
    return h;
  }
};

// 8 kHz -> 24 kHz (3 kat): araya iki sıfır koy, 3,6 kHz'in üstünü süz (16'şar katsayılı 3 faz, Kaiser beta 6).
// Upsampler16to24 ile aynı yapı. n giriş için 3n çıkış yazar; geçmişi bloklar arasında tutar.
class Upsampler8to24 {
 public:
  static const int kTapsPerPhase = 16;
  static const int kTaps = kTapsPerPhase * 3;
  Upsampler8to24() { reset(); }
  void reset() { memset(hist_, 0, sizeof(hist_)); }

  size_t process(const int16_t *in, size_t n, int16_t *out) {
    const float *h = table();
    const int H = kTapsPerPhase - 1;
    for (size_t i = 0; i < n; i++) {
      for (int p = 0; p < 3; p++) {
        const float *hp = h + p * kTapsPerPhase;
        float acc = 0;
        for (int k = 0; k < kTapsPerPhase; k++) {
          long j = (long)i - k;
          float x = j >= 0 ? (float)in[j] : (float)hist_[H + j];
          acc += hp[k] * x;
        }
        int32_t v = (int32_t)lrintf(acc);
        if (v > 32767) v = 32767; else if (v < -32768) v = -32768;
        out[3 * i + p] = (int16_t)v;
      }
    }
    if (n >= (size_t)H) {
      memcpy(hist_, in + n - H, H * sizeof(int16_t));
    } else {
      memmove(hist_, hist_ + n, (H - n) * sizeof(int16_t));
      memcpy(hist_ + H - n, in, n * sizeof(int16_t));
    }
    return n * 3;
  }

 private:
  int16_t hist_[kTapsPerPhase - 1];

  static const float *table() {
    static float tbl[kTaps];
    static bool ready = false;
    if (!ready) {
      const float beta = 6.0f, fc = 3600.0f / 24000.0f, mid = (kTaps - 1) / 2.0f, pi = 3.14159265358979f;
      float proto[kTaps];
      for (int i = 0; i < kTaps; i++) {
        float t = i - mid;
        float s = fabsf(t) < 1e-6f ? 2 * fc : sinf(2 * pi * fc * t) / (pi * t);
        float r = t / mid;
        proto[i] = s * g711::bessel0(beta * sqrtf(1 - r * r > 0 ? 1 - r * r : 0)) / g711::bessel0(beta);
      }
      for (int p = 0; p < 3; p++) {      // her faz ayrı ayrı 1'e (sabit girişte dalgalanma kalmasın)
        float sum = 0;
        for (int k = 0; k < kTapsPerPhase; k++) sum += proto[p + 3 * k];
        for (int k = 0; k < kTapsPerPhase; k++) tbl[p * kTapsPerPhase + k] = proto[p + 3 * k] / sum;
      }
      ready = true;
    }
    return tbl;
  }
};
