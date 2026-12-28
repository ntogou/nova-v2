#include "ekran.h"
#include "lav.h"
#include "yazitipleri.h"
#include "config.h"
#include <math.h>
#include <new>
#include <string.h>
#include <stdio.h>

namespace ekran {

#define R565(r, g, b) (uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3))

uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) { return R565(r, g, b); }

uint32_t (*saat)() = nullptr;
CizimOlcum olcum;

namespace {

// 2.9.38 "Lav": üstte sıvı gövde (lav.h), altta küçük ve net yazı (Instrument Sans 11 px). Kişinin sözü kendi renginde.
const uint16_t ZEMIN = 0x0821;                       // lav.h ZEMIN'in RGB565 karşılığı (kenar karışımı buna oturur)
const uint16_t KEMIK = R565(246, 239, 228), SAATR = R565(214, 206, 197), GRI = R565(170, 162, 168), ARA = R565(206, 197, 200);
const int SOL = 10, EN = 140, SAAT_Y = 45, TARIH_Y = 88, UST_Y = 91, SOZ_Y = 104, ADIM = 12, ALT_Y = 116;   // altta en az 9 px boşluk
uint16_t yazSen = ARA, yazNova = ARA, sonSen = GRI, sonNova = GRI;   // yazı tonları ve sönük hâlleri
uint32_t rkSen = 0xFFFFFFFF, rkNova = 0xFFFFFFFF;
uint16_t *T = nullptr;
lav::Govde *G = nullptr;

inline float sinir(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
inline uint16_t karis(uint16_t a, uint16_t b, int k) {      // k: 0 -> a, 256 -> b
  int ar = a >> 11, ag = (a >> 5) & 63, ab = a & 31;
  int br = b >> 11, bg = (b >> 5) & 63, bb = b & 31;
  return (uint16_t)(((ar + (((br - ar) * k + 128) >> 8)) << 11) | ((ag + (((bg - ag) * k + 128) >> 8)) << 5) | (ab + (((bb - ab) * k + 128) >> 8)));
}
inline void boya(int x, int y, uint16_t c, int k) {
  if ((unsigned)x >= (unsigned)GEN || (unsigned)y >= (unsigned)YUK || k <= 0) return;
  uint16_t &p = T[y * GEN + x];
  p = k >= 256 ? c : karis(p, c, k);
}

// ---- yazı
const NFont *const FONT[4] = {&F_SAAT, &F_YAZI, &F_YAZI, &F_YAZI};

// UTF-8'den bir harf okur, yazı tipindeki koduna çevirir (Türkçe harfler 0x80 sonrasında)
int harfKodu(const char *&p) {
  uint8_t c = (uint8_t)*p++;
  if (c < 0x80) return (c == '\n' || c == '\t' || c == '\r') ? ' ' : c;
  uint32_t cp;
  int ek;
  if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; ek = 1; }
  else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; ek = 2; }
  else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; ek = 3; }
  else return '?';
  for (int i = 0; i < ek; i++) {
    if (((uint8_t)*p & 0xC0) != 0x80) return '?';
    cp = (cp << 6) | ((uint8_t)*p++ & 0x3F);
  }
  static const uint16_t OZEL[] = {0x11F, 0x11E, 0x131, 0x130, 0x15F, 0x15E, 0x2026, 0xB7, 0xB0, 0xE7,
                                  0xC7, 0xF6, 0xD6, 0xFC, 0xDC, 0xE2, 0xEE, 0xFB, 0x2013, 0x2019};
  for (int i = 0; i < (int)(sizeof(OZEL) / sizeof(OZEL[0])); i++)
    if (cp == OZEL[i]) return 0x80 + i;
  if (cp == 0x201C || cp == 0x201D || cp == 0xAB || cp == 0xBB) return '"';
  if (cp == 0x2018) return 0x80 + 19;
  if (cp == 0x2014) return 0x80 + 18;
  if (cp == 0xA0) return ' ';
  return '?';
}

const NGlif *glif(const NFont *f, int k) {
  if (k < f->ilk || k > f->son) {
    k = '?';
    if (k < f->ilk || k > f->son) return nullptr;
  }
  return &f->g[k - f->ilk];
}

