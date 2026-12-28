// "Lav" gövdesi (2.9.38): iki ağır sıvı kütle (kullanıcı solda, Nova sağda) tek alanda toplanır; ses onları kabartır,
// ikisi konuşunca renkleri aynı bedende karışır, uykuda saatin altında yatar. Tasarım: 24 Aralık 2026'da seçildi.
// Alan yarı çözünürlükte (82x47 düğüm) kurulur, ekranda 2 kat büyütülür. Donanımdan bağımsız: ekran.cpp çizer.
// Bütün durum tek yapıda (~104 KB): kartta malloc bu boyu PSRAM'e koyar. Fazlar 0..2pi'de sarılı (günlerce çalışır).
#pragma once
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

namespace lav {

const int GEN = 160, GW = 82, GH = 47, KW = 42, KH = 25, ND = 12, RW = 64, RS = 64, FO = 2048, DO = 64, HS = 72, KS = 20, KS2 = 22;
const int ALT = 80, NY = ALT / 2 + 1;                 // gövde y < ALT satırlarında kalır; çizim ilk NY düğüm satırını okur
const float ESIK = 0.42f, IKIPI = 6.2831853f, ORTA = 40.0f;
const float ZEMIN[3] = {8.3f, 4.1f, 8.3f}, SAAT[3] = {214, 206, 197};
const int FAZ_N = 15;
const float HIZ[FAZ_N] = {.66f, -.58f, .8f, 1.3f, 1.7f, 1.3f, .6f, 2.3f, -1.7f, -2.1f, 1.5f, 1.45f, 1.5f, -1.1f, .62f};
const uint8_t SIRA[ND] = {0, 2, 4, 5, 6, 8, 9, 11, 1, 3, 7, 10};   // uykuda damlaların soldan sağa yeri

enum Hal : uint8_t { H_UYKU, H_DINLE, H_DUSUN, H_KONUS, H_ACILIS, H_OTA, H_PIL };

inline float sin01(float v, float a = 0, float b = 1) { return v < a ? a : v > b ? b : v; }
inline float yum(float a, float b, float x) { x = sin01((x - a) / (b - a)); return x * x * (3 - 2 * x); }
inline float yaklas(float d, float h, float hiz, float dt) { return d + (h - d) * (1 - expf(-hiz * dt)); }
inline float enb(float a, float b) { return a > b ? a : b; }
inline float enk(float a, float b) { return a < b ? a : b; }
// Çağrısız 1/kök(x) ve 1/x (x > 0; iki Newton adımı, hata ~1/100.000). Kartta sqrtf ve bölme işlev çağrısıdır (~50 çevrim).
inline float tersKok(float x) {
  uint32_t i; memcpy(&i, &x, 4); i = 0x5f3759dfu - (i >> 1);
  float y; memcpy(&y, &i, 4);
  y *= 1.5f - .5f * x * y * y;
  return y * (1.5f - .5f * x * y * y);
}
inline float ters(float x) {
  uint32_t i; memcpy(&i, &x, 4); i = 0x7EF311C7u - i;
  float y; memcpy(&y, &i, 4);
  y *= 2 - x * y;
  return y * (2 - x * y);
}

struct Yay {
  float x = 0, v = 0;
  float git(float hedef, float frekans, float sonum, float dt) {     // sönümlü yay; büyük dt adımlara bölünür
    float w = IKIPI * frekans;
    int n = (int)ceilf(dt / 0.012f);
    if (n < 1) n = 1;
    float h = dt / n;
    for (int i = 0; i < n; i++) { v += (w * w * (hedef - x) - 2 * sonum * w * v) * h; x += v * h; }
    return x;
  }
};

struct Govde {
  float tab[1024];                                   // sinüs tablosu
  int16_t f[GW * GH], d[GW * GH], sa[GW * GH], sb[GW * GH];   // biçim alanı, kenara uzaklık, rakamların net ve erimiş alanı
  uint8_t l[GW * GH], c[GW * GH], g[GW * GH];        // ışık, renk payı, rakam rengi payı
  float kt[KS * KW], kn[KS * KW];                     // renk ağırlığı ve Nova payı (kaba ızgara, 4 px)
  int32_t kf[KH * KW];                               // yumuşatılmış biçim alanı (kübik B-spline katsayısı, 1/16 birim)
  uint32_t ki[KS2 * KW];                             // kaba ızgarada renk payı << 16 | ışık (14'er bit)
  uint8_t pal[(RW + 1) * (RS + 1) * 3];
  uint32_t hp[(RW + 1) * HS];                        // pal x isik, üç kanal tek sözcükte (hizliPalet)
  int hpIs;
  float wx[KH], wy[KW];
  int16_t sa0[GH + 1], sa1[GH + 1];                  // satırda sıvının ilk ve son düğümü
  float fz[FAZ_N];
  float x[ND], y[ND], vx[ND], vy[ND], r[ND], vr[ND], ren[ND];
  float cik[4], cr[4], cx[4], cy[4];
  Yay e[8], dus, bag, ix[2], iy[2];
  float ses[2], zar[2], var[2], rh[2], ort[2], bek[2], ig[2];
  uint32_t toh;
  float K, olc, akt, uy, er, eh, isik, kiv;

  float st(float a) const { return tab[(int)(a * 162.97466f) & 1023]; }
  float rast() { toh = (toh * 25173u + 13849u) & 65535u; return toh / 65536.0f; }

