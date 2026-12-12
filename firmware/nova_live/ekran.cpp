#include "ekran.h"
#include "yazitipleri.h"
#include "config.h"
#include <math.h>
#include <string.h>
#include <stdio.h>

namespace ekran {

#define R565(r, g, b) (uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3))

uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) { return R565(r, g, b); }

uint32_t (*saat)() = nullptr;
CizimOlcum olcum;

namespace {

// Nova Aurora paleti (160x128 OLED koyu zemin + turuncu Nova / lila kullanıcı)
const uint16_t ZEMIN          = R565(0x03, 0x03, 0x07);
const uint16_t TURUNCU        = R565(0xFF, 0x6B, 0x1A);
const uint16_t TURUNCU_ACIK   = R565(0xFF, 0xB8, 0x6C);
const uint16_t TURUNCU_CEK    = R565(0xFF, 0xDC, 0x94);
const uint16_t TURUNCU_KOYU   = R565(0xEA, 0x58, 0x0C);
const uint16_t YAZI_NOVA      = R565(0xFF, 0xF3, 0xE6);
const uint16_t YAZI_NOVA_YENI = R565(0xFF, 0xD8, 0xA8);
const uint16_t LILA           = R565(0xA8, 0x55, 0xF7);
const uint16_t LILA_ACIK      = R565(0xD8, 0xB4, 0xFE);
const uint16_t LILA_CEK       = R565(0xE9, 0xD5, 0xFF);
const uint16_t LILA_KOYU      = R565(0x7E, 0x22, 0xCE);
const uint16_t YAZI_SEN       = R565(0xC0, 0x84, 0xFC);
const uint16_t YAZI_SEN_YENI  = R565(0xF3, 0xE8, 0xFF);
const uint16_t MAG            = R565(0xEC, 0x48, 0x99);
const uint16_t SAATR          = R565(0xF5, 0xEF, 0xEA);
const uint16_t SONUK          = R565(0x94, 0xA3, 0xB8);
const uint16_t GRI_ALT        = R565(0x64, 0x74, 0x8B);
const uint16_t KIRMIZI        = R565(0xF8, 0x71, 0x71);
const uint16_t KIRMIZI_ACIK   = R565(0xFC, 0xA5, 0xA5);
const uint16_t YUVA           = R565(0x1E, 0x1B, 0x2E);

const float DERECE = 0.01745329f;
uint16_t *T = nullptr;

inline float sinir(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }

inline float aciDerece(float dx, float dy) {
  float y = dx, x = -dy;
  float ax = fabsf(x), ay = fabsf(y);
  float mx = ax > ay ? ax : ay, mn = ax > ay ? ay : ax;
  if (mx == 0) return 0;
  float z = mn / mx, z2 = z * z;
  float a = z * (0.9998660f + z2 * (-0.3302995f + z2 * (0.1801410f + z2 * (-0.0851330f + z2 * 0.0208351f))));
  if (ay > ax) a = 1.57079633f - a;
  if (x < 0) a = 3.14159265f - a;
  if (y < 0) a = -a;
  float d = a * 57.2957795f;
  return d < 0 ? d + 360.0f : d;
}

inline float sar360(float v) {
  v -= 360.0f * floorf(v * (1.0f / 360.0f));
  return v >= 360.0f ? v - 360.0f : v;
}

inline uint16_t karis(uint16_t a, uint16_t b, int k) {      // k: 0 -> a, 256 -> b
  int ar = a >> 11, ag = (a >> 5) & 63, ab = a & 31;
  int br = b >> 11, bg = (b >> 5) & 63, bb = b & 31;
  int r = ar + (((br - ar) * k) >> 8), g = ag + (((bg - ag) * k) >> 8), bl = ab + (((bb - ab) * k) >> 8);
  return (uint16_t)((r << 11) | (g << 5) | bl);
}

inline void boya(int x, int y, uint16_t c, int k) {
  if ((unsigned)x >= (unsigned)GEN || (unsigned)y >= (unsigned)YUK || k <= 0) return;
  uint16_t &p = T[y * GEN + x];
  p = k >= 256 ? c : karis(p, c, k);
}

// Doygun toplamsal karıştırma (aurora parıltısı ve üst üste binen renkler için)
inline void ekleBoya(int x, int y, uint16_t c, int k) {
  if ((unsigned)x >= (unsigned)GEN || (unsigned)y >= (unsigned)YUK || k <= 0) return;
  uint16_t &p = T[y * GEN + x];
  int cr = (c >> 11) & 31, cg = (c >> 5) & 63, cb = c & 31;
  int pr = (p >> 11) & 31, pg = (p >> 5) & 63, pb = p & 31;
  int r = pr + ((cr * k) >> 8); if (r > 31) r = 31;
  int g = pg + ((cg * k) >> 8); if (g > 63) g = 63;
  int b = pb + ((cb * k) >> 8); if (b > 31) b = 31;
  p = (uint16_t)((r << 11) | (g << 5) | b);
}

void dolu(int x, int y, int w, int h, uint16_t c) {
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > GEN) w = GEN - x;
  if (y + h > YUK) h = YUK - y;
  for (int j = 0; j < h; j++)
    for (int i = 0; i < w; i++) T[(y + j) * GEN + x + i] = c;
}