// alfa: 0-256
int harf(const NFont *f, int x, int taban, int k, uint16_t c, int alfa) {
  const NGlif *g = glif(f, k);
  if (!g) return x;
  const uint8_t *b = f->bmp + g->ofs;
  if (alfa > 0)
    for (int yy = 0, i = 0; yy < g->h; yy++)
      for (int xx = 0; xx < g->w; xx++, i++) {
        int a = (i & 1) ? (b[i >> 1] & 15) : (b[i >> 1] >> 4);
        if (a) boya(x + g->xo + xx, taban + g->yo + yy, c, a * alfa / 15);
      }
  return x + (g->adv8 >> 3);
}
int genislik(int font, const char *s, int aralik, int bayt) {
  const NFont *f = FONT[font];
  const char *bas = s;
  int w = 0, n = 0;
  while (*s && (bayt < 0 || s - bas < bayt)) {
    const NGlif *g = glif(f, harfKodu(s));
    if (g) { w += (g->adv8 >> 3) + aralik; n++; }
  }
  return n ? w - aralik : 0;
}
int yaz(int font, int x, int taban, const char *s, uint16_t c, float alfa) {
  int a = (int)(sinir(alfa) * 256);
  while (*s) { int k = harfKodu(s); x = harf(FONT[font], x, taban, k, c, a); }
  return x;
}
void ortala(int font, int taban, const char *s, uint16_t c, float alfa) { yaz(font, (GEN - genislik(font, s, 0, -1)) / 2, taban, s, c, alfa); }

size_t harfGeri(const char *s, size_t b) { while (b > 0 && ((uint8_t)s[b] & 0xC0) == 0x80) b--; return b; }   // harfi ortadan bölme

const int SATIR_MAX = 160;
void kopya(char *d, const char *s, size_t n) {
  if (n >= SATIR_MAX) n = harfGeri(s, SATIR_MAX - 1);
  memcpy(d, s, n);
  d[n] = 0;
}
// Tek satıra sığdırır: bastan = sonu "…" ile kesilir, değilse kelime başından başı kesilir
void sigdir(const char *s, int en, bool bastan, char *o) {
  if (genislik(1, s, 0, -1) <= en) { kopya(o, s, strlen(s)); return; }
  int uc = genislik(1, "…", 0, -1);
  size_t n = strlen(s);
  if (bastan) {
    const char *p = s;
    int w = uc;
    size_t b = 0;
    while (*p) {
      const NGlif *g = glif(&F_YAZI, harfKodu(p));
      w += g ? g->adv8 >> 3 : 0;
      if (w > en) break;
      b = p - s;
    }
    if (b > SATIR_MAX - 4) b = harfGeri(s, SATIR_MAX - 4);
    while (b > 0 && s[b - 1] == ' ') b--;
    memcpy(o, s, b);
    strcpy(o + b, "…");
    return;
  }
  size_t a = n > 90 ? n - 90 : 0;
  while (a < n && ((uint8_t)s[a] & 0xC0) == 0x80) a++;
  size_t ilk = a;
  while (a < n) {                                    // önce kelime başları
    if ((a == 0 || s[a - 1] == ' ') && genislik(1, s + a, 0, -1) + uc <= en) break;
    a++;
  }
  if (a >= n) {                                      // tek uzun kelime: harften kesilir
    a = ilk;
    while (a < n && genislik(1, s + a, 0, -1) + uc > en) { a++; while (a < n && ((uint8_t)s[a] & 0xC0) == 0x80) a++; }
  }
  strcpy(o, "…");
  kopya(o + strlen(o), s + a, n - a);
}
// Kelimeden bölerek satırlara ayırır, sığmayan kelimeyi harften böler. Son (ya da istenen) sayfanın iki satırını verir.
int sayfaAl(const char *s, int *bas, int *son, int hedef = -1) {
  int n = 0, i = 0, a, bosluk = -1, w = 0;
  auto ver = [&](int x, int y) {
    while (y > x && s[y - 1] == ' ') y--;
    if (y <= x) return;
    if (hedef >= 0 && n / 2 != hedef) { n++; return; }
    if (!(n & 1)) bas[1] = son[1] = 0;
    bas[n & 1] = x; son[n & 1] = y; n++;
  };
  bas[0] = son[0] = bas[1] = son[1] = 0;
  while (s[i] == ' ') i++;
  a = i;
  while (s[i]) {
    const char *p = s + i;
    const NGlif *g = glif(&F_YAZI, harfKodu(p));
    if (s[i] == ' ') bosluk = i;
    w += g ? g->adv8 >> 3 : 0;
    if (w > EN && s[i] != ' ' && i > a) {
      int k = bosluk > a ? bosluk : i;
      ver(a, k);
      while (s[k] == ' ') k++;
      a = i = k; bosluk = -1; w = 0;
      continue;
    }
    i = (int)(p - s);
  }
  ver(a, i);
  return n ? (n - 1) / 2 : 0;
}