  void kur() {
    for (int i = 0; i < 1024; i++) tab[i] = sinf(i * IKIPI / 1024);
    toh = 4711; olc = 1; uy = 1; isik = .6f; kiv = .5f;
    ig[0] = ig[1] = .7f;
    ix[0].x = 45; ix[1].x = 115; iy[0].x = iy[1].x = 64;
    for (int i = 0; i < 4; i++) cr[i] = 7;
    for (int k = 0; k < ND; k++) { int q = SIRA[k]; x[k] = 18 + q * 11.3f; y[k] = 64; r[k] = 6.4f; ren[k] = q / 11.0f; }
    for (int i = 0; i < FAZ_N; i++) fz[i] = fmodf(i * 1.7f, IKIPI);
  }

  // ---- renk: iki rengin karışımı (w) x ışık (i). Koyu seçilen renkte gölge sığ kalır, gövde zeminde erimez.
  static void karisim(const float *a, const float *b, float k, float *o) {
    float gr = 0, ga = 0, gb = 0;
    for (int i = 0; i < 3; i++) {
      o[i] = .5f * sqrtf(a[i] * a[i] * (1 - k) + b[i] * b[i] * k) + .5f * (a[i] * (1 - k) + b[i] * k);
      gr += o[i] / 3; ga += a[i] / 3; gb += b[i] / 3;
    }
    float dd = 1, dc = 1;
    for (int i = 0; i < 3; i++) {
      dd = enb(dd, fabsf(a[i] - ga) * (1 - k) + fabsf(b[i] - gb) * k);
      dc = enb(dc, fabsf(o[i] - gr));
    }
    float s = sin01(dd / dc, 1, 1.4f);
    for (int i = 0; i < 3; i++) o[i] = sin01(gr + (o[i] - gr) * s, 0, 255);
  }
  static void canli(uint32_t renk, float *o) {       // çok koyu renk (siyah dahil) görünür parlaklığa çekilir
    float e = 0;
    for (int i = 0; i < 3; i++) { o[i] = (renk >> (16 - 8 * i)) & 255; e = enb(e, o[i]); }
    if (e >= 95) return;
    float gg = 24 * (1 - e / 95), k = 95 / (e + gg);
    for (int i = 0; i < 3; i++) o[i] = (o[i] + gg) * k;
  }
  void renkler(uint32_t sen, uint32_t nova) {
    static const float RX[5] = {0, .25f, .55f, .75f, 1}, RK[5] = {-.88f, -.6f, -.2f, 0, .13f};
    float a[3], b[3], q[3];
    canli(sen, a); canli(nova, b);
    hpIs = -1;
    uint8_t *p = pal;
    for (int w = 0; w <= RW; w++) {
      karisim(a, b, w / (float)RW, q);
      float e = enb(enb(q[0], q[1]), enb(q[2], 1)), der = sin01(e / 200, .5f, 1);
      for (int i = 0; i <= RS; i++) {
        float t = i / (float)RS;
        int n = 0;
        while (n < 3 && t > RX[n + 1]) n++;
        float k = RK[n] + (RK[n + 1] - RK[n]) * (t - RX[n]) / (RX[n + 1] - RX[n]);
        for (int j = 0; j < 3; j++) {
          float o;
          if (k < 0) { float u = k * der; o = q[j] * (1 + u) * (1 + .55f * u * (1 - q[j] / e)); }   // zayıf kanal önce söner
          else { o = enk(255, q[j] * (1 + k * 6 * (1 - der))); o += (255 - o) * k * (2 * der - 1); }
          *p++ = (uint8_t)(sin01(o, 0, 255) + .5f);
        }
      }
    }
  }

  // ---- saat: rakamların uzaklık alanı. nokta(x, y, örtü 0-15) çağrılarıyla doldurulur (yalnız dakika değişince).
  void saatBasla() { memset(sa, 0, sizeof(sa)); }
  void saatNokta(int X, int Y, int v) {
    if (X >= 0 && X < GEN && Y >= 0 && ((Y + 1) >> 1) < GH) sa[((Y + 1) >> 1) * GW + ((X + 1) >> 1)] += v;
  }
  void saatBitir() {
    const int N = GW * GH;
    for (int n = 0; n < N; n++) sa[n] = sa[n] <= 0 ? -8000 : sa[n] >= 60 ? 8000 : (int16_t)((sa[n] / 60.0f - .5f) * 2 * DO);
    const int A = 2 * DO, B = 181;                   // 5/7 yaklaşıklığıyla uzaklık yayma
    auto adim = [&](int n, int i, int j, int yy) {
      int v = sa[n];
      if (v > -90 && v < 90) return;
      int gg = v > 0 ? 1 : -1, e = 32000;
      auto al = [&](int m) { int u = sa[m] * gg; if (u < e) e = u; };
      if (i > 0 && i < GW - 1 && j > 0 && j < GH - 1) {
        al(n - yy); int a = e + A; e = 32000;
        al(n - yy * GW); int b = e + A; e = 32000;
        al(n - yy * GW - 1); al(n - yy * GW + 1);
        e += B;
        if (a < e) e = a;
        if (b < e) e = b;
      } else {
        if (i - yy >= 0 && i - yy < GW) al(n - yy);
        if (j - yy >= 0 && j - yy < GH) al(n - yy * GW);
        e += A;
      }
      if (e < v * gg) sa[n] = (int16_t)((e > 90 ? e : 90) * gg);
    };
    for (int j = 0; j < GH; j++) for (int i = 0; i < GW; i++) adim(j * GW + i, i, j, 1);
    for (int j = GH - 1; j >= 0; j--) for (int i = GW - 1; i >= 0; i--) adim(j * GW + i, i, j, -1);
    memcpy(sb, sa, sizeof(sa));                      // ilk geçiş basamakları siler, kalanı rakamın erimiş hâli
    for (int q = 0; q < 11; q++) {
      if (q == 1) memcpy(sa, sb, sizeof(sa));
      for (int yy = -1; yy < 2; yy += 2)
        for (int i = 1; i < N - 1; i++) {
          int n = yy < 0 ? N - 1 - i : i, a = n >= GW ? n - GW : n, b = n < N - GW ? n + GW : n;
          sb[n] = (int16_t)((sb[n] * 2 + sb[n - 1] + sb[n + 1] + sb[a] + sb[b]) / 6);
        }
    }
  }