// Xiaolin-Wu benzeri yumuşak toplamsal çizgi parçası
void cizgiAA(float x0, float y0, float x1, float y1, uint16_t c, int alpha) {
  if (alpha <= 0) return;
  bool dik = fabsf(y1 - y0) > fabsf(x1 - x0);
  if (dik) {
    float tmp = x0; x0 = y0; y0 = tmp;
    tmp = x1; x1 = y1; y1 = tmp;
  }
  if (x0 > x1) {
    float tmp = x0; x0 = x1; x1 = tmp;
    tmp = y0; y0 = y1; y1 = tmp;
  }
  float dx = x1 - x0, dy = y1 - y0;
  float egim = dx > 1e-4f ? dy / dx : 0.0f;
  int xs = (int)floorf(x0 + 0.5f), xe = (int)floorf(x1 + 0.5f);
  float y = y0 + egim * (xs - x0);
  for (int x = xs; x <= xe; x++, y += egim) {
    int a = (x == xs || x == xe) ? (alpha >> 1) : alpha;
    if (a <= 0) continue;
    int iy = (int)floorf(y);
    float f = y - iy;
    int a0 = (int)((1.0f - f) * a), a1 = (int)(f * a);
    if (dik) { ekleBoya(iy, x, c, a0); ekleBoya(iy + 1, x, c, a1); }
    else     { ekleBoya(x, iy, c, a0); ekleBoya(x, iy + 1, c, a1); }
  }
}

// ---- Katmanlı çizim (2.9.29) ----
// Aurora parıltıları ve akışkan kabukların dolgusu eskiden her katmanda her pikseli PSRAM'deki karede
// oku-değiştir-yaz yapıyordu (çift konuşmada ~6.000 piksel x 5 katman; kartta 43-69 ms/kare). Şimdi satır satır:
// karedeki satır yığındaki (iç RAM) bir tampona alınır, o satıra düşen bütün katmanlar orada toplanır, satır
// kareye bir kez yazılır. Toplamsal karıştırma (ekleBoya) eksi olmayan katkıların doygun toplamı olduğu için
// sıra önemsiz: çıktı eskisiyle birebir aynı (t_ekran 9'da 6 ekran düzeninde 2.400 karenin özeti). Kontur
// çizgileri (birkaç yüz piksel) eskisi gibi doğrudan karede. Katkısı 0'a yuvarlanan pikseller atlanır
// (k <= 4: 5/6 bitlik kanallara (31*4)>>8 = 0 ekler).
const int SEKIL_N = 40;
struct AuraK { float cx, cy, r; uint16_t cIn, cMid; int maxA; int y0, y1; };
struct SekilK {
  float vx[SEKIL_N], vy[SEKIL_N];
  uint16_t fillC, strokeC;
  int fillA, strokeA;
  int y0, y1;                       // dolgunun satırları (fillA > 0 ise)
  int ekR, ekG, ekB;                // dolgunun piksel başına katkısı (sabit renk ve saydamlık)
  float maxY;                       // en alttaki köşe (kontur çizgisi bir satır aşağı taşabilir)
};

inline void satirEkle(uint16_t *row, int x, uint16_t c, int k) {
  if ((unsigned)x >= (unsigned)GEN || k <= 4) return;
  uint16_t &p = row[x];
  int cr = (c >> 11) & 31, cg = (c >> 5) & 63, cb = c & 31;
  int pr = (p >> 11) & 31, pg = (p >> 5) & 63, pb = p & 31;
  int r = pr + ((cr * k) >> 8); if (r > 31) r = 31;
  int g = pg + ((cg * k) >> 8); if (g > 63) g = 63;
  int b = pb + ((cb * k) >> 8); if (b > 31) b = 31;
  p = (uint16_t)((r << 11) | (g << 5) | b);
}

struct Katman {
  static const int AURA_EN = 4, SEKIL_EN = 2;
  AuraK a[AURA_EN];
  SekilK s[SEKIL_EN];
  int na = 0, ns = 0;

  // Karekök olmadan hızlı radyal aurora parıltısı (maxA: 0..256)
  void aura(float cx, float cy, float r, uint16_t cIn, uint16_t cMid, int maxA) {
    if (r <= 0.5f || maxA <= 0 || na >= AURA_EN) return;
    AuraK &A = a[na++];
    A.cx = cx; A.cy = cy; A.r = r; A.cIn = cIn; A.cMid = cMid; A.maxA = maxA;
    A.y0 = (int)floorf(cy - r);
    A.y1 = (int)ceilf(cy + r);
    if (A.y0 < 0) A.y0 = 0;
    if (A.y1 >= YUK) A.y1 = YUK - 1;
  }

  // 3 + 5 loblu organik akışkan dış kabuk: içi hafif saydam dolgulu + yumuşak kenarlı kontur
  void sekil(float cx, float cy, float baseR, float amp, float t, float phase,
             uint16_t fillC, int fillA, uint16_t strokeC, int strokeA, float wobScale) {
    if (ns >= SEKIL_EN) return;
    SekilK &S = s[ns++];
    float minY = (float)YUK, maxY = -1.0f;
    for (int i = 0; i < SEKIL_N; i++) {
      float aci = i * (6.2831853f / SEKIL_N);
      float wob = sinf(aci * 3.0f + t * 3.1f + phase) * (0.6f + amp * 4.6f * wobScale)
                + cosf(aci * 5.0f - t * 2.3f + phase * 1.4f) * (0.35f + amp * 2.4f * wobScale);
      float rr = baseR + wob;
      S.vx[i] = cx + cosf(aci) * rr;
      S.vy[i] = cy + sinf(aci) * rr;
      if (S.vy[i] < minY) minY = S.vy[i];
      if (S.vy[i] > maxY) maxY = S.vy[i];
    }
    S.fillC = fillC; S.fillA = fillA; S.strokeC = strokeC; S.strokeA = strokeA;
    S.maxY = maxY;
    S.y0 = (int)ceilf(minY - 0.5f);
    S.y1 = (int)floorf(maxY - 0.5f);
    if (S.y0 < 0) S.y0 = 0;
    if (S.y1 >= YUK) S.y1 = YUK - 1;
    S.ekR = (((fillC >> 11) & 31) * fillA) >> 8;
    S.ekG = (((fillC >> 5) & 63) * fillA) >> 8;
    S.ekB = ((fillC & 31) * fillA) >> 8;
  }

