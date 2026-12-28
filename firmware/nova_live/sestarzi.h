// Konuşma tarzı (2.9.5): nova.local panelinden seçilen konuşma hızı ve enerjisi.
// GPT-Live'ın ses ayarlarında yalnızca ses adı var (audio.output.voice); hız ya da ton alanı yok ve ses
// oturum açılınca değişmiyor. Bu yüzden seçim talimata tek satır olarak eklenir ve bir sonraki konuşmada
// geçerli olur. İkisi de "normal"se hiçbir şey eklenmez: kişilikteki "Ses" tarifi olduğu gibi kalır.
// Model talimata uyar ama sesin hızını ölçülü biçimde garanti etmez; kulakla denenmeli.
// Değerler kartta "spHiz" / "spEnerji" adıyla saklanır (0, 1, 2).
#pragma once
#include <stddef.h>
#include <stdio.h>
#include <string.h>

namespace sestarzi {

enum { DUSUK = 0, NORMAL = 1, YUKSEK = 2 };   // hız: yavaş / normal / hızlı; enerji: sakin / normal / canlı

inline bool gecerli(int v) { return v >= DUSUK && v <= YUKSEK; }

// Değer katlanmış gelir (hafiza::katla: küçük harf, Türkçe harfler yalın). Tanınmazsa -1.
inline int hizCoz(const char *d) {
  if (!strcmp(d, "slow") || !strcmp(d, "yavas")) return DUSUK;
  if (!strcmp(d, "normal")) return NORMAL;
  if (!strcmp(d, "fast") || !strcmp(d, "hizli")) return YUKSEK;
  return -1;
}
inline int enerjiCoz(const char *d) {
  if (!strcmp(d, "calm") || !strcmp(d, "sakin")) return DUSUK;
  if (!strcmp(d, "normal")) return NORMAL;
  if (!strcmp(d, "lively") || !strcmp(d, "canli") || !strcmp(d, "enerjik")) return YUKSEK;
  return -1;
}

// 2.9.41: atılganlık (speech_eagerness), nova_live.ino ATILGAN sırası: 0 = varsayılan (gönderilmez)
inline int atilganCoz(const char *d) {
  if (!strcmp(d, "varsayilan") || !strcmp(d, "default")) return 0;
  if (!strcmp(d, "low") || !strcmp(d, "dusuk")) return 1;
  if (!strcmp(d, "medium") || !strcmp(d, "orta")) return 2;
  if (!strcmp(d, "high") || !strcmp(d, "yuksek")) return 3;
  return -1;
}

inline const char *hizAdi(int v) { return v == DUSUK ? "yavaş" : v == YUKSEK ? "hızlı" : "normal"; }
inline const char *enerjiAdi(int v) { return v == DUSUK ? "sakin" : v == YUKSEK ? "canlı" : "normal"; }

// Talimatın sonuna eklenecek bölüm ("\n\n" ile başlar). İkisi de normalse boş; dönen değer yazılan bayt.
inline size_t talimat(int hiz, int enerji, char *out, size_t cap) {
  if (!cap) return 0;
  out[0] = 0;
  const char *h = hiz == DUSUK ? "Biraz daha yavaş ve tane tane konuş. "
                  : hiz == YUKSEK ? "Biraz daha hızlı ve akıcı konuş. " : "";
  const char *e = enerji == DUSUK ? "Sesin sakin ve yumuşak olsun, enerjini düşük tut. "
                  : enerji == YUKSEK ? "Sesin daha enerjik ve neşeli olsun. " : "";
  if (!*h && !*e) return 0;
  int n = snprintf(out, cap,
                   "\n\nKonuşma tarzı (kullanıcı cihazın sayfasından seçti; yukarıdaki \"Ses\" tarifiyle çelişirse bu "
                   "geçerli): %s%s", h, e);
  if (n < 0 || (size_t)n >= cap) { out[0] = 0; return 0; }
  while (n > 0 && out[n - 1] == ' ') out[--n] = 0;
  return (size_t)n;
}

}  // namespace sestarzi