  // ---- hareket: her damlanın hedefi durumdan gelir, konumu yaydan. Hedef değişince kaldığı yerden döner.
  void hareket(Hal d, float mik, float nova, bool baglaniyor, int ota, float dt) {
    const float *z = fz;
    bool uyku = d == H_UYKU, dsn = d == H_DUSUN, gun = d == H_OTA, bit = d == H_PIL, ac = d == H_ACILIS;
    bool kon = !uyku && !gun && !bit && !ac;
    ses[0] = kon ? mik : 0; ses[1] = kon ? nova : 0;
    float enSes = enb(ses[0], ses[1]);
    for (int i = 0; i < FAZ_N; i++) {
      fz[i] += HIZ[i] * dt * (i == 12 || i == 13 ? 1 + 2.4f * enSes : 1);
      if (fz[i] > IKIPI) fz[i] -= IKIPI; else if (fz[i] < 0) fz[i] += IKIPI;
    }
    uy = yaklas(uy, uyku ? 1 : 0, uyku ? 6.5f : 9, dt);
    eh = sin01(eh + (uyku ? -dt / .9f : dt / .9f));                  // 0 rakam, 1 sıvı; her an geri dönebilir
    er = eh + .3f * (eh * eh * (3 - 2 * eh) - eh);
    dus.git(dsn ? 1 : 0, .9f, 1, dt);
    bag.git(baglaniyor ? 1 : 0, .8f, .85f, dt);
    isik = yaklas(isik, uyku || bit ? .6f : 1, uyku ? 3 : 2, dt);
    for (int m = 0; m < 2; m++) {
      bool nk = m && d == H_KONUS;
      float a = ses[m], hed = yum(.02f, .3f, a);
      var[m] = yaklas(var[m], nk ? enb(hed, .85f) : hed, hed > var[m] ? 8 : 1.9f, dt);       // çabuk gelir, ağır gider
      rh[m] = yaklas(rh[m], nk ? 1 : yum(.01f, .16f, a), a > rh[m] * .16f ? 13 : 3, dt);     // renk sesi biçimden önce izler
      ort[m] = yaklas(ort[m], a, 5, dt);
      bek[m] -= dt;
      if (kon && !dsn && a > .3f && a - ort[m] > .05f && bek[m] <= 0) {                      // hece vurdu: bir damla kopar
        int o = m * 2 + (rast() > .5f ? 1 : 0);
        float b = rast();
        bek[m] = 1 + 2.4f * rast(); cik[o] = .4f + .34f * b; cr[o] = 6.5f + 5.5f * b * b; cx[o] = rast(); cy[o] = rast();
      }
      for (int j = 0; j < 4; j++) {                                                          // aynı ses, dört ayrı gecikme
        zar[m] = yaklas(zar[m], a, a > zar[m] ? 26 : 5, dt / 4);
        e[m * 4 + j].git(zar[m], 2.1f + j * .55f, .72f, dt);
      }
    }
    float pu = var[0], pn = var[1], D = dus.x, B = bag.x, top = enb(pu, pn), ikisi = enk(pu, pn) * (1 - D);
    // K: -1 bütün gövde kullanıcının renginde, +1 Nova'nın, 0 iki renk yan yana. Sessizde sıra kimdeyse onun rengi.
    float ru = rh[0], rn = rh[1];
    float hK = sin01((rn - ru) * 1.05f + (d == H_DINLE ? -1 : 0) * (1 - enk(ru, rn)) * (1 - .8f * rn), -1, 1) * (1 - D) * (kon ? 1 : 0);
    K = yaklas(K, hK, 9, dt);
    float nef = 1 + .07f * st(z[11]) * (1 - top), yan = 1, ust = 1;
    for (int k = 0; k < ND; k++) {
      int m = k < 4 ? 0 : k < 8 ? 1 : k < 10 ? 0 : 1, j = k & 3;
      bool damla = k > 7;
      float yon = m ? 1 : -1, p = m ? pn : pu;
      const Yay *E = e + m * 4;
      float eo = (E[1].x + E[2].x + E[3].x) / 3, vur = E[0].x;
      float ph = z[m] + j * 2.0944f + (j == 2 ? .5f : 0) + m * 1.1f + st(z[2] + k * 1.3f) * .45f;
      // Gövde iki eşitsiz kütledir: konuşan büyük, susan onun yanında sarkan küçük
      float tek = top - ikisi, su = sin01(top - p) * (1 - enb(D, B)), bas = 1 - su;
      float ax = 80 + yon * (8 + 14 * tek + 13 * ikisi + D * 20 + (m ? B * 44 : 0) + 3 * st(z[2] + m * 2)) - (m ? 0 : B * 8) + (pu - pn) * 9 * (1 - D) * (1 - B);
      float ay = ORTA + st(z[6] + m * 2.6f) * (2 + 9 * su + 2 * ikisi) + yon * D * 3 * st(z[5]), guc = bas * p + su * top * .6f;
      // Hacim korunumu: ses bir lobu şişirince öbürleri incelir
      float pay = j ? 1 + 12 * (E[j].x - eo) + .8f * st(z[6] + j * 2.1f + m) : 1;
      float hr = (j ? .8f : 1.27f) * 1.1f * (10.4f + 5.2f * guc + 10.5f * vur * (.2f + p)) * sqrtf(sin01(pay, .2f, 2.1f)) * nef * (1 - .14f * ikisi) * (1 + .22f * D) * (m ? 1 - .6f * B : 1);
      float uz = j ? (6 + 5 * guc + 9 * vur * p + 1.6f * st(z[2] + j * 1.9f)) * (1 - .4f * D) * (m ? 1 - .85f * B : 1) : 0, ez = 1 + .22f * vur * p;
      float hx = ax + st(ph + 1.5708f) * uz * 1.75f * ez, hy = ay + st(ph) * uz * .5f / ez, fr = 1.5f + j * .25f, so = .9f;
      float cc = m ? sin01(1 + K * .95f * (1 - (baglaniyor ? 1 : sin01(B)))) : sin01(K * .95f);
      if (damla) {
        int o = k - 8;
        bool dis = cik[o] > 0;
        cik[o] -= dt;
        if (cik[o] < -1) cik[o] = -1;
        fr = 1.3f; so = .85f; hx = ax; hy = ay; hr = dis ? cr[o] : 7.5f;
        if (dis) {
          hx = sin01(ax + yon * (56 + 12 * cx[o]) * (1 - .22f * ikisi), hr + 8, 152 - hr);
          hy = sin01(12 + 42 * cy[o], hr + 5, 72 - hr);
        }
        if (D > .3f && !m) {                                                                 // düşünürken bir damla kullanıcıdan Nova'ya geçer
          float h = akt + (k & 1) * (.5f + .09f * st(z[5])), u = h - floorf(h), q = yum(.1f, .78f, u);
          hx = 56 + 48 * q; hy = ORTA - (k & 1 ? 15 : 21) * q * (1 - q) * 4; cc = yum(.35f, .95f, q);
          hr = (k & 1 ? 7.5f : 9.5f) * yum(0, .1f, u) * (1 - yum(.86f, 1, u)); fr = 3; so = 1;
        }
      }
      if (uyku) {
        int q = SIRA[k];
        hx = 18 + q * 11.3f; hy = 64 + 1.4f * st(z[2] + q * .9f);
        hr = 7.8f + 1.5f * st(z[14] - q * .75f) + .7f * st(z[6] + q * 1.3f) - (q == 0 || q == 11 ? 1.2f : 0);
        fr = 1.05f + 1.3f * sin01(er * 1.6f); so = 1; cc = q / 11.0f;
      }
      if (ac) { hx = 80 + yon * 15 + st(ph + 1.57f) * 5; hy = ORTA + st(ph) * 5; hr = damla ? 0 : 10; fr = 1.2f; cc = m; }
      if (gun) { float q = k / 11.0f; hx = 26 + 108 * enk(q, ota / 100.0f + .02f); hy = ORTA + 3 * st(z[7] - q * 6); hr = 10.5f + 1.4f * st(z[4] - q * 9); cc = q; fr = 1.5f; so = 1; }
      if (bit) { hx = 80 + (k - 5.5f) * 7; hy = 62 + .8f * st(z[2] + k); hr = 7.6f - fabsf(k - 5.5f) * .45f; cc = k / 11.0f; fr = 1; so = 1; }
      if (!uyku) fr *= .22f + .78f * yum(.3f, .9f, er);                                      // uyanırken sıvı, rakamlar akana kadar ağır
      float w = IKIPI * fr, wr = IKIPI * (damla ? 2 : uyku ? 1.3f : 2.9f);
      int n = (int)ceilf(dt / .012f);
      if (n < 1) n = 1;
      float h = dt / n;
      for (int i = 0; i < n; i++) {
        vx[k] += (w * w * (hx - x[k]) - 2 * so * w * vx[k]) * h; vy[k] += (w * w * (hy - y[k]) - 2 * so * w * vy[k]) * h;
        x[k] += vx[k] * h; y[k] += vy[k] * h;
        vr[k] += (wr * wr * (hr - r[k]) - 2 * wr * vr[k]) * h; r[k] += vr[k] * h;
      }
      ren[k] = yaklas(ren[k], cc, damla && D > .3f ? 14 : 7.5f * (uyku ? .7f : yum(.25f, .7f, er)), dt);
      if (!damla) { ust = enb(ust, fabsf(y[k] - ORTA) + r[k] * 1.22f); yan = enb(yan, fabsf(x[k] - 80) + r[k] * 1.25f); }
    }
    olc = uyku ? 1 : enk(1, enk(35 / ust, 74 / yan));                                        // banda sığmayan gövde bütünüyle ölçeklenir
    akt += dt * .78f;
    if (akt >= 1) akt -= 1;
    for (int m = 0; m < 2; m++) {                                                            // iç ışık gövdeyi ~0,15 sn geriden izler
      float yon = m ? 1 : -1, gx = 0, gy = 0;
      for (int k = m * 4; k < m * 4 + 4; k++) { gx += x[k] / 4; gy += y[k] / 4; }
      ix[m].git(gx + yon * (8 + 5 * (m ? pn : pu)) + 12 * st(z[3] + m * 3), 1.15f, .75f, dt);
      iy[m].git(gy + 4 + 10 * st(z[5] + m * 2), 1.15f, .75f, dt);
      float h = uyku || bit ? .7f : ac || gun ? .8f
              : enb(enb(.42f * (1 - top) * sin01(m ? 1 + K : 1 - K), (m ? pn : pu) * (.4f + 1.1f * ses[m])), enb(.75f * D, m ? .8f * B : 0));
      ig[m] = yaklas(ig[m], h, 12, dt);
    }
    kiv = yaklas(kiv, uyku ? .5f : 1.3f + 2.3f * enSes, 7, dt);
  }