  static void auraSatir(const AuraK &A, int y, uint16_t *row) {
    int x0 = (int)floorf(A.cx - A.r), x1 = (int)ceilf(A.cx + A.r);
    if (x0 < 0) x0 = 0;
    if (x1 >= GEN) x1 = GEN - 1;
    float r2 = A.r * A.r, invR2 = 1.0f / r2;
    float dy = y + 0.5f - A.cy, dy2 = dy * dy;
    if (dy2 >= r2) return;
    for (int x = x0; x <= x1; x++) {
      float dx = x + 0.5f - A.cx, d2 = dx * dx + dy2;
      if (d2 >= r2) continue;
      float u = 1.0f - d2 * invR2;
      float w = u * u;
      int k = (int)(w * A.maxA);
      if (k <= 4) continue;
      int mix = (int)(u * u * 256.0f);
      uint16_t col = (A.cIn == A.cMid) ? A.cIn : karis(A.cMid, A.cIn, mix);
      satirEkle(row, x, col, k);
    }
  }

  static void dolguSatir(const SekilK &S, int y, uint16_t *row) {
    if (S.fillA <= 0 || y < S.y0 || y > S.y1 || (!S.ekR && !S.ekG && !S.ekB)) return;
    float fy = y + 0.5f;
    float xs[SEKIL_N];
    int nx = 0;
    for (int i = 0; i < SEKIL_N; i++) {
      int j = (i + 1 == SEKIL_N) ? 0 : i + 1;
      float ay = S.vy[i], by = S.vy[j];
      if ((ay <= fy && by > fy) || (by <= fy && ay > fy)) {
        xs[nx++] = S.vx[i] + (fy - ay) * (S.vx[j] - S.vx[i]) / (by - ay);
      }
    }
    for (int i = 1; i < nx; i++) {
      float k = xs[i];
      int j = i - 1;
      while (j >= 0 && xs[j] > k) { xs[j + 1] = xs[j]; j--; }
      xs[j + 1] = k;
    }
    for (int i = 0; i + 1 < nx; i += 2) {
      int lx = (int)ceilf(xs[i] - 0.5f), rx = (int)floorf(xs[i + 1] - 0.5f);
      if (lx < 0) lx = 0;
      if (rx >= GEN) rx = GEN - 1;
      for (int x = lx; x <= rx; x++) {
        uint16_t &p = row[x];
        int r = ((p >> 11) & 31) + S.ekR; if (r > 31) r = 31;
        int g = ((p >> 5) & 63) + S.ekG; if (g > 63) g = 63;
        int b = (p & 31) + S.ekB; if (b > 31) b = 31;
        p = (uint16_t)((r << 11) | (g << 5) | b);
      }
    }
  }

  // Katmanların dokunabileceği en alt satır (2.9.30: yazı şeridi önbelleği bunun altında kalırsa kullanılır)
  int enAlt() const {
    int alt = -1;
    for (int i = 0; i < na; i++) if (a[i].y1 > alt) alt = a[i].y1;
    for (int i = 0; i < ns; i++) {
      int y = (int)floorf(s[i].maxY) + 1;          // Wu çizgisi floor(y) ve floor(y)+1 satırlarına yazar
      if (s[i].fillA > 0 && s[i].y1 > y) y = s[i].y1;
      if (y > alt) alt = y;
    }
    return alt;
  }

  void ciz() {
    uint32_t t0 = saat ? saat() : 0;
    int y0 = YUK, y1 = -1;
    for (int i = 0; i < na; i++) { if (a[i].y0 < y0) y0 = a[i].y0; if (a[i].y1 > y1) y1 = a[i].y1; }
    for (int i = 0; i < ns; i++)
      if (s[i].fillA > 0) { if (s[i].y0 < y0) y0 = s[i].y0; if (s[i].y1 > y1) y1 = s[i].y1; }
    uint16_t row[GEN];
    for (int y = y0; y <= y1; y++) {
      uint16_t *kareSatir = T + y * GEN;
      memcpy(row, kareSatir, sizeof(row));
      for (int i = 0; i < na; i++) if (y >= a[i].y0 && y <= a[i].y1) auraSatir(a[i], y, row);
      for (int i = 0; i < ns; i++) dolguSatir(s[i], y, row);
      memcpy(kareSatir, row, sizeof(row));
    }
    for (int i = 0; i < ns; i++) {
      const SekilK &S = s[i];
      if (S.strokeA <= 0) continue;
      for (int k = 0; k < SEKIL_N; k++) {
        int j = (k + 1 == SEKIL_N) ? 0 : k + 1;
        cizgiAA(S.vx[k], S.vy[k], S.vx[j], S.vy[j], S.strokeC, S.strokeA);
      }
    }
    na = ns = 0;
    if (saat) olcum.sekil += saat() - t0;
  }
};

// Tek katmanlık çizim (uyku, açılış, güncelleme, pil ekranları)
void aura(float cx, float cy, float r, uint16_t cIn, uint16_t cMid, int maxA) {
  Katman K;
  K.aura(cx, cy, r, cIn, cMid, maxA);
  K.ciz();
}

