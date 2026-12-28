// Değişen pikselleri az sayıda dikdörtgende toplar (2.9.38; DMA'sız gönderim). Her dikdörtgen ST7735'te bir adres
// penceresi: ~0,1 ms, yani 16 MHz'de ~100 piksel yollamak kadar. 2.9.37'de her satır ayrı pencereydi (kare başına ~80).
#pragma once
#include <stdint.h>
#include <string.h>

namespace pencere {

struct Kutu { int x0, y0, x1, y1; };             // uçlar dahil
const int PENCERE_PX = 100;                      // bir pencere kaç piksel yollamaya bedel

inline int alan(const Kutu &k) { return (k.x1 - k.x0 + 1) * (k.y1 - k.y0 + 1); }

// yolla(Kutu) yukarıdan aşağı çağrılır; kutular bütün değişen pikselleri örter.
template <class F>
void topla(const uint16_t *yeni, const uint16_t *eski, int gen, int yuk, F yolla) {
  Kutu k = {0, 0, -1, -1};
  for (int y = 0; y < yuk; y++) {
    const uint16_t *a = yeni + y * gen, *b = eski + y * gen;
    if (!memcmp(a, b, (size_t)gen * sizeof(uint16_t))) continue;
    int s = 0, e = gen - 1;
    while (a[s] == b[s]) s++;
    while (a[e] == b[e]) e--;
    Kutu r = {s, y, e, y};
    if (k.x1 >= k.x0) {
      Kutu u = {k.x0 < s ? k.x0 : s, k.y0, k.x1 > e ? k.x1 : e, y};
      if (alan(u) <= alan(k) + alan(r) + PENCERE_PX) { k = u; continue; }
      yolla(k);
    }
    k = r;
  }
  if (k.x1 >= k.x0) yolla(k);
}

}  // namespace pencere