  // Uyanma / uykuya dönüş: rakamların uzaklık alanı damlalarla aynı alana eklenir, yumuşayıp aşağıdaki sıvıya çöker
  void kaynat() {
    float yu = yum(.15f, .8f, er), kx = 1 / (1 - .45f * yum(.35f, 1, er)), cu = sin01(er * 1.25f - .25f), cok = cu * (.4f + .6f * cu);
    float ky = 3 * cok, ez = 1 / (1 - .84f * cok), sis = 2.6f * yum(.1f, .5f, er) - 11 * yum(.35f, 1, er), im = 1 / (3.6f + 3 * yu) / DO;
    float kr = sin01(er * 2.1f), kem = 1 - kr * (.75f + .25f * kr);
    for (int j = 0, n = 0; j < GH; j++) {
      float ys = sin01(23 + (j - ky - 23) * (j - ky < 23 ? ez : 1), 0, GH - 1.01f);
      int q = (int)ys;
      float fy = ys - q;
      for (int i = 0; i < GW; i++, n++) {
        float xs = sin01(40 + (i - 40) * kx, 0, GW - 1.01f);
        int p = (int)xs, k = q * GW + p;
        float fx = xs - p, A = (1 - fx) * (1 - fy), B = fx * (1 - fy), C = (1 - fx) * fy, E = fx * fy;
        float net = sa[k] * A + sa[k + 1] * B + sa[k + GW] * C + sa[k + GW + 1] * E;
        float yy = sb[k] * A + sb[k + 1] * B + sb[k + GW] * C + sb[k + GW + 1] * E;
        float u = 1 + (net + (yy - net) * yu + sis * DO) * im;
        if (u <= 0) { g[n] = 0; continue; }
        if (u > 2) u = 2;
        u = u * u * ESIK * FO;
        float t = f[n] + u;
        f[n] = (int16_t)enk(t, 32000);
        g[n] = (uint8_t)(u / enb(t, 1) * kem * 255);
      }
    }
  }