void halka(float cx, float cy, float rd, float ri, uint16_t c, float a0 = 0, float a1 = 360) {
  bool tam = a1 - a0 >= 359.9f;
  int x0 = (int)floorf(cx - rd - 1), x1 = (int)ceilf(cx + rd + 1);
  int y0 = (int)floorf(cy - rd - 1), y1 = (int)ceilf(cy + rd + 1);
  float dis2 = (rd + 0.5f) * (rd + 0.5f), ic2 = ri > 0.5f ? (ri - 0.5f) * (ri - 0.5f) : -1.0f;
  float acik = a1 - a0;
  for (int y = y0; y <= y1; y++) {
    if (y < 0 || y >= YUK) continue;
    for (int x = x0; x <= x1; x++) {
      if (x < 0 || x >= GEN) continue;
      float dx = x + 0.5f - cx, dy = y + 0.5f - cy, d2 = dx * dx + dy * dy;
      if (d2 > dis2 || d2 < ic2) continue;
      float d = sqrtf(d2);
      float k = sinir(rd - d + 0.5f);
      if (ri > 0) k *= sinir(d - ri + 0.5f);
      if (!tam && k > 0) {
        float rel = sar360(aciDerece(dx, dy) - a0);
        if (rel > acik) {
          float uzak = fminf(rel - acik, 360.0f - rel) * d * DERECE;
          k *= sinir(0.5f - uzak);
        } else {
          k *= sinir(fminf(rel, acik - rel) * d * DERECE + 0.5f);
        }
      }
      boya(x, y, c, (int)(k * 256));
    }
  }
}

void parcali(float cx, float cy, float rd, float ri, int n, float gen, const uint16_t *renk, float donus) {
  float adim = 360.0f / n;
  int x0 = (int)floorf(cx - rd - 1), x1 = (int)ceilf(cx + rd + 1);
  int y0 = (int)floorf(cy - rd - 1), y1 = (int)ceilf(cy + rd + 1);
  float dis2 = (rd + 0.5f) * (rd + 0.5f), ic2 = (ri - 0.5f) * (ri - 0.5f);
  for (int y = y0; y <= y1; y++) {
    if (y < 0 || y >= YUK) continue;
    for (int x = x0; x <= x1; x++) {
      if (x < 0 || x >= GEN) continue;
      float dx = x + 0.5f - cx, dy = y + 0.5f - cy, d2 = dx * dx + dy * dy;
      if (d2 > dis2 || d2 < ic2) continue;
      float d = sqrtf(d2);
      float k = sinir(rd - d + 0.5f) * sinir(d - ri + 0.5f);
      float aci = sar360(aciDerece(dx, dy) - donus + adim * 0.5f);
      int i = (int)(aci / adim);
      if (i >= n) i = n - 1;
      float sap = fabsf(aci - (i + 0.5f) * adim) * d * DERECE;
      k *= sinir(gen * 0.5f - sap + 0.5f);
      boya(x, y, renk[i], (int)(k * 256));
    }
  }
}

// ---- yazı
const NFont *const FONT[4] = {&F_SAAT, &F_YAZI, &F_ETIKET, &F_KUCUK};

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

int harf(const NFont *f, int kalem, int taban, int k, uint16_t c) {
  const NGlif *g = glif(f, k);
  if (!g) return kalem;
  int x = (kalem + 4) >> 3;
  const uint8_t *b = f->bmp + g->ofs;
  int i = 0;
  for (int yy = 0; yy < g->h; yy++)
    for (int xx = 0; xx < g->w; xx++, i++) {
      int a = (i & 1) ? (b[i >> 1] & 15) : (b[i >> 1] >> 4);
      if (a) boya(x + g->xo + xx, taban + g->yo + yy, c, a == 15 ? 256 : a * 17);
    }
  return kalem + g->adv8;
}

int yaz(int font, int x, int taban, const char *s, uint16_t c, int aralik = 0, int bayt = -1, int vurguBas = -1,
        uint16_t vurgu = 0, int basOfs = 0) {
  const NFont *f = FONT[font];
  const char *bas = s;
  int kalem = x * 8;
  while (*s && (bayt < 0 || s - bas < bayt)) {
    int ofs = (int)(s - bas) + basOfs;
    int k = harfKodu(s);
    kalem = harf(f, kalem, taban, k, (vurguBas >= 0 && ofs >= vurguBas) ? vurgu : c) + aralik * 8;
  }
  return (kalem + 4) >> 3;
}

int genislik(int font, const char *s, int aralik, int bayt) {
  const NFont *f = FONT[font];
  const char *bas = s;
  int w = 0, n = 0;
  while (*s && (bayt < 0 || s - bas < bayt)) {
    const NGlif *g = glif(f, harfKodu(s));
    if (g) { w += g->adv8 + aralik * 8; n++; }
  }
  return n ? (w - aralik * 8 + 4) >> 3 : 0;
}

void ortala(int font, int taban, const char *s, uint16_t c, int aralik = 0) {
  yaz(font, (GEN - genislik(font, s, aralik, -1)) / 2, taban, s, c, aralik);
}

void ortalaSpan(int font, int taban, const char *s, int len, uint16_t c) {
  int w = genislik(font, s, 0, len);
  int x0 = w <= 148 ? (GEN - w) / 2 : 6;
  yaz(font, x0, taban, s, c, 0, len);
}