// ---- konuşma yazısı: gövdenin altında ortalı, ikişer satırlık sayfalar. Satır büyürken yumuşakça ortaya kayar; sayfa dolunca eskisi yukarı
// kayıp söner, yenisi harf harf belirir. Üst satır karşı tarafın son sözü (kendi renginin sönüğünde).
enum Kim : uint8_t { K_YOK, K_ARA, K_SEN, K_NOVA, K_NOT };
struct Yazi {
  char sat[2][SATIR_MAX], em[2][SATIR_MAX], ust[SATIR_MAX], ilk[24], ustIlk[24], bil[SATIR_MAX];
  Kim kim, eKim, ustKim;
  uint64_t oz, ustOz;
  int sayfa, harfN[2];
  float gor, ea, ua, bilA, x[2], ex[2];               // x: satırların sol başı
};
Yazi *Y = nullptr;

uint64_t ozet(const char *s) {
  uint64_t h = 1469598103934665603ull;
  while (*s) { h ^= (uint8_t)*s++; h *= 1099511628211ull; }
  return h;
}
int harfSay(const char *s) { int n = 0; for (; *s; s++) n += ((uint8_t)*s & 0xC0) != 0x80; return n; }
void ilkAl(char *d, const char *s) {                 // sözün ilk 5 harfi: aynı söz mü büyüyor, yenisi mi başladı
  int n = 0, i = 0;
  while (s[i] && i < 22) { if (((uint8_t)s[i] & 0xC0) != 0x80 && ++n > 5) break; d[i] = s[i]; i++; }
  d[i] = 0;
}
bool devami(const char *s, const char *ilk) { return ilk[0] && !strncmp(s, ilk, strlen(ilk)); }

// Ekranda gösterilecek sözler: Nova'nın son sözü, kullanıcının son sözü ve bir öncekisi (-1: yok)
struct Secim { int nova = -1, kul = -1, kulOnce = -1; bool novaBuyuk = false; };
Secim sec(const Veri &v) {
  Secim s;
  int son = -1;
  for (int i = v.sohbet ? v.sohbetN - 1 : -1; i >= 0; i--) {
    if (!v.sohbet[i].s || !v.sohbet[i].s[0]) continue;
    if (son < 0) son = i;
    if (v.sohbet[i].kim) { if (s.nova < 0) s.nova = i; }
    else if (s.kul < 0) s.kul = i;
    else if (s.kulOnce < 0) s.kulOnce = i;
  }
  // Kullanıcı Nova konuşurken araya bir şey söylerse ("hı hı") ekran ona atlamaz, Nova'nın sözü akmaya devam eder
  s.novaBuyuk = s.nova >= 0 && (s.nova == son || v.novaOnde);
  return s;
}

uint16_t kimRenk(Kim k) { return k == K_SEN ? yazSen : k == K_NOVA ? yazNova : ARA; }

