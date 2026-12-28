// "Lav" gövdesi (2.9.38): iki ağır sıvı kütle (kullanıcı solda, Nova sağda) tek alanda toplanır; ses onları kabartır,
// ikisi konuşunca renkleri aynı bedende karışır, uykuda saatin altında yatar. Tasarım: 24 Aralık 2026'da seçildi.
// Alan yarı çözünürlükte (82x47 düğüm) kurulur, ekranda 2 kat büyütülür. Donanımdan bağımsız: ekran.cpp çizer.
// Bütün durum tek yapıda (~75 KB): kartta malloc bu boyu PSRAM'e koyar. Fazlar 0..2pi'de sarılı (günlerce çalışır).
#pragma once
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

namespace lav {

const int GEN = 160, GW = 82, GH = 47, KW = 42, KH = 25, ND = 12, RW = 64, RS = 64, FO = 2048, DO = 64;
const int ALT = 80;                                  // gövde y < ALT satırlarında kalır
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
  uint16_t kt[KW * KH], kn[KW * KH];                 // renk ağırlıkları (kaba ızgara)
  float k3[GW * 3];
  uint8_t pal[(RW + 1) * (RS + 1) * 3];
  float wx[GH], wy[GW];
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

  void alanKur(bool gecis) {
    memset(f, 0, sizeof(f)); memset(kt, 0, sizeof(kt)); memset(kn, 0, sizeof(kn));
    for (int j = 0; j < GH; j++) wx[j] = kiv * (st(j * .15f + fz[7]) + .15f * st(j * .27f + fz[8]));
    for (int i = 0; i < GW; i++) wy[i] = kiv * (st(i * .12f + fz[9]) + .15f * st(i * .22f + fz[10]));
    for (int k = 0; k < ND; k++) {
      float Yk = ORTA + (y[k] - ORTA) * olc, X = 80 + (x[k] - 80) * olc, rr = r[k] * olc, ag = rr * rr * .5f, cc = ren[k];
      if (rr < 1.5f) continue;
      for (int kat = 0; kat < 2; kat++) {
        int ad = kat ? 4 : 2, gw = kat ? KW : GW, gh = kat ? KH : GH;
        float R = kat ? 43 - 5 * sin01(bag.x) - 13 * sin01(dus.x) : (k > 7 ? rr * 1.8f : 1.45f * rr + 19) * (1 - uy) + (1.4f * rr + 6.5f) * uy;
        float i2 = 1 / (R * R), uk = 1 - 1.16f * rr * rr * i2, gc = ESIK * FO / (uk * uk * uk), pay = R + 5;
        int x0 = (int)((X - pay) / ad), x1 = (int)((X + pay) / ad + 1), y0 = (int)((Yk - pay) / ad), y1 = (int)((Yk + pay) / ad + 1);
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x1 > gw - 1) x1 = gw - 1;
        if (y1 > gh - 1) y1 = gh - 1;
        for (int j = y0; j <= y1; j++) {
          int jj = kat ? j * 2 : j;
          float dx0 = wx[jj < GH ? jj : GH - 1] - X, dy0 = j * ad - Yk;
          int n = j * gw + x0;
          for (int i = x0; i <= x1; i++, n++) {
            int ii = kat ? i * 2 : i;
            float dx = i * ad + dx0, dy = dy0 + wy[ii < GW ? ii : GW - 1], u = 1 - (dx * dx + dy * dy) * i2;
            if (u <= 0) continue;
            if (kat) { float q = u * u * ag * 8; kt[n] = (uint16_t)(kt[n] + q); kn[n] = (uint16_t)(kn[n] + q * cc); }
            else { float t = f[n] + u * u * u * gc; f[n] = (int16_t)enk(t, 32000); }
          }
        }
      }
    }
    for (int i = 0; i < GW; i++) {                   // güvenlik: bandın (y 2-77) dışında sıvı olamaz
      f[i] = 0; f[GW + i] = (int16_t)(f[GW + i] * .55f);
      f[37 * GW + i] = (int16_t)(f[37 * GW + i] * .75f); f[38 * GW + i] = (int16_t)(f[38 * GW + i] * .3f);
      for (int j = 39; j < GH; j++) f[j * GW + i] = 0;
    }
    // Yüzey gerilimi: alan 14 geçişle yumuşar, köşeler erir. Yalnız dolu satırların çevresinde.
    int ilk = GH, son = -1;
    for (int j = 0; j < GH; j++) for (int i = 0; i < GW; i++) if (f[j * GW + i]) { if (j < ilk) ilk = j; son = j; break; }
    ilk = ilk > 9 ? ilk - 8 : 1;
    son = son < GH - 10 ? son + 8 : GH - 2;
    for (int q = 0; q < 7; q++) {
      for (int n = (son + 1) * GW - 1; n >= ilk * GW; n--) f[n] = (int16_t)((f[n] * 4 + f[n - 1] + f[n + 1] + f[n - GW] + f[n + GW]) >> 3);
      for (int n = ilk * GW; n < (son + 1) * GW; n++) f[n] = (int16_t)((f[n] * 4 + f[n - 1] + f[n + 1] + f[n - GW] + f[n + GW]) >> 3);
    }
    if (gecis) kaynat();
    // Alandan kenara uzaklık (px): (kök f - kök eşik) / eğim
    const float es = sqrtf(ESIK);
    auto kok = [&](int j) { float *o = k3 + (j % 3) * GW; const int16_t *p = f + j * GW; for (int i = 0; i < GW; i++) o[i] = p[i] ? sqrtf(p[i] * (1.0f / FO)) : 0; };
    kok(0);
    for (int j = 0; j < GH; j++) {
      if (j + 1 < GH) kok(j + 1);
      const float *o = k3 + (j % 3) * GW, *u = j ? k3 + ((j + 2) % 3) * GW : o, *a = j < GH - 1 ? k3 + ((j + 1) % 3) * GW : o;
      for (int i = 0, n = j * GW; i < GW; i++, n++) {
        float q = o[i];
        if (q == 0) { d[n] = -8000; continue; }
        float ex = o[i < GW - 1 ? i + 1 : i] - o[i ? i - 1 : i], ey = a[i] - u[i];
        float v = (q - es) / (sqrtf(ex * ex + ey * ey) * .25f + .004f);
        d[n] = (int16_t)((v > 3 ? 125 : v < -3 ? -125 : v) * DO);
      }
    }
  }

  // Işık: kalınlık koyudan ana renge taşır, konuşan yandaki ışık hacmi gerisini açar
  void isikKur() {
    const float en = 1.0f / (47 * 47);
    for (int j = 0; j < GH; j++) {
      int a = 99, son = -1;
      float py = j * 2, ku = 1.6f * wx[j], ic = .5f * st(py * .07f + fz[13]) + py * .085f + fz[12];
      for (int i = 0; i < GW; i++) {
        int n = j * GW + i;
        if (d[n] < -160) continue;
        if (i < a) a = i;
        son = i;
        float px = i * 2;
        int m = (j >> 1) * KW + (i >> 1), u = i & 1, v = j & 1 ? KW : 0;
        float T = kt[m] + kt[m + u] + kt[m + v] + kt[m + u + v] + 2, B = kn[m] + kn[m + u] + kn[m + v] + kn[m + u + v] + 2.0f * i / GW;
        float w = sin01((B / T - .5f) * 1.3f + .5f), kv = st(px * .055f + ic);
        c[n] = (uint8_t)(sin01(w + kv * w * (1 - w)) * 255);
        float kal = f[n] * (1.0f / FO) - ESIK;
        kal = kal > 0 ? kal / (kal + .75f) : 0;
        float ax = px + ku + 8 * kv, ay = (py + 1.6f * wy[i] - 5 * kv) * 1.1f, dx, dy;
        dx = ax - ix[0].x; dy = ay - iy[0].x * 1.1f;
        float q = 1 - (dx * dx + dy * dy) * en;
        dx = ax - ix[1].x; dy = ay - iy[1].x * 1.1f;
        float s = 1 - (dx * dx + dy * dy) * en;
        q = q > 0 ? q * q * ig[0] : 0; s = s > 0 ? s * s * ig[1] : 0;
        l[n] = (uint8_t)(sin01(.34f + .3f * kal + .56f * (q + s - q * s) * (.35f + .65f * kal)) * 255);
      }
      sa0[j] = a; sa1[j] = son;
    }
    sa0[GH] = 99; sa1[GH] = -1;
  }

  // Geçiş yoksa (karelerin çoğu) hızlı yol: önce dikey, sonra yatay karıştırır; sonuç boyaGenel ile bit bit aynı (2.9.39)
  void boya(uint16_t *T, bool gecis) const { if (gecis) boyaGenel(T, true); else boyaHizli(T); }
  void boyaHizli(uint16_t *T) const {
    static const uint8_t DESEN[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    const int is = (int)(isik * 256);
    const int Z0 = (int)(ZEMIN[0] * 16), Z1 = (int)(ZEMIN[1] * 16), Z2 = (int)(ZEMIN[2] * 16);
    int D[GW + 1], LW[GW + 1], W[GW + 1];
    for (int yy = 0; yy < ALT; yy++) {
      int j = yy >> 1, a0 = sa0[j] < sa0[j + 1] ? sa0[j] : sa0[j + 1], a1 = sa1[j] > sa1[j + 1] ? sa1[j] : sa1[j + 1];
      if (a1 < 0) continue;
      int fy = yy & 1 ? 3 : 1, gy = 4 - fy, xb = a0 * 2 - 2, xs = a1 * 2 + 3;
      if (xb < 0) xb = 0;
      if (xs > GEN) xs = GEN;
      const int i0 = xb >> 1, i1 = ((xs - 1) >> 1) + 1, r = j * GW;
      const int16_t *d0 = d + r, *d1 = d0 + GW; const uint8_t *l0 = l + r, *l1 = l0 + GW, *c0 = c + r, *c1 = c0 + GW;
      for (int i = i0; i <= i1; i++) { D[i] = d0[i] * gy + d1[i] * fy; LW[i] = l0[i] * gy + l1[i] * fy; W[i] = c0[i] * gy + c1[i] * fy; }
      uint16_t *sat = T + yy * GEN;
      const uint8_t *des = DESEN + (yy & 3) * 4;
      for (int X = xb; X < xs; X++) {
        const int i = X >> 1; int a, L, w;
        if (X & 1) { a = D[i] + 3 * D[i + 1]; if ((a >> 2) <= -128) continue; L = LW[i] + 3 * LW[i + 1]; w = W[i] + 3 * W[i + 1]; }
        else { a = 3 * D[i] + D[i + 1]; if ((a >> 2) <= -128) continue; L = 3 * LW[i] + LW[i + 1]; w = 3 * W[i] + W[i + 1]; }
        const int al = (a >> 2) + 128;
        const uint8_t *p = pal + (((w * (RW * 257) + (1 << 19)) >> 20) * (RS + 1) + ((L * (RS * 257) + (1 << 19)) >> 20)) * 3;
        int v0 = (p[0] * is) >> 4, v1 = (p[1] * is) >> 4, v2 = (p[2] * is) >> 4;
        if (al < 256) { v0 = Z0 + (((v0 - Z0) * al) >> 8); v1 = Z1 + (((v1 - Z1) * al) >> 8); v2 = Z2 + (((v2 - Z2) * al) >> 8); }
        const int esk = (2 * des[X & 3] + 1) << 15;
        int o0 = (v0 * (31 * 257) + esk) >> 20, o1 = (v1 * (63 * 257) + esk) >> 20, o2 = (v2 * (31 * 257) + esk) >> 20;
        if (o0 > 31) o0 = 31;
        if (o1 > 63) o1 = 63;
        if (o2 > 31) o2 = 31;
        sat[X] = (uint16_t)(o0 << 11 | o1 << 5 | o2);
      }
    }
  }

  void boyaGenel(uint16_t *T, bool gecis) const {
    static const uint8_t DESEN[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};    // 4x4 titretme: geçişte basamak görünmez
    const int is = (int)(isik * 256);
    const int Z[3] = {(int)(ZEMIN[0] * 16), (int)(ZEMIN[1] * 16), (int)(ZEMIN[2] * 16)};
    for (int yy = 0; yy < ALT; yy++) {
      int j = yy >> 1, a0 = sa0[j] < sa0[j + 1] ? sa0[j] : sa0[j + 1], a1 = sa1[j] > sa1[j + 1] ? sa1[j] : sa1[j + 1];
      if (a1 < 0) continue;
      int fy = yy & 1 ? 3 : 1, gy = 4 - fy, xb = a0 * 2 - 2, xs = a1 * 2 + 3;
      if (xb < 0) xb = 0;
      if (xs > GEN) xs = GEN;
      uint16_t *sat = T + yy * GEN;
      const uint8_t *des = DESEN + (yy & 3) * 4;
      for (int X = xb; X < xs; X++) {
        int n = j * GW + (X >> 1), fx = X & 1 ? 3 : 1;
        int A = (4 - fx) * gy, B = fx * gy, C = (4 - fx) * fy, E = fx * fy;
        int al = ((d[n] * A + d[n + 1] * B + d[n + GW] * C + d[n + GW + 1] * E) >> 2) + 128;   // örtü 0-256
        if (al <= 0) continue;
        int L = l[n] * A + l[n + 1] * B + l[n + GW] * C + l[n + GW + 1] * E, w = c[n] * A + c[n + 1] * B + c[n + GW] * C + c[n + GW + 1] * E;
        const uint8_t *p = pal + (((w * (RW * 257) + (1 << 19)) >> 20) * (RS + 1) + ((L * (RS * 257) + (1 << 19)) >> 20)) * 3;
        int h = gecis ? (g[n] * A + g[n + 1] * B + g[n + GW] * C + g[n + GW + 1] * E) >> 4 : 0;
        int o[3], esk = (2 * des[X & 3] + 1) << 15;
        for (int i = 0; i < 3; i++) {
          int v = (p[i] * is) >> 4;                                                            // 1/16 birim
          if (h) v += (((int)SAAT[i] * 16 - v) * h) >> 8;
          if (al < 256) v = Z[i] + (((v - Z[i]) * al) >> 8);
          o[i] = (v * (i == 1 ? 63 * 257 : 31 * 257) + esk) >> 20;
        }
        if (o[0] > 31) o[0] = 31;
        if (o[1] > 63) o[1] = 63;
        if (o[2] > 31) o[2] = 31;
        sat[X] = (uint16_t)(o[0] << 11 | o[1] << 5 | o[2]);
      }
    }
  }
};

}  // namespace lav