  // 2.9.41: alan 4 px'lik kaba ızgarada toplanır, orada yumuşatılır, 2 px'lik düğümlere kübik B-spline ile büyütülür.
  // Toplam yumuşama eskisiyle aynı (14 komşu geçişi = 14/3 düğüm^2; burada ~4 x 0,72 + 4/3; katsayılar eski görüntüye göre seçildi).
  void alanKur(bool gecis) {
    struct Dm { float X, Y, R2, c0, s0, c1, s1, cc; } dm[ND];
    float wm = 0;
    int nd = 0;
    for (int j = 0; j < KH; j++) wx[j] = kiv * (st(j * .3f + fz[7]) + .15f * st(j * .54f + fz[8]));
    for (int i = 0; i < KW; i++) { wy[i] = kiv * (st(i * .24f + fz[9]) + .15f * st(i * .44f + fz[10])); wm = enb(wm, fabsf(wy[i])); }
    const float Rr = 43 - 5 * sin01(bag.x) - 13 * sin01(dus.x), ir = ters(Rr * Rr);
    for (int k = 0; k < ND; k++) {
      const float rr = r[k] * olc;
      if (rr < 1.5f) continue;
      const float R = (k > 7 ? rr * 1.8f : 1.45f * rr + 19) * (1 - uy) + (1.4f * rr + 6.5f) * uy, i2 = ters(R * R);
      Dm &m = dm[nd++];
      m.X = 80 + (x[k] - 80) * olc; m.Y = ORTA + (y[k] - ORTA) * olc; m.cc = ren[k];
      m.R2 = enb(R, Rr) * enb(R, Rr);
      m.c0 = 9.5103f * ters(1 - 1.16f * rr * rr * i2); m.s0 = m.c0 * i2;                       // c0^3 = ESIK * FO / uk^3
      m.c1 = 2 * rr; m.s1 = m.c1 * ir;
    }
    // Satır satır: damlalar yığındaki satırda toplanır, sonra yatay ve dikey yumuşar ([30 250 464 250 30] / 1024).
    // BANT: bandın (y 2-77) dışında sıvı olamaz.
    static const float BANT[KS] = {0, .8f, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, .9375f, .3375f};
    int32_t sat[5][KW];
    memset(sat, 0, sizeof(sat));
    for (int j = 0; j < KS2 + 2; j++) {
      int32_t *h = sat[j % 5];
      if (j < KS) {
        float F[KW + 1];
        float *T = kt + j * KW, *N = kn + j * KW;
        for (int i = 0; i < KW; i++) F[i] = T[i] = N[i] = 0;
        for (const Dm *m = dm, *me = dm + nd; m < me; m++) {
          const float dy0 = j * 4 - m->Y, ym = enb(fabsf(dy0) - wm, 0), g2 = m->R2 - ym * ym;
          if (g2 <= 0) continue;
          const float yar = g2 * tersKok(g2), dx0 = wx[j] - m->X;
          int i0 = (int)((-dx0 - yar) * .25f), i1 = (int)((-dx0 + yar) * .25f) + 1;
          if (i0 < 0) i0 = 0;
          if (i1 > KW - 1) i1 = KW - 1;
          if (i1 >= i0) damla(F + i0, T + i0, N + i0, wy + i0, i1 - i0 + 1, i0 * 4 + dx0, dy0, m->c0, m->s0, m->c1, m->s1, m->cc);
        }
        yatay(F, BANT[j] * 4, h);
      } else memset(h, 0, KW * 4);
      if (j < 2) continue;
      const int32_t *a = sat[(j + 1) % 5], *b = sat[(j + 2) % 5], *c = sat[(j + 3) % 5], *e = sat[(j + 4) % 5];
      int32_t *o = kf + (j - 2) * KW;
      for (int i = 0; i < KW; i++) o[i] = (464 * c[i] + 250 * (b[i] + e[i]) + 30 * (a[i] + h[i])) >> 12;
    }
    memset(kf + KS2 * KW, 0, (KH - KS2) * KW * 4);
    buyut();
    if (gecis) kaynat();
    uzaklikKur();
  }
  // Bir damlanın bir satıra katkısı: biçim (1 - q/R^2)^3, renk ağırlığı (1 - q/Rr^2)^2
  __attribute__((noinline)) static void damla(float *F, float *T, float *N, const float *w, int n, float dx, float dy0, float c0, float s0, float c1, float s1, float cc) {
    for (; n > 0; n--) {
      const float dy = dy0 + *w++, q = dx * dx + dy * dy;
      float u = c0 - q * s0, v = c1 - q * s1;
      if (u < 0) u = 0;
      if (v < 0) v = 0;
      dx += 4;
      v *= v;
      const float u2 = u * u, f = *F, t = *T, k = *N;
      *F++ = f + u2 * u; *T++ = t + v; *N++ = k + v * cc;
    }
  }
  __attribute__((noinline)) static void yatay(const float *p, float kat, int32_t *o) {
    auto al = [&](int i) { const float v = p[i] * kat; return (int)(v < 128000 ? v : 128000); };   // toplam int32'ye sığsın
    int a, b, c = al(0), d = al(1), e;
    a = b = c;
    for (int i = 0; i < KW; i++) {
      e = i < KW - 2 ? al(i + 2) : d;
      o[i] = (464 * c + 250 * (b + d) + 30 * (a + e)) >> 6;
      a = b; b = c; c = d; d = e;
    }
  }
  // Kaba katsayılardan düğümlere: çift düğüm [1 4 1] / 6, tek düğüm [1 23 23 1] / 48
  void buyut() {
    int32_t t[KW + 3];
    for (int j = 0; j <= NY; j++) {
      const int32_t *b = kf + (j >> 1) * KW, *a = j > 1 ? b - KW : b, *c = b + KW, *e = c + KW;
      int32_t *o = t + 1;
      if (j & 1) for (int i = 0; i < KW; i++) o[i] = a[i] + 23 * (b[i] + c[i]) + e[i];
      else for (int i = 0; i < KW; i++) o[i] = 8 * (a[i] + 4 * b[i] + c[i]);
      t[0] = t[1]; t[KW + 1] = t[KW + 2] = t[KW];
      buyutSatir(t, f + j * GW);
    }
  }
  __attribute__((noinline)) static void buyutSatir(const int32_t *t, int16_t *o) {
    int p = t[0], q = t[1], u = t[2];
    t += 3;
    for (int i = 0; i < GW / 2; i++) {
      const int v = *t++;
      o[0] = (int16_t)(((int64_t)(8 * (p + 4 * q + u)) * 116508) >> 32);                       // / (48 * 48 * 16)
      o[1] = (int16_t)(((int64_t)(p + 23 * (q + u) + v) * 116508) >> 32);
      o += 2; p = q; q = u; u = v;
    }
  }

