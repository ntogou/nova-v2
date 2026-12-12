#pragma once
// Tampona sığmayan yazıyı harf sınırında keser (2.9.9). strncpy bayt sınırında keser: 199 bayttan uzun
// Türkçe soru modele geçersiz UTF-8 olarak gidiyordu (inceleme C1; masaüstünde 12 denemenin 3'ü).
// Masaüstünde de derlenir (Arduino'ya bağlı değil).
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// src'yi dst'ye (cap bayt, sonundaki 0 dahil) kopyalar; sığmazsa son harfi bölmeden keser.
// Döndürdüğü: yazılan bayt sayısı (0 hariç).
inline size_t utf8Kopyala(char *dst, size_t cap, const char *src) {
  if (!dst || !cap) return 0;
  size_t n = src ? strlen(src) : 0;
  if (n >= cap) {
    n = cap - 1;
    while (n > 0 && ((uint8_t)src[n] & 0xC0) == 0x80) n--;   // n'deki bayt bir harfin devamıysa geri çekil
  }
  if (n) memmove(dst, src, n);
  dst[n] = 0;
  return n;
}

// buf'taki n baytın sonunda yarım kalmış bir harf varsa onu dışarıda bırakan uzunluğu döner
// (vsnprintf kestiğinde son harf bölünmüş olabilir; inceleme C2).
inline size_t utf8Kirp(const char *buf, size_t n) {
  if (!buf || !n) return 0;
  size_t j = n - 1;
  while (j > 0 && ((uint8_t)buf[j] & 0xC0) == 0x80) j--;          // son harfin ilk baytı
  uint8_t c = (uint8_t)buf[j];
  size_t uz = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
  return j + uz > n ? j : n;
}

// dst'deki yazının sonuna ayraç + src ekler (sığdığı kadar, harf sınırında). dst boşsa ayraç konmaz.
inline size_t utf8Ekle(char *dst, size_t cap, const char *ayrac, const char *src) {
  if (!dst || !cap) return 0;
  size_t o = strnlen(dst, cap - 1);
  if (o && ayrac) o += utf8Kopyala(dst + o, cap - o, ayrac);
  o += utf8Kopyala(dst + o, cap - o, src);
  return o;
}
