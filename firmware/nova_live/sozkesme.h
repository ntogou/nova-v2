// Araya girme (2.9.7): Nova konuşurken gelen kullanıcı sözü gerçek bir söz mü, yoksa kısa bir onay sesi mi?
// Onay sesi ("hı hı", "evet", "tamam", "aynen", "mm-hmm") Nova'yı kesmez; başka bir kelime geçerse keser.
// 22 Kasım (2.9.6) kaydı: cihaz hiç kesmeyince model sözüne 2-4 sn devam etti, çalma tamponu ağ
// takılmasından sonra 1,3-4 sn'ye çıktı; kullanıcı "konuşmaya başlayınca susmuyorsun" dedi.
// Donanımdan bağımsız: masaüstü testi arac_test.cpp.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace sozkesme {

// UTF-8 harfini sadeleştirir: küçük harf, Türkçe harfler yalın karşılığına; harf dışı her şey boşluk.
inline char sade(const char *&p) {
  uint8_t c = (uint8_t)*p++;
  if (c < 0x80) {
    if (c >= 'A' && c <= 'Z') return (char)(c + 32);
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) return (char)c;
    return ' ';
  }
  uint8_t d = (uint8_t)*p;
  if ((c & 0xE0) == 0xC0 && (d & 0xC0) == 0x80) {
    p++;
    uint16_t cp = (uint16_t)(((c & 0x1F) << 6) | (d & 0x3F));
    switch (cp) {
      case 0xC7: case 0xE7: return 'c';
      case 0xD6: case 0xF6: return 'o';
      case 0xDC: case 0xFC: case 0xDB: case 0xFB: return 'u';
      case 0xC2: case 0xE2: return 'a';
      case 0xCE: case 0xEE: case 0x130: case 0x131: return 'i';
      case 0x11E: case 0x11F: return 'g';
      case 0x15E: case 0x15F: return 's';
    }
    return ' ';
  }
  while (((uint8_t)*p & 0xC0) == 0x80) p++;
  return ' ';
}

// Onay ve dinleme sesleri (sadeleştirilmiş). "mm-hmm" tireden bölünür: "mm" + "hmm".
inline bool onaySesi(const char *w) {
  static const char *const L[] = {
      "hi", "hii", "hiii", "hihi", "hm", "hmm", "hmmm", "hmmmm", "mhm", "mhmm", "mm", "mmm", "mmhmm", "mmh", "hmh",
      "a", "aa", "aaa", "aha", "ah", "e", "ee", "eee", "he", "hee", "heee", "ha", "haa", "hah", "hih",
      "evet", "eve", "tamam", "tamamdir", "tmm", "aynen", "peki", "dogru", "anladim", "iyi", "olur", "oke", "okey",
      "yes", "yeah", "yep", "yup", "ok", "okay", "right", "sure", "uh", "huh", "uhhuh"};
  for (size_t i = 0; i < sizeof(L) / sizeof(L[0]); i++)
    if (!strcmp(w, L[i])) return true;
  return false;
}

// Metinde onay sesi olmayan bir kelime var mı (Nova'yı kesmeye yeter mi)?
inline bool gercekSoz(const char *metin) {
  if (!metin) return false;
  char w[24];
  size_t n = 0;
  bool uzun = false;                       // kelime tampona sığmadı: zaten uzun, gerçek söz
  for (const char *p = metin;;) {
    bool son = !*p;
    char c = son ? ' ' : sade(p);
    if (c != ' ') {
      if (n < sizeof(w) - 1) w[n++] = c;
      else uzun = true;
    } else if (n || uzun) {
      w[n] = 0;
      if (uzun || !onaySesi(w)) return true;
      n = 0;
      uzun = false;
    }
    if (son) break;
  }
  return false;
}

// ---- Yankı (2.9.11): Nova'nın kendi sesi kullanıcının sözü diye yazıya dökülünce cihaz Nova'yı kesmesin.
// 23 Kasım 18:59 kaydı: Nova "...nöronlarımın nasıl ateşlendiğini..." derken " Nöron" geldi, cihaz kesti; "...senin için
// de..." derken " Senin" geldi, kesti; kullanıcı "Ben bir şey söylemedim, kendi sesini duydun" dedi. Teşhis kaydında
// mikrofon Nova'yı hoparlöre giden sesle aynı seviyede duyuyor; yankı silme 15-20 dB bastırıyor, kapı ara ara açılıyor.
// Kural: kullanıcı sözündeki her kelime (2 harften uzun olanlar) Nova'nın son birkaç saniyede söylediği
// kelimelerden birine benziyorsa (aynısı ya da en az 4 harflik ortak başlangıç ve kısa kelimenin %60'ı) yankıdır.
struct SonSozler {
  static const int N = 48, K = 20;
  char kel[N][K];
  uint32_t t[N];
  int bas = 0, say = 0;

  void temizle() { bas = say = 0; }

  void kelimeEkle(const char *w, uint32_t simdi) {
    int i = (bas + say) % N;
    if (say == N) { bas = (bas + 1) % N; i = (bas + N - 1) % N; } else say++;
    strncpy(kel[i], w, K - 1);
    kel[i][K - 1] = 0;
    t[i] = simdi;
  }

  // Nova'nın sözünü (yazı parçası) kelimelere bölüp ekler
  void ekle(const char *metin, uint32_t simdi) {
    if (!metin) return;
    char w[K];
    size_t n = 0;
    for (const char *p = metin;;) {
      bool son = !*p;
      char c = son ? ' ' : sade(p);
      if (c != ' ') { if (n < K - 1) w[n++] = c; }
      else if (n) { w[n] = 0; kelimeEkle(w, simdi); n = 0; }
      if (son) break;
    }
  }

  static bool benzer(const char *a, const char *b) {
    if (!strcmp(a, b)) return true;
    size_t la = strlen(a), lb = strlen(b), k = 0;
    while (a[k] && a[k] == b[k]) k++;
    size_t kisa = la < lb ? la : lb;
    return k >= 4 && k * 10 >= kisa * 6;
  }

  bool varMi(const char *w, uint32_t simdi, uint32_t pencere) const {
    for (int j = 0; j < say; j++) {
      int i = (bas + j) % N;
      if ((uint32_t)(simdi - t[i]) <= pencere && benzer(w, kel[i])) return true;
    }
    return false;
  }

  // soz (kullanıcının yazıya dökülen sözü) Nova'nın son 'pencere' ms'de söylediklerinin yankısı mı?
  bool yankiMi(const char *soz, uint32_t simdi, uint32_t pencere) const {
    if (!soz || !say) return false;
    char w[K];
    size_t n = 0;
    int kelime = 0;
    for (const char *p = soz;;) {
      bool son = !*p;
      char c = son ? ' ' : sade(p);
      if (c != ' ') { if (n < K - 1) w[n++] = c; }
      else if (n) {
        w[n] = 0;
        if (n > 2) {                       // "ve", "de", "mi" gibi kısa kelimeler karar vermez
          if (!varMi(w, simdi, pencere)) return false;
          kelime++;
        }
        n = 0;
      }
      if (son) break;
    }
    return kelime > 0;
  }
};

}  // namespace sozkesme