  // Alandan kenara uzaklık (1/64 px): (kök f - kök eşik) / eğim. Kökün eğimi alanın eğiminden gelir: |f'| / (2 kök f).
  // Kenardan 3 px uzaktakiler tam sayı karşılaştırmasıyla ayrılır; kök ve bölme yalnız kenar düğümlerinde.
  __attribute__((noinline)) static int kenarUzak(int x, int gx, int gy) {
    const float xf = x * (1.0f / FO), q = xf * tersKok(xf), g2 = (float)(gx * gx + gy * gy) + .01f;
    const float v = 8 * q * (q - .64807407f) * ters(g2 * tersKok(g2) * (1.0f / FO) + .032f * q);       // .648 = kök ESIK
    return v > 3 ? 8000 : v < -3 ? -8000 : (int)(v * DO);
  }
  void uzaklikKur() {
    const int E = (int)(ESIK * FO);
    for (int j = 0; j < NY; j++) {
      const int16_t *p = f + j * GW, *u = j ? p - GW : p, *a = p + GW;
      int16_t *o = d + j * GW;
      int ilk = 99, son = -1;
      o[GW - 1] = -8000;                             // x = 162: ekranın dışı, çizilmez. Yüksek seste gövde sol kenara (düğüm 0) değer.
      for (int i = 0; i < GW - 1; i++) {
        const int x = p[i], D = x - E;
        int v = -8000;
        if (x > 40) {
          const int gx = p[i + 1] - p[i ? i - 1 : 0], gy = a[i] - u[i], eg = abs(gx) + abs(gy);
          if (D > 0 ? 4 * D - (D >> 3) > 3 * eg + 128 : 8 * x * -D >= 3 * (x + E) * (eg + 43)) { if (D > 0) v = 8000; }
          else v = kenarUzak(x, gx, gy);
          if (v >= -160) { if (i < ilk) ilk = i; son = i; }
        }
        o[i] = (int16_t)v;
      }
      sa0[j] = ilk; sa1[j] = son;
    }
    sa0[NY] = 99; sa1[NY] = -1;
  }