int satirla(int font, const char *s, int maxW, int *bas, int *son, int en) {
  int n = 0;
  int satirBas = 0, i = 0, sonKelimeSonu = -1;
  int len = (int)strlen(s);
  while (satirBas < len && s[satirBas] == ' ') satirBas++;
  i = satirBas;
  while (i <= len) {
    bool bosluk = i == len || s[i] == ' ';
    if (bosluk) {
      int w = genislik(font, s + satirBas, 0, i - satirBas);
      if (w > maxW && sonKelimeSonu > satirBas) {
        int k = n % en;
        bas[k] = satirBas; son[k] = sonKelimeSonu; n++;
        satirBas = sonKelimeSonu;
        while (satirBas < len && s[satirBas] == ' ') satirBas++;
        sonKelimeSonu = -1;
        i = satirBas;
        continue;
      }
      sonKelimeSonu = i;
      if (i == len) break;
    }
    i++;
  }
  if (satirBas < len) {
    int k = n % en;
    bas[k] = satirBas; son[k] = len; n++;
  }
  int adet = n < en ? n : en;
  if (n > en) {
    int tb[8], ts[8];
    for (int j = 0; j < adet; j++) { tb[j] = bas[(n - adet + j) % en]; ts[j] = son[(n - adet + j) % en]; }
    for (int j = 0; j < adet; j++) { bas[j] = tb[j]; son[j] = ts[j]; }
  }
  return adet;
}

void tekSatir(int font, int x, int taban, const char *s, int maxW, uint16_t c, bool bastan) {
  int len = (int)strlen(s);
  if (genislik(font, s, 0, -1) <= maxW) { yaz(font, x, taban, s, c); return; }
  int ucW = genislik(font, "…", 0, -1);
  if (bastan) {
    int b = len;
    while (b > 0 && genislik(font, s, 0, b) + ucW > maxW) {
      b--;
      while (b > 0 && ((uint8_t)s[b] & 0xC0) == 0x80) b--;
    }
    int xe = yaz(font, x, taban, s, c, 0, b);
    yaz(font, xe, taban, "…", c);
  } else {
    int a = 0;
    while (a < len && genislik(font, s + a, 0, -1) + ucW > maxW) {
      a++;
      while (a < len && ((uint8_t)s[a] & 0xC0) == 0x80) a++;
    }
    int xe = yaz(font, x, taban, "…", c);
    yaz(font, xe, taban, s + a, c);
  }
}

void ortalaTekSatir(int font, int taban, const char *s, int maxW, uint16_t c, bool bastan) {
  int w = genislik(font, s, 0, -1);
  if (w <= maxW) { yaz(font, (GEN - w) / 2, taban, s, c); return; }
  tekSatir(font, (GEN - maxW) / 2, taban, s, maxW, c, bastan);
}

// ---- parçalar
void pilSimge(int x, int y, int yuzde, uint16_t c) {   // 12x6
  dolu(x, y, 10, 1, c); dolu(x, y + 5, 10, 1, c);
  dolu(x, y, 1, 6, c); dolu(x + 9, y, 1, 6, c);
  dolu(x + 10, y + 2, 1, 2, c);
  if (yuzde > 0) dolu(x + 2, y + 2, (6 * (yuzde > 100 ? 100 : yuzde) + 50) / 100, 2, yuzde <= 15 ? KIRMIZI : c);
}

const char *const GUN_TR[7] = {"PAZ", "PZT", "SAL", "ÇAR", "PER", "CUM", "CMT"};
const char *const AY_TR[12] = {"OCA", "ŞUB", "MAR", "NİS", "MAY", "HAZ", "TEM", "AĞU", "EYL", "EKİ", "KAS", "ARA"};
const char *const GUN_EN[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
const char *const AY_EN[12] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
const char *const *const GUN = UI_TR(GUN_TR, GUN_EN);
const char *const *const AY = UI_TR(AY_TR, AY_EN);
const char *const YUZDE = UI_TR("%%%d", "%d%%");

// ---- durumlar
void uyku(const Veri &v) {
  // Saat arkasında loş çift aura (y=74 üstünde kalır, saat yokken tarih şeridi boş olur)
  float br = sinf(v.t * 1.1f) * 2.5f;
  aura(74.0f, 44.0f, 25.0f + br, LILA, LILA_KOYU, 64);
  aura(88.0f, 46.0f, 23.0f - br, TURUNCU, TURUNCU_KOYU, 52);

  char s[16];
  if (v.saat >= 0) snprintf(s, sizeof(s), "%02d:%02d", v.saat, v.dakika);
  else snprintf(s, sizeof(s), "--:--");
  ortala(0, 66, s, SAATR, -1);

  if (v.saat >= 0 && v.ay >= 1 && v.ay <= 12) {
    char t[40];
    snprintf(t, sizeof(t), "%s · %d %s", GUN[v.haftaGunu % 7], v.gun, AY[v.ay - 1]);
    ortala(2, 86, t, LILA_ACIK, 1);
  }

  if (v.bildirim && *v.bildirim) {
    dolu(0, 104, GEN, 24, ZEMIN);
    ortalaTekSatir(3, 120, v.bildirim, 148, TURUNCU_ACIK, true);
    return;
  }

  if (v.bootIpucu) yaz(3, 7, 121, UI_TR("BOOT'a bas", "press BOOT"), SONUK);
  else if (v.hava && *v.hava) tekSatir(3, 7, 121, v.hava, 96, SONUK, true);

  if (v.pil >= 0) {
    char p[16];
    snprintf(p, sizeof(p), YUZDE, v.pil);
    int w = genislik(3, p, 0, -1);
    yaz(3, 137 - w, 121, p, TURUNCU_ACIK);
  }
  pilSimge(141, 115, v.pil, TURUNCU_ACIK);
}

// Konuşma ekranı: üstte sakin çekirdek + sese göre genişleyen akışkan kabuk, altta lirik kelime akışı
// ---- Yazı şeridi önbelleği (2.9.30) ----
// Konuşma ekranının yazılarının en üst satırı: sohbetYazi'deki çağrılar (taban 92 küçük, 108 etiket, 110 yazı,
// 124 küçük) ve yazı tiplerinin en yüksek harfi (yazitipleri.h'tan; yazı tipi yeniden üretilirse kendiliğinden).
int metinBas() {
  static int mb = -1;
  if (mb < 0) {
    auto ust = [](const NFont *f) {
      int m = 0;
      for (int k = 0; k <= f->son - f->ilk; k++) {
        const NGlif &g = f->g[k];
        if ((g.w || g.h) && g.yo < m) m = g.yo;
      }
      return m;
    };
    int a = 92 + ust(FONT[3]), b = 108 + ust(FONT[2]), c = 110 + ust(FONT[1]), d = 124 + ust(FONT[3]);
    mb = a;
    if (b < mb) mb = b;
    if (c < mb) mb = c;
    if (d < mb) mb = d;
    if (mb < 0) mb = 0;
    if (mb > YUK) mb = YUK;
  }
  return mb;
}

void zeminSatirlar(int y0, int y1) {
  typedef uint32_t __attribute__((__may_alias__)) u32a;
  uint32_t z2 = (uint32_t)ZEMIN * 0x00010001u;
  u32a *p = (u32a *)(T + y0 * GEN);
  for (int i = 0; i < (y1 - y0) * GEN / 2; i++) p[i] = z2;
}

uint16_t *seritKopya = nullptr;    // son çizilen şerit (PSRAM: kartta malloc 4 KB üstünü oraya koyar)
uint64_t seritAnahtar = 0;         // onun girdilerinin özeti (0: yok)

uint64_t fnv(uint64_t h, const void *p, size_t n) {
  const uint8_t *b = (const uint8_t *)p;
  for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 1099511628211ull; }
  return h;
}
uint64_t fnvYazi(uint64_t h, const char *s) {
  if (s) h = fnv(h, s, strlen(s));
  uint8_t son = 0xFF;                                // iki yazının birleşimi karışmasın
  return fnv(h, &son, 1);
}