void sozCiz(const Veri &v, float dt) {
  const float goster = sinir(1 - G->uy * 2.2f);
  const bool dus = v.durum == DUSUNUYOR, sohbet = dus || v.durum == DINLIYOR || v.durum == KONUSUYOR;
  const bool bildirim = v.bildirim && *v.bildirim;
  char mt[96], ut[128];
  int hedef = -1;                                    // -1: sözün son sayfası
  const char *m = "", *u = "";
  Kim kim = K_ARA, uk = K_ARA;
  if (sohbet) {
    const Secim sc = sec(v);
    const char *kul = sc.kul >= 0 ? v.sohbet[sc.kul].s : "", *nova = sc.nova >= 0 ? v.sohbet[sc.nova].s : "";
    if (dus || sc.novaBuyuk) {
      u = kul; uk = K_SEN;
      // Nova konuşurken araya kısa bir şey girdiyse soru da kalır, sığarsa yan yana
      if (sc.kul > sc.nova && sc.nova >= 0 && sc.kulOnce >= 0 && strlen(kul) <= 16) {
        int n = snprintf(ut, sizeof(ut), "%s · %s", v.sohbet[sc.kulOnce].s, kul);
        u = n < (int)sizeof(ut) && genislik(1, ut, 0, -1) <= EN ? ut : v.sohbet[sc.kulOnce].s;
      }
    }
    if (dus) {
      m = UI_TR("Düşünüyorum", "Thinking");
      if (v.etkinlik && *v.etkinlik) {
        snprintf(mt, sizeof(mt), "%s", v.etkinlik);
        size_t n = strlen(mt);
        while (n && ((uint8_t)mt[n] & 0xC0) == 0x80) mt[n--] = 0;             // snprintf harfi ortadan kesmiş olabilir
        if (mt[0] >= 'a' && mt[0] <= 'z' && (UI_ENGLISH || mt[0] != 'i')) mt[0] -= 32;
        m = mt;
      }
    } else if (sc.novaBuyuk) { m = nova; kim = K_NOVA; }
    else if (sc.kul >= 0) { m = kul; kim = K_SEN; u = nova; uk = K_NOVA; }
    else m = v.baglaniyor ? UI_TR("Konuşabilirsin", "Go ahead") : UI_TR("Dinliyorum", "Listening");
    if (v.baglaniyor) { u = UI_TR("Bağlanıyor…", "Connecting…"); uk = K_ARA; }
  } else if (v.durum == GUNCELLEME) {
    snprintf(mt, sizeof(mt), UI_TR("Güncelleniyor, %%%d", "Updating, %d%%"), v.ota < 0 ? 0 : v.ota > 100 ? 100 : v.ota);
    m = mt;
  } else if (v.durum == PIL_BITTI) m = UI_TR("Pil bitti", "Battery empty");
  else if (v.durum == WIFI) m = UI_TR("WiFi aranıyor", "Finding WiFi");
  else if (v.durum == BAGLANIYOR) m = UI_TR("Bağlanıyor", "Connecting");
  else if (v.durum == ACILIS) m = UI_TR("Açılıyor", "Starting");
  if (bildirim && v.durum != UYKU) {
    if (sohbet) { u = v.bildirim; uk = K_NOT; }
    else {                                           // açılış ve bakım notu uzunsa sayfaları sırayla gösterilir
      m = v.bildirim;
      int b[2], s[2], n = sayfaAl(m, b, s) + 1;
      hedef = (int)(v.t / 4) % n;
    }
  }

  Yazi &y = *Y;
  if (v.durum != UYKU) {
    uint64_t oz = ozet(m);
    bool yeni = kim != y.kim || !devami(m, y.ilk);
    if (yeni || oz != y.oz || (hedef >= 0 && hedef != y.sayfa)) {
      int bas[2], son[2], sayfa = sayfaAl(m, bas, son, hedef);
      if (hedef >= 0) sayfa = hedef;
      if (yeni || sayfa != y.sayfa) {                // eski sayfa yukarı kayıp söner
        bool dolu = y.kim != K_YOK;
        memcpy(y.em, y.sat, sizeof(y.em));
        memcpy(y.ex, y.x, sizeof(y.ex));
        y.x[0] = y.x[1] = -1;
        y.eKim = y.kim;
        y.ea = dolu ? sinir(y.gor / 3) : 0;
        y.gor = -4;
      }
      for (int i = 0; i < 2; i++) { kopya(y.sat[i], m + bas[i], son[i] - bas[i]); y.harfN[i] = harfSay(y.sat[i]); }
      y.sayfa = sayfa; y.kim = kim; y.oz = oz;
      ilkAl(y.ilk, m);
    }
    uint64_t uo = ozet(u) ^ uk;
    if (uo != y.ustOz) {
      if (uk != y.ustKim || !devami(u, y.ustIlk)) y.ua = 0;
      sigdir(u, EN, uk == K_NOT, y.ust);
      ilkAl(y.ustIlk, u);
      y.ustOz = uo; y.ustKim = uk;
    }
  }
  const int uz = y.harfN[0] + y.harfN[1];
  float hiz = (uz - y.gor) * 7;
  y.gor += (hiz > 36 ? hiz : 36) * dt;
  if (y.gor > uz + 4) y.gor = uz + 4;
  y.ea = y.ea > dt * 6 ? y.ea - dt * 6 : 0;
  y.ua = lav::yaklas(y.ua, 1, 7, dt);
  if (goster <= 0.01f) { if (v.durum == UYKU) { y.kim = K_YOK; y.ilk[0] = 0; y.gor = 0; y.ustOz = 0; y.ustIlk[0] = 0; } return; }

  auto orta = [](const char *s) { return (GEN - genislik(1, s, 0, -1)) / 2; };
  for (int i = 0; i < 2; i++) {
    float h = (float)orta(y.sat[i]);
    y.x[i] = y.x[i] < 0 || !y.sat[i][0] ? (y.sat[i][0] ? h : -1) : lav::yaklas(y.x[i], h, 9, dt);
  }
  if (y.ust[0]) yaz(1, orta(y.ust), UST_Y + (int)(5 * (1 - y.ua) * (1 - y.ua) + .5f), y.ust,
                    y.ustKim == K_SEN ? sonSen : y.ustKim == K_NOVA ? sonNova : y.ustKim == K_NOT ? KEMIK : GRI, goster * y.ua);
  if (y.ea > 0) for (int i = 0; i < 2; i++) if (y.em[i][0]) yaz(1, (int)(y.ex[i] + .5f), SOZ_Y + i * ADIM - (int)(6 * (1 - y.ea) + .5f), y.em[i], kimRenk(y.eKim), y.ea * y.ea * goster);
  int n = 0;
  for (int i = 0; i < 2; i++) {
    const char *s = y.sat[i];
    int x = (int)(y.x[i] + .5f);
    for (; *s; n++) { int k = harfKodu(s); x = harf(&F_YAZI, x, SOZ_Y + i * ADIM, k, kimRenk(y.kim), (int)(sinir((y.gor - n) / 4) * goster * 256)); }
  }
  if (dus && v.etkinlik && *v.etkinlik && v.etkinlikSn >= 0 && !y.sat[1][0]) {
    char s[24];
    snprintf(s, sizeof(s), UI_TR("%d saniye", v.etkinlikSn == 1 ? "%d second" : "%d seconds"), v.etkinlikSn);
    yaz(1, orta(s), SOZ_Y + ADIM, s, GRI, goster * sinir((y.gor - uz) / 4));
  }
}