  // Işık: kalınlık koyudan ana renge taşır, konuşan yandaki ışık hacmi gerisini açar. Yavaş değişen kısım kaba ızgarada.
  void isikKur() {
    const float en = 1.0f / (47 * 47), b0 = iy[0].x * 1.1f, b1 = iy[1].x * 1.1f;
    for (int j = 0; j <= NY / 2; j++) {
      int a = 99, b = -1;
      for (int k = j ? 2 * j - 1 : 0; k <= 2 * j + 1; k++) { if (sa0[k] < a) a = sa0[k]; if (sa1[k] > b) b = sa1[k]; }
      if (b < 0) continue;
      const int m = (j < KS ? j : KS - 1) * KW;
      const float py = j * 4, ku = 1.6f * wx[j], ic = .5f * st(py * .07f + fz[13]) + py * .085f + fz[12];
      a >>= 1; b = (b >> 1) + 1;
      if (b > KW - 1) b = KW - 1;
      float px = a * 4;
      for (int i = a; i <= b; i++, px += 4) {
        const float T = kt[m + i] * 32 + 2, B = kn[m + i] * 32 + px * (1.0f / GW);
        const float w = sin01((B * ters(T) - .5f) * 1.3f + .5f), kv = st(px * .055f + ic);
        const float ax = px + ku + 8 * kv, ay = (py + 1.6f * wy[i] - 5 * kv) * 1.1f;
        float dx = ax - ix[0].x, dy = ay - b0, q = 1 - (dx * dx + dy * dy) * en;
        dx = ax - ix[1].x; dy = ay - b1;
        float s = 1 - (dx * dx + dy * dy) * en;
        if (q < 0) q = 0;
        if (s < 0) s = 0;
        q *= q * ig[0]; s *= s * ig[1];
        s += q - q * s;
        ki[j * KW + i] = (uint32_t)(int)(sin01(w + kv * w * (1 - w)) * 16383) << 16 | (uint32_t)(int)(enk(s, 1.99f) * 8191);
      }
    }
    for (int j = 0; j < NY; j++)
      if (sa1[j] >= 0) {
        const uint32_t *k0 = ki + (j >> 1) * KW + (sa0[j] >> 1);
        const int a = sa0[j] & ~1, r = j * GW + a;
        isikSatir(k0, k0 + (j & 1 ? KW : 0), f + r, l + r, c + r, (sa1[j] - a) / 2 + 1);
      }
  }
  // Işık = .34 + .3 kal + s (.196 + .364 kal); kal = t / (t + .75), t = eşiğin üstündeki alan. İki düğüm birden.
  static int isikDug(int x, unsigned s) {
    const int K = x > (int)(ESIK * FO) ? 256 - (int)(393216u / (unsigned)(x + 676)) : 0;
    const int L = (22195 + 76 * K + (int)((s * (unsigned)(12800 + 93 * K)) >> 15)) >> 8;
    return L > 255 ? 255 : L;
  }
  __attribute__((noinline)) static void isikSatir(const uint32_t *k0, const uint32_t *k1, const int16_t *x, uint8_t *l, uint8_t *c, int n) {
    uint32_t a = *k0++ + *k1++;
    for (; n > 0; n--) {
      const uint32_t b = *k0++ + *k1++, p = a + a, q = a + b;
      l[0] = (uint8_t)isikDug(x[0], p & 0xFFFF); c[0] = (uint8_t)(p >> 24);
      l[1] = (uint8_t)isikDug(x[1], q & 0xFFFF); c[1] = (uint8_t)(q >> 24);
      l += 2; c += 2; x += 2; a = b;
    }
  }