// sohbetYazi'nin okuduğu her şeyin özeti: düşünüyor mu, not, etkinlik ve süresi, son iki dolu söz (kim + yazı)
uint64_t yaziAnahtari(const Veri &v, bool dus) {
  uint64_t h = 1469598103934665603ull;
  uint8_t d = dus ? 1 : 0;
  h = fnv(h, &d, 1);
  h = fnvYazi(h, v.bildirim);
  h = fnvYazi(h, v.etkinlik);
  h = fnv(h, &v.etkinlikSn, sizeof(v.etkinlikSn));
  int bulunan = 0;
  if (v.sohbet) {
    for (int i = v.sohbetN - 1; i >= 0 && bulunan < 2; i--) {
      if (v.sohbet[i].s && v.sohbet[i].s[0]) {
        h = fnv(h, &v.sohbet[i].kim, 1);
        h = fnvYazi(h, v.sohbet[i].s);
        bulunan++;
      }
    }
  }
  return h ? h : 1;
}

// Konuşma ekranının yazıları (son iki söz, alttaki not). Yalnızca metinBas() satırından aşağıya çizer.
void sohbetYazi(const Veri &v, bool dus) {
  // En alttaki kısa not ya da etkinlik ("searching… 4 s")
  char alt[96];
  alt[0] = 0;
  if (v.bildirim && *v.bildirim) snprintf(alt, sizeof(alt), "%s", v.bildirim);
  else if (dus && v.etkinlik && *v.etkinlik) {
    if (v.etkinlikSn >= 0) snprintf(alt, sizeof(alt), UI_TR("%s %d sn", "%s %d s"), v.etkinlik, v.etkinlikSn);
    else snprintf(alt, sizeof(alt), "%s", v.etkinlik);
  }
  if (alt[0]) {
    ortalaTekSatir(3, 124, alt, 148, (v.bildirim && *v.bildirim) ? TURUNCU_ACIK : LILA_ACIK, true);
  }

  // Son ve bir önceki dolu sözü bul
  int sonIdx = -1, oncekiIdx = -1;
  if (v.sohbet) {
    for (int i = v.sohbetN - 1; i >= 0; i--) {
      if (v.sohbet[i].s && v.sohbet[i].s[0]) {
        if (sonIdx < 0) sonIdx = i;
        else { oncekiIdx = i; break; }
      }
    }
  }

  if (sonIdx < 0) {
    if (!alt[0]) {
      ortala(2, 108, dus ? UI_TR("düşünüyorum…", "thinking…") : UI_TR("dinliyorum", "listening"), LILA_ACIK, 1);
    }
    return;
  }

  int bas[8], son[8];
  int k = satirla(1, v.sohbet[sonIdx].s, 148, bas, son, 8);
  if (k <= 0) return;

  if (dus && v.sohbet[sonIdx].kim == 0) {
    const char *kulSat = v.sohbet[sonIdx].s + bas[k - 1];
    int kulLen = son[k - 1] - bas[k - 1];
    ortalaSpan(3, 92, kulSat, kulLen, SONUK);
    ortala(1, 110, UI_TR("düşünüyorum…", "thinking…"), LILA_CEK, 0);
    return;
  }

  if (k >= 2) {
    ortalaSpan(3, 92, v.sohbet[sonIdx].s + bas[k - 2], son[k - 2] - bas[k - 2], SONUK);
  } else if (oncekiIdx >= 0) {
    ortalaTekSatir(3, 92, v.sohbet[oncekiIdx].s, 148, SONUK, false);
  }

  const char *sat = v.sohbet[sonIdx].s + bas[k - 1];
  int slen = son[k - 1] - bas[k - 1];
  int end = slen;
  while (end > 0 && sat[end - 1] == ' ') end--;
  int sonKelime = end;
  while (sonKelime > 0 && sat[sonKelime - 1] != ' ') sonKelime--;

  uint16_t bodyC = v.sohbet[sonIdx].kim == 0 ? YAZI_SEN : YAZI_NOVA;
  uint16_t headC = v.sohbet[sonIdx].kim == 0 ? YAZI_SEN_YENI : YAZI_NOVA_YENI;
  int w = genislik(1, sat, 0, slen);
  int x0 = w <= 148 ? (GEN - w) / 2 : 6;
  yaz(1, x0, 110, sat, bodyC, 0, slen, sonKelime, headC, 0);
}