const char *const GUN_TR[7] = {"Paz", "Pzt", "Sal", "Çar", "Per", "Cum", "Cmt"};
const char *const AY_TR[12] = {"Oca", "Şub", "Mar", "Nis", "May", "Haz", "Tem", "Ağu", "Eyl", "Eki", "Kas", "Ara"};
const char *const GUN_EN[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
const char *const AY_EN[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
const char *const *const GUN = UI_TR(GUN_TR, GUN_EN);
const char *const *const AY = UI_TR(AY_TR, AY_EN);

void uykuCiz(const Veri &v, float dt) {
  float a = sinir(G->uy * 2.2f - 1.2f);
  bool b = v.durum == UYKU && v.bildirim && *v.bildirim;
  if (b) sigdir(v.bildirim, EN, true, Y->bil);
  Y->bilA = lav::yaklas(Y->bilA, b ? 1 : 0, 6, dt);
  if (a <= 0) return;
  char s[40];
  if (v.saat >= 0 && v.ay >= 1 && v.ay <= 12) {
    snprintf(s, sizeof(s), "%s %d %s", GUN[(v.haftaGunu % 7 + 7) % 7], v.gun, AY[v.ay - 1]);
    ortala(1, TARIH_Y, s, GRI, a);
  }
  float k = a * sinir(1 - Y->bilA * 2);
  if (k > 0) {
    char h[SATIR_MAX];
    sigdir(v.bootIpucu ? UI_TR("BOOT'a bas", "Press BOOT") : v.hava ? v.hava : "", 112, true, h);
    yaz(1, SOL, ALT_Y, h, GRI, k);
    if (v.pil >= 0) {
      snprintf(s, sizeof(s), UI_TR("%%%d", "%d%%"), v.pil > 100 ? 100 : v.pil);
      yaz(1, GEN - SOL - genislik(1, s, 0, -1), ALT_Y, s, v.pil <= 15 ? R565(248, 113, 113) : GRI, k);
    }
  }
  if (Y->bilA > .5f) ortala(1, ALT_Y, Y->bil, KEMIK, a * sinir(Y->bilA * 2 - 1));
}

// Yazı rengi: kişinin rengi önce kendi tonunda parlar, sonra zeminde okunana kadar açılır (göreli parlaklık en az 0,3)
void yaziRengi(uint32_t renk, uint16_t *parlak, uint16_t *sonuk) {
  float c[3], r[3], e = 1;
  for (int i = 0; i < 3; i++) { c[i] = (renk >> (16 - 8 * i)) & 255; if (c[i] > e) e = c[i]; }
  for (float &q : c) q *= 255 / e;
  for (float k = 0;; k += .04f) {
    float p = 0;
    static const float AG[3] = {.2126f, .7152f, .0722f};
    for (int i = 0; i < 3; i++) { r[i] = c[i] + (255 - c[i]) * k; p += AG[i] * powf(r[i] / 255, 2.2f); }
    if (p >= .3f || k >= 1) break;
  }
  int q[3], z[3];
  for (int i = 0; i < 3; i++) { q[i] = r[i] > 255 ? 255 : (int)r[i]; z[i] = (int)(lav::ZEMIN[i] + (q[i] - lav::ZEMIN[i]) * .62f); }
  *parlak = R565(q[0], q[1], q[2]);
  *sonuk = R565(z[0], z[1], z[2]);
}

}  // namespace

void renkler(uint32_t sen, uint32_t nova) {
  sen &= 0xFFFFFF;
  nova &= 0xFFFFFF;
  if (sen == rkSen && nova == rkNova) return;
  rkSen = sen;
  rkNova = nova;
  yaziRengi(sen, &yazSen, &sonSen);
  yaziRengi(nova, &yazNova, &sonNova);
  if (G) G->renkler(sen, nova);
}

bool hareketli() { return G && ((G->eh > 0 && G->eh < 1) || (G->eh == 0 && G->uy < 0.98f)); }

int yaziGenislik(int font, const char *s, int aralik, int bayt) { return genislik(font, s, aralik, bayt); }

size_t temizle(const char *src, char *out, size_t cap, bool bosBasla) {
  size_t n = 0;
  if (!cap) return 0;
  bool bosluk = bosBasla;
  const uint8_t *p = (const uint8_t *)(src ? src : "");
  while (*p && n + 5 < cap) {
    uint8_t c = *p;
    if (c < 0x80) {
      p++;
      if (c == '\n' || c == '\r' || c == '\t') c = ' ';
      if (c < 0x20 || c == 0x7F) continue;
      if (c == ' ') {
        if (!bosluk) out[n++] = ' ';
        bosluk = true;
      } else {
        out[n++] = (char)c;
        bosluk = false;
      }
      continue;
    }
    int len = (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 0;
    if (!len) { p++; continue; }                 // yarım ya da bozuk bayt
    int i = 1;
    while (i < len && (p[i] & 0xC0) == 0x80) i++;
    if (i < len) { p += i; continue; }
    uint32_t cp = c & (len == 2 ? 0x1F : len == 3 ? 0x0F : 0x07);
    for (i = 1; i < len; i++) cp = (cp << 6) | (p[i] & 0x3F);
    if (cp == 0xA0) {                             // bölünmez boşluk
      if (!bosluk) out[n++] = ' ';
      bosluk = true;
    } else if (len <= 3 && cp >= 0xA0 && cp < 0x2100) {
      memcpy(out + n, p, len);
      n += len;
      bosluk = false;
    }
    p += len;
  }
  out[n] = 0;
  return n;
}

void ekle(char *buf, size_t maxLen, const char *src, int *vurgu, char *gecici, size_t gcap) {
  size_t len = strlen(buf);
  size_t n = temizle(src, gecici, gcap, len == 0 || buf[len - 1] == ' ');
  if (n > maxLen) {                               // tek parça bile sığmıyor: sonunu tut
    size_t a = n - maxLen / 2;
    while (a < n && ((uint8_t)gecici[a] & 0xC0) == 0x80) a++;
    memmove(gecici, gecici + a, n - a + 1);
    n -= a;
    len = 0;
    buf[0] = 0;
  }
  if (len + n > maxLen) {
    size_t kes = len + n - maxLen + maxLen / 4;   // biraz fazlası: her eklemede kırpılmasın
    if (kes > len) kes = len;
    while (kes < len && buf[kes] != ' ') kes++;
    while (kes < len && buf[kes] == ' ') kes++;
    memmove(buf, buf + kes, len - kes + 1);
    len -= kes;
  }
  if (vurgu) *vurgu = (int)len;
  memcpy(buf + len, gecici, n + 1);
}

void ciz(uint16_t *tampon, const Veri &v) {
  T = tampon;
  uint32_t t0 = saat ? saat() : 0;
  if (!Y) {                                          // ilk kare: tek parça (~105 KB), kartta malloc bu boyu PSRAM'e koyar
    struct Bellek { lav::Govde g; Yazi y; };
    void *b = calloc(1, sizeof(Bellek));
    if (b) {
      Bellek *m = new (b) Bellek();
      G = &m->g;
      Y = &m->y;
      G->kur();
      if (v.durum != UYKU) { G->uy = 0; G->eh = G->er = 1; }    // açılışta saatten akma geçişi yok
    }
    uint32_t a = rkSen, n = rkNova;
    rkSen = rkNova = 0xFFFFFFFF;
    renkler(a == 0xFFFFFFFF ? RENK_SEN : a, n == 0xFFFFFFFF ? RENK_NOVA : n);
  }
  typedef uint32_t __attribute__((__may_alias__)) u32a;   // iki piksel bir yazışta (tampon 4 bayta hizalı)
  u32a *p = (u32a *)T;
  for (int i = 0; i < GEN * YUK / 2; i++) p[i] = (uint32_t)ZEMIN * 0x00010001u;
  if (!Y) return;

  static float onT = -1;
  static int onDk = -2;
  float dt = onT < 0 ? .05f : v.t - onT;             // v.t saatte bir başa döner
  if (dt < 0) dt = .05f;
  if (dt > .2f) dt = .2f;
  onT = v.t;
  uint32_t t1 = saat ? saat() : 0, t2;

  {
    char s[12];
    if (v.saat >= 0) snprintf(s, sizeof(s), "%02d:%02d", v.saat % 100, v.dakika % 100);
    else snprintf(s, sizeof(s), "--:--");
    int dk = v.saat >= 0 ? v.saat * 60 + v.dakika : -1, sx = (GEN - genislik(0, s, 0, -1)) / 2;
    if (dk != onDk) {
      onDk = dk;
      G->saatBasla();
      const char *q = s;
      for (int x = sx; *q;) {
        const NGlif *g = glif(&F_SAAT, harfKodu(q));
        if (!g) continue;
        const uint8_t *b = F_SAAT.bmp + g->ofs;
        for (int yy = 0, i = 0; yy < g->h; yy++)
          for (int xx = 0; xx < g->w; xx++, i++) {
            int o = (i & 1) ? (b[i >> 1] & 15) : (b[i >> 1] >> 4);
            if (o) G->saatNokta(x + g->xo + xx, SAAT_Y + g->yo + yy, o);
          }
        x += g->adv8 >> 3;
      }
      G->saatBitir();
    }
    lav::Hal h = v.durum == UYKU ? lav::H_UYKU : v.durum == DINLIYOR ? lav::H_DINLE : v.durum == DUSUNUYOR ? lav::H_DUSUN
               : v.durum == KONUSUYOR ? lav::H_KONUS : v.durum == GUNCELLEME ? lav::H_OTA : v.durum == PIL_BITTI ? lav::H_PIL : lav::H_ACILIS;
    G->hareket(h, sinir(v.mik), sinir(v.ses), v.baglaniyor, v.ota < 0 ? 0 : v.ota > 100 ? 100 : v.ota, dt);
    bool gecis = G->er > 0 && G->er < 1;
    G->alanKur(gecis);
    G->isikKur();
    G->boya(T, gecis);
    t2 = saat ? saat() : 0;
    float net = 1 - lav::yum(0, .16f, G->er);        // net rakam erimiş alana karışarak devreder
    if (net > 0) yaz(0, sx, SAAT_Y, s, SAATR, net);
  }
  uykuCiz(v, dt);
  sozCiz(v, dt);
  if (saat) { olcum.zemin = t1 - t0; olcum.sekil = t2 - t1; olcum.yazi = saat() - t2; }
}

}  // namespace ekran