  // Paletin parlaklıkla çarpılmışı: her kanal 5 kesir bitiyle tek sözcükte (B 0-9, R 11-20, G 21-31). Titretme üç kanala tek
  // toplamayla eklenir; kanal başına çarpıp kırpmakla bit bit aynı sonuç.
  void hizliPalet(int is) {
    hpIs = is;
    const uint8_t *p = pal;
    for (int w = 0; w <= RW; w++)
      for (int i = 0; i <= RS; i++, p += 3)
        hp[w * HS + i] = (uint32_t)((((p[1] * is) >> 4) * (63 * 257)) >> 15) << 21 | (uint32_t)((((p[0] * is) >> 4) * (31 * 257)) >> 15) << 11
                       | (uint32_t)((((p[2] * is) >> 4) * (31 * 257)) >> 15);
  }
  static const uint32_t UC = 0x00200801u;            // bir değeri üç kanala birden yazar
  static uint32_t renk(const uint32_t *hp, uint32_t t) { return hp[(t >> 22) * HS + ((t >> 6) & 127)]; }
  static uint16_t paket(uint32_t s) { return (uint16_t)(((s >> 5) & 0xF81F) | ((s >> 21) & 0x7E0)); }
  // Tam örtülü n hücre (2n piksel). A, B: hücre köşelerinin satırları (A'nın payı 3, B'nin 1), e0, e1: titretme
  __attribute__((noinline)) static void dolu(uint16_t *o, const uint32_t *A, const uint32_t *B, int n, const uint32_t *hp, uint32_t e0, uint32_t e1) {
    uint32_t w = *A++ * 3 + *B++;
    for (; n > 0; n--) {
      const uint32_t v = *A++ * 3 + *B++;
      const uint32_t s = renk(hp, w * 3 + v) + e0, z = renk(hp, w + v * 3) + e1;
      o[0] = paket(s); o[1] = paket(z);
      o += 2; w = v; e0 ^= 4 * UC; e1 ^= 4 * UC;     // desenin iki piksel sonrası
    }
  }
  // Kenar ve (geçişte) rakam pikseli: örtü al 0-256, rakam payı h 0-255
  static uint16_t kenar(uint32_t s, int al, int h, int e) {
    int r = (s >> 11) & 1023, y = s >> 21, b = s & 1023;                                       // zemin üç kanalda da 32
    if (h) { r += ((832 - r) * h) >> 8; y += ((1628 - y) * h) >> 8; b += ((766 - b) * h) >> 8; }  // SAAT rengi
    if (al < 256) { r = 32 + (((r - 32) * al) >> 8); y = 32 + (((y - 32) * al) >> 8); b = 32 + (((b - 32) * al) >> 8); }
    return (uint16_t)(((r + e) >> 5) << 11 | ((y + e) >> 5) << 5 | ((b + e) >> 5));
  }
  // Bir hücrenin iki pikseli; a, b: köşelerin uzaklığı (4 kat)
  __attribute__((noinline)) static void kenarHucre(uint16_t *o, int a, int b, uint32_t w, uint32_t v, const uint32_t *hp, int h0, int h1, int e0, int e1) {
    int al = ((3 * a + b) >> 2) + 128;
    if (al > 0) o[0] = kenar(renk(hp, w * 3 + v), al, (3 * h0 + h1) >> 4, e0);
    al = ((a + 3 * b) >> 2) + 128;
    if (al > 0) o[1] = kenar(renk(hp, w + v * 3), al, (h0 + 3 * h1) >> 4, e1);
  }

  void boya(uint16_t *T, bool gecis) {
    static const uint8_t DESEN[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};    // 4x4 titretme: geçişte basamak görünmez
    const int is = (int)(isik * 256);
    if (is != hpIs) hizliPalet(is);
    uint32_t tam[2][GW + 1], *A = tam[0], *B = tam[1];  // iki düğüm satırı: renk payı << 16 | ışık
    auto satir = [&](int j, uint32_t *o) {
      const uint8_t *ll = l + j * GW, *cc = c + j * GW;
      for (int i = 0; i < GW; i++) o[i] = ((uint32_t)cc[i] << 16 | ll[i]) + 0x00020002u;       // + yarım basamak (16 kat sonra 32)
    };
    satir(0, B);
    for (int j = 0; j < ALT / 2; j++) {
      uint32_t *tk = A; A = B; B = tk;
      satir(j + 1, B);
      const int a0 = sa0[j] < sa0[j + 1] ? sa0[j] : sa0[j + 1], a1 = sa1[j] > sa1[j + 1] ? sa1[j] : sa1[j + 1];
      if (a1 < 0) continue;
      const int i1 = a1 < GW - 3 ? a1 : GW - 3;      // hücreler: düğüm i ile i + 1 arası, x = 2i ve 2i + 1
      const int16_t *p = d + j * GW, *q = p + GW;
      const uint8_t *g0 = g + j * GW, *g1 = g0 + GW, *des = DESEN + (j & 1) * 8;
      uint16_t *o = T + j * 2 * GEN;
      auto ic = [&](int i) { return p[i] >= 32 && q[i] >= 32 && !(gecis && (g0[i] | g1[i])); };
      for (int i = a0 > 0 ? a0 - 1 : 0; i <= i1;) {
        const int k = (i & 1) * 2;
        if (ic(i)) {                                 // gövdenin içi: hücrelerin çoğu
          int e = i + 1;
          while (e <= i1 + 1 && ic(e)) e++;
          if (e - 1 > i) {
            dolu(o + 2 * i, A + i, B + i, e - 1 - i, hp, (2 * des[k] + 1) * UC, (2 * des[k + 1] + 1) * UC);
            dolu(o + 2 * i + GEN, B + i, A + i, e - 1 - i, hp, (2 * des[k + 4] + 1) * UC, (2 * des[k + 5] + 1) * UC);
            i = e - 1;
            continue;
          }
        }
        if (p[i] > -96 || q[i] > -96 || p[i + 1] > -96 || q[i + 1] > -96) {
          const int h0 = gecis ? g0[i] : 0, h1 = gecis ? g0[i + 1] : 0, h2 = gecis ? g1[i] : 0, h3 = gecis ? g1[i + 1] : 0;
          kenarHucre(o + 2 * i, 3 * p[i] + q[i], 3 * p[i + 1] + q[i + 1], 3 * A[i] + B[i], 3 * A[i + 1] + B[i + 1], hp, 3 * h0 + h2, 3 * h1 + h3, 2 * des[k] + 1, 2 * des[k + 1] + 1);
          kenarHucre(o + 2 * i + GEN, p[i] + 3 * q[i], p[i + 1] + 3 * q[i + 1], A[i] + 3 * B[i], A[i + 1] + 3 * B[i + 1], hp, h0 + 3 * h2, h1 + 3 * h3, 2 * des[k + 4] + 1, 2 * des[k + 5] + 1);
        }
        i++;
      }
    }
  }
};

}  // namespace lav