void sohbetCiz(const Veri &v) {
  const float cx = 80.0f, cy = 41.0f;
  bool dus = v.durum == DUSUNUYOR;
  float mik = sinir(v.mik), ses = sinir(v.ses);
  bool hasUser = !dus && mik > 0.08f;
  bool hasNova = !dus && ses > 0.06f;
  float amp = mik > ses ? mik : ses;
  Katman K;                      // 2.9.29: katmanlar toplanır, K.ciz() ile satır satır çizilir

  if (dus) {
    float ang = v.t * 2.4f;
    K.aura(cx + cosf(ang) * 4.5f, cy + sinf(ang) * 3.0f, 16.0f, LILA_CEK, LILA, 185);
    K.aura(cx - cosf(ang) * 4.5f, cy - sinf(ang) * 3.0f, 15.0f, TURUNCU_CEK, TURUNCU, 175);
    K.sekil(cx, cy, 17.0f + sinf(v.t * 2.2f) * 1.5f, 0.18f, v.t, 0.0f,
            LILA, 18, LILA_ACIK, 100, 0.7f);
  } else if (hasUser && hasNova) {
    float dy = sinf(v.t * 1.6f) * 1.0f;
    K.aura(cx - 5.5f + sinf(v.t * 2.0f), cy + dy, 14.0f + mik * 2.0f, LILA_ACIK, LILA, 200);
    K.aura(cx + 5.5f + cosf(v.t * 1.8f), cy - dy, 14.0f + ses * 2.0f, TURUNCU_ACIK, TURUNCU, 200);
    K.aura(cx, cy, 11.0f + amp * 1.5f, MAG, MAG, 130);
    K.sekil(cx - 1.5f, cy, 16.0f + mik * 13.0f, mik, v.t, 0.0f,
            LILA, 28 + (int)(mik * 24), LILA_ACIK, 125 + (int)(mik * 95), 1.0f);
    K.sekil(cx + 1.5f, cy, 16.0f + ses * 13.0f, ses, v.t, 1.8f,
            TURUNCU, 28 + (int)(ses * 24), TURUNCU_ACIK, 125 + (int)(ses * 95), 1.0f);
  } else if (hasUser) {
    float dx = cosf(v.t * 1.5f) * 1.1f, dy = sinf(v.t * 1.8f) * 1.0f;
    K.aura(cx + dx, cy + dy, 15.0f + mik * 2.2f, LILA_CEK, LILA, 210);
    float rOut = 16.0f + mik * 14.0f;
    K.sekil(cx, cy, rOut, mik, v.t, 0.0f,
            LILA, 28 + (int)(mik * 26), LILA_ACIK, 130 + (int)(mik * 95), 1.0f);
    K.sekil(cx, cy, rOut + 4.5f, mik * 0.85f, v.t, 1.25f,
            0, 0, LILA, 45 + (int)(mik * 55), 1.1f);
  } else if (hasNova) {
    float dx = cosf(v.t * 1.6f) * 1.1f, dy = sinf(v.t * 1.9f) * 1.0f;
    K.aura(cx + dx, cy + dy, 15.0f + ses * 2.2f, TURUNCU_CEK, TURUNCU, 210);
    float rOut = 16.0f + ses * 14.0f;
    K.sekil(cx, cy, rOut, ses, v.t, 0.4f,
            TURUNCU, 28 + (int)(ses * 26), TURUNCU_ACIK, 130 + (int)(ses * 95), 1.0f);
    K.sekil(cx, cy, rOut + 4.5f, ses * 0.85f, v.t, 1.65f,
            0, 0, TURUNCU_ACIK, 45 + (int)(ses * 55), 1.1f);
  } else {
    float br = sinf(v.t * 1.6f) * 1.0f;
    K.aura(cx - 2.0f, cy, 15.0f + br, LILA, LILA_KOYU, 120);
    K.aura(cx + 2.0f, cy, 14.0f - br, TURUNCU, TURUNCU_KOYU, 85);
    K.sekil(cx, cy, 16.0f + br * 0.4f, 0.05f, v.t, 0.0f,
            LILA, 12, LILA_ACIK, 64, 0.5f);
  }

  // Yazı şeridi (2.9.30): yazılar METIN_BAS satırından aşağıda. Kabuklar oraya taşmıyorsa ve yazının girdileri
  // (sözler, not, düşünme) değişmediyse şerit önceki karenin kopyasından gelir; yazı her karede yeniden
  // çizilmez (kartta 5-28 ms sürüyordu). Taşıyorsa (çok yüksek seste dış kabuk) şerit eskisi gibi çizilir.
  int mb = metinBas();
  bool serit = K.enAlt() < mb;
  if (!serit) zeminSatirlar(mb, YUK);              // kabuklar şeride de çizecek: önce sil
  K.ciz();
  uint64_t an = yaziAnahtari(v, dus);
  size_t seritBayt = (size_t)(YUK - mb) * GEN * sizeof(uint16_t);
  if (serit && seritKopya && an == seritAnahtar) {
    memcpy(T + mb * GEN, seritKopya, seritBayt);
    olcum.serit = 1;
    return;
  }
  if (serit) zeminSatirlar(mb, YUK);
  sohbetYazi(v, dus);
  if (serit) {
    if (!seritKopya) seritKopya = (uint16_t *)malloc(seritBayt);     // metinBas() program boyunca sabit
    if (seritKopya) {
      memcpy(seritKopya, T + mb * GEN, seritBayt);
      seritAnahtar = an;
    }
  }
}

void acilis(const Veri &v, const char *yazi) {
  float ang = v.t * 2.8f;
  aura(80.0f + cosf(ang) * 12.0f, 54.0f + sinf(ang) * 8.0f, 24.0f, LILA_ACIK, LILA, 155);
  aura(80.0f - cosf(ang) * 12.0f, 54.0f - sinf(ang) * 8.0f, 22.0f, TURUNCU_ACIK, TURUNCU, 145);
  float deg = sar360(v.t * 160.0f);
  halka(80.0f, 54.0f, 22.0f, 20.6f, LILA_ACIK, deg, deg + 240.0f);
  ortala(1, 59, "NOVA", SAATR, 2);

  if (v.bildirim && *v.bildirim) {
    int bas[3], son[3];
    int n = satirla(3, v.bildirim, 150, bas, son, 3);
    int taban = n == 1 ? 112 : (n == 2 ? 106 : 100);
    for (int i = 0; i < n; i++) {
      int w = genislik(3, v.bildirim + bas[i], 0, son[i] - bas[i]);
      yaz(3, (GEN - w) / 2, taban + i * 12, v.bildirim + bas[i], TURUNCU_ACIK, 0, son[i] - bas[i]);
    }
  } else {
    ortala(2, 110, yazi, LILA_ACIK, 1);
  }
}

void guncelleme(const Veri &v) {
  int pct = v.ota < 0 ? 0 : (v.ota > 100 ? 100 : v.ota);
  float frac = pct / 100.0f;
  uint16_t arcC = karis(LILA, TURUNCU, (int)(frac * 256.0f));
  aura(80.0f, 54.0f, 30.0f, karis(LILA_ACIK, TURUNCU_ACIK, (int)(frac * 256.0f)), arcC, 120);

  uint16_t renk[24];
  int dilim = (int)(frac * 24.0f + 0.5f);
  for (int i = 0; i < 24; i++) {
    renk[i] = i < dilim ? karis(LILA, TURUNCU, i * 256 / 23) : YUVA;
  }
  parcali(80.0f, 54.0f, 26.0f, 22.0f, 24, 5.2f, renk, 0.0f);

  char s[12];
  snprintf(s, sizeof(s), YUZDE, pct);
  ortala(1, 59, s, YAZI_NOVA);
  ortala(2, 110, UI_TR("güncelleniyor", "updating"), TURUNCU_ACIK, 1);
}

void pilBitti(const Veri &v) {
  float pul = 0.45f + 0.55f * fabsf(sinf(v.t * 2.2f));
  aura(80.0f, 52.0f, 28.0f, KIRMIZI, KIRMIZI, (int)(110 * pul));
  dolu(54, 42, 48, 2, KIRMIZI); dolu(54, 68, 48, 2, KIRMIZI);
  dolu(54, 42, 2, 28, KIRMIZI); dolu(100, 42, 2, 28, KIRMIZI);
  dolu(102, 51, 4, 10, KIRMIZI);
  dolu(58, 46, 7, 20, KIRMIZI);
  ortala(2, 100, UI_TR("pil bitti", "battery empty"), KIRMIZI_ACIK, 1);
  ortala(3, 115, UI_TR("kapanıyorum", "shutting down"), GRI_ALT);
}

}  // namespace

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
  olcum.sekil = 0;
  olcum.serit = 0;
  // Zemin: iki pikseli bir 32 bitlik yazışla (tampon 4 bayta hizalı: heap_caps_malloc / dizi). Konuşma
  // ekranında yazı şeridi (metinBas() altı) burada silinmez: ya önbellekten gelir ya sohbetCiz siler.
  bool sohbetEkrani = v.durum == DINLIYOR || v.durum == DUSUNUYOR || v.durum == KONUSUYOR;
  zeminSatirlar(0, sohbetEkrani ? metinBas() : YUK);
  uint32_t t1 = saat ? saat() : 0;
  switch (v.durum) {
    case UYKU: uyku(v); break;
    case DINLIYOR:
    case DUSUNUYOR:
    case KONUSUYOR: sohbetCiz(v); break;
    case ACILIS: acilis(v, UI_TR("açılıyor", "starting")); break;
    case WIFI: acilis(v, UI_TR("WiFi aranıyor", "finding WiFi")); break;
    case BAGLANIYOR: acilis(v, UI_TR("bağlanıyor", "connecting…")); break;
    case GUNCELLEME: guncelleme(v); break;
    case PIL_BITTI: pilBitti(v); break;
  }
  if (saat) {
    uint32_t t2 = saat();
    olcum.zemin = t1 - t0;
    olcum.yazi = (t2 - t1) > olcum.sekil ? (t2 - t1) - olcum.sekil : 0;
  }
}

}  // namespace ekran
