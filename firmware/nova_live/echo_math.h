// Yankı silme (Aşama 3) için donanımdan bağımsız hesaplar. Masaüstünde de sınanır.
//
//   rmsOf / dbOf      : seviye (32767 = tam ölçek, 0 dBFS)
//   findLag           : hoparlöre giden sesin mikrofona kaç örnek sonra ulaştığı (çapraz ilinti)
//   EchoGate          : Nova konuşurken mikrofon sesini modele verip vermeme kararı
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <math.h>

namespace echomath {

static inline float rmsOf(const int16_t *x, size_t n) {
  if (!n) return 0;
  double s = 0;
  for (size_t i = 0; i < n; i++) s += (double)x[i] * x[i];
  return (float)sqrt(s / n);
}
static inline float dbOf(float rms) { return rms > 0.5f ? 20.0f * log10f(rms / 32767.0f) : -96.0f; }

struct LagResult {
  int lag = -1;          // örnek (16 kHz)
  float quality = 0;     // tepe / ortalama |ilinti|; 8'in üstü güvenilir
};

// mic[0..n) ile ref arasındaki gecikmeyi bulur. ref, mic'ten dMax örnek önce başlar:
// mic[k] için aday gecikme d'nin referansı ref[k + dMax - d] (0 <= d <= dMax).
// Önce dörde indirilmiş sinyalle kaba arama, sonra tam hızda ±6 örnek.
// yield() uzun döngüde ara sıra çağrılır (kartta bekçi köpeği için).
template <typename Yield>
LagResult findLag(const int16_t *mic, const int16_t *ref, int n, int dMax, Yield yield) {
  LagResult r;
  const int nd = n / 4, dd = dMax / 4, rd = nd + dd;
  float *m4 = new float[nd], *r4 = new float[rd];
  for (int i = 0; i < nd; i++) m4[i] = (float)mic[4 * i] + mic[4 * i + 1] + mic[4 * i + 2] + mic[4 * i + 3];
  for (int i = 0; i < rd; i++) r4[i] = (float)ref[4 * i] + ref[4 * i + 1] + ref[4 * i + 2] + ref[4 * i + 3];
  float best = 0;
  int bestC = 0;
  double sumAbs = 0;
  for (int c = 0; c <= dd; c++) {
    const float *rp = r4 + dd - c;
    float s = 0;
    for (int i = 0; i < nd; i++) s += m4[i] * rp[i];
    float a = fabsf(s);
    sumAbs += a;
    if (a > best) { best = a; bestC = c; }
    if ((c & 63) == 63) yield();
  }
  delete[] m4;
  delete[] r4;
  r.quality = (float)(best / (sumAbs / (dd + 1) + 1e-9));
  int lo = bestC * 4 - 6, hi = bestC * 4 + 6;
  if (lo < 0) lo = 0;
  if (hi > dMax) hi = dMax;
  int64_t bestF = -1;
  for (int d = lo; d <= hi; d++) {
    const int16_t *rp = ref + dMax - d;
    int64_t s = 0;
    for (int k = 0; k < n; k++) s += (int32_t)mic[k] * rp[k];
    if (s < 0) s = -s;
    if (s > bestF) { bestF = s; r.lag = d; }
  }
  yield();
  return r;
}

// Nova konuşurken (referans sesliyken) yankı silmenin çıkışı, artık yankının belirgin üstündeyse
// "kullanıcı konuşuyor" sayılır; değilse modele sessizlik gider. Referans sessizken kapı hep açıktır.
// Bir kez açılınca kısa bir süre açık kalır (hece aralarında kesilmesin).
//
// Eşik iki kaynaktan büyük olanı + pay:
//   - 'a' ölçümündeki oran (hışırtıyla; 32-35 dB bastırma verir)
//   - oturumda canlı ölçülen oran: Nova konuşurken çıkış/referans oranının %80'lik dilimi. Konuşmada
//     bastırma 12-17 dB'e düşüyor (2.4.3 ve 2.8.0 kayıtları); yalnız ölçüme bakan eşik her parçada
//     delindiği için kapı %90-100 açık kalıyor, model kendi sesinin artığını duyuyordu.
// Referansın kendisi değil yavaş sönen zarfı kullanılır: hece bitince referans düşer ama odadaki yankı
// bir süre daha gelir; anlık referansla oran fırlar ve kapı açılırdı.
struct EchoGate {
  float baseDb = -20;        // ölçülen artık / referans (dB)
  float liveDb = -20;        // canlı ölçülen oranın %80'lik dilimi (dB)
  float marginDb = 8;
  float farMin = 60;         // referans zarfı bunun altındaysa Nova susuyor sayılır (~-55 dBFS)
  float nearFloor = 40;      // Nova konuşurken kullanıcı sesi için en düşük seviye (yankı silme girişinin ölçeğinde)
  float envDecay = 0.8f;     // zarf parça başına bu oranla söner (32 ms'de -1,9 dB)
  float refEnv = 0;
  int hangChunks = 8;        // açıldıktan sonra açık kalma (parça)
  int hang = 0;
  int hit = 0;               // eşiğin hemen üstündeki ardışık parça sayısı (tek parçalık patlamalı harf yankısını eler)
  // Ses kısma için (2.8.7): eşiğe yakın ses (kullanıcı konuşmaya başlıyor olabilir). Eşiğin duckFrac katını
  // ardışık nearNeed parça aşarsa ya da kapı açıksa "aday" olur; ses kısılınca yankı düşer, söz eşiği geçer.
  // 2.8.7'de (eşiğin 6 dB altı, 2 parça) Nova tek başına konuşurken ~5 sn'de 1-3 kez kısıldı, duyuldu;
  // 2.8.8'de 4 dB / 3 parça.
  float duckFrac = 0.63f;    // eşiğin 4 dB altı
  int nearNeed = 3;          // ardışık parça (~96 ms)
  int nearRun = 0;
  static constexpr float LIVE_BAND_DB = 3.0f;   // canlı oranın hızlı öğrenildiği bant (üstü yavaş)
  bool candidate = false;
  // Net söz (2.9.16): Nova konuşurken çıkış eşiğin netDb üstünde ardışık netNeed parça kalırsa "net": sesi kısmak
  // için. Sızan yankı eşiğin hemen üstünde kalır (0-5 dB); araya giren kullanıcı 15-25 dB üstünde (28 Kasım WAV'ı).
  float netDb = 10.0f;
  int netNeed = 3;           // ardışık parça (~96 ms)
  int netRun = 0;
  bool net = false;
  float esik = 0;            // son parçadaki kapı eşiği (2.9.28: hızlı kesme sayacı kullanıyor)
  uint32_t liveN = 0;        // canlı orana katılan parça sayısı (açılıştan beri)
  void set(float residRefDb, float margin, int hangN) {
    if (residRefDb != baseDb || !liveN) liveDb = residRefDb;   // ölçüm değiştiyse canlı tahmin baştan
    baseDb = residRefDb;
    marginDb = margin;
    hangChunks = hangN;
    refEnv = 0;
    hang = 0;
    hit = 0;
  }
  float thresholdDb() const { return (liveDb > baseDb ? liveDb : baseDb) + marginDb; }
  // refRms: bu parçanın hizalanmış referansı, outRms: yankı silmenin çıkışı
  bool decide(float refRms, float outRms) {
    refEnv = refRms > refEnv * envDecay ? refRms : refEnv * envDecay;
    bool far = refEnv > farMin;
    if (!far) { hang = 0; hit = 0; nearRun = 0; candidate = false; netRun = 0; net = false; return true; }
    float ratioDb = dbOf(outRms) - dbOf(refEnv);
    float thr = refEnv * powf(10.0f, thresholdDb() / 20.0f);
    if (thr < nearFloor) thr = nearFloor;
    esik = thr;
    bool userish = outRms > thr || hang > 0;     // bu parça kullanıcı sesi sayılıyor (ya da açık kalma süresinde)
    // Canlı oran: yalnızca Nova bu parçada gerçekten ses çıkarırken (hece/kelime arası sönme kuyruğunda
    // referans 0 iken güncellenirse eşik hızla düşer ve sonraki "B/P/K" harfinde kendi yankısıyla açılır).
    // İlk ~2 sn (liveN < 60) hızlı öğrenir (açılışta ölçüm değeri gerçeğin çok altında kalıyor, 2.8.5).
    // Sonra kullanıcı sesi sayılan parçalardan çok yavaş öğrenir: yoksa araya giren kullanıcının sesini
    // yankı sanıp eşiği yükseltir ve 0,5 sn sonra onu da keser (2.8.6, t_echo 3b).
    if (refRms > farMin * 4 && refRms >= refEnv * 0.6f) {
      float adim;
      if (liveN < 60) adim = ratioDb > liveDb ? (ratioDb > liveDb + 6.0f ? 1.2f : 0.4f) : -0.05f;
      // Canlı orandan 3 dB'ten fazla yukarıdaki parça da kullanıcı olabilir (eşiğin altında kalan kısık söz):
      // yavaş öğrenilir. 2.9.0'a kadar bunlar hızlı öğreniliyordu; kullanıcı eşiğin biraz altında konuştukça
      // eşik saniyede ~12 dB tırmanıyor, araya girmek için gittikçe bağırmak gerekiyordu (22 Ekim 0348 kaydı:
      // eşik -14'ten -8 dB'e).
      else if (userish) adim = ratioDb > liveDb ? 0.02f : 0.0f;   // sızan yankı yine de ~10 sn'de öğrenilir
      else if (ratioDb > liveDb + LIVE_BAND_DB) adim = 0.005f;      // gerçek yankı artışı bandın içinden öğrenilir
      else adim = ratioDb > liveDb ? 0.4f : -0.05f;
      liveDb += adim;
      if (liveDb < baseDb) liveDb = baseDb;
      if (liveDb > baseDb + 30) liveDb = baseDb + 30;
      liveN++;
    }
    nearRun = outRms > thr * duckFrac ? nearRun + 1 : 0;
    candidate = nearRun >= nearNeed;
    // Yalnızca Nova bu parçada gerçekten ses çıkarırken: sustuktan sonra zarf sönerken gelen söz kısma sayılmaz
    netRun = (refRms > farMin && outRms > thr * powf(10.0f, netDb / 20.0f)) ? netRun + 1 : 0;
    net = netRun >= netNeed;
    if (outRms > thr) {
      if (hang > 0 || outRms > thr * 1.35f || ++hit >= 2) { hang = hangChunks; candidate = true; return true; }
      return false;
    }
    hit = 0;
    if (hang > 0) { hang--; candidate = true; return true; }
    return false;
  }
};

// Hızlı kesme sayacı (2.9.28): Nova konuşurken kullanıcının ne kadar süredir konuştuğu (ms). link.cpp bunu
// GPTLIVE_FAST_CUT_MS ile karşılaştırıp dökümü beklemeden keser. 2.9.25'teki sayaç parça başına "Nova bu 32 ms'de
// ses çıkarıyor mu" (refRms > farMin) sorusuyla sıfırlanıyordu: Nova'nın kelime arası boşluklarında her seferinde
// sıfıra döndü, EchoGate::net de bu boşluklarda ve sessiz harflerde düştüğü için 30 Kasım 19:43 kaydında 8 kesmenin
// hiçbirinde 550 ms'ye varmadı (Antigravity'nin özeti: net söz dökümden 765-1602 ms önce görülmüştü).
// Şimdi: başlangıç EchoGate::net (eşiğin netDb üstünde ardışık parçalar: yankı değil, gerçek söz). Sonra çıkışın
// eşiğin devamDb üstünde kaldığı her parça sayılır (sızan yankı eşiğin 0-5 dB üstünde, söz 15-25 dB üstünde);
// aradaki boşluk sayılmaz ama boslukSinir'i aşmadıkça sözü bölmez. Nova'nın sustuğu, referans zarfının
// farMin'in altına düştüğü an (kelime arası değil, gerçek susma) sıfırlanır.
struct NetSozSayac {
  float devamDb = 5.0f;
  uint32_t boslukSinir = 220;   // ms
  uint32_t sozMs = 0, boslukMs = 0;
  void sifirla() { sozMs = boslukMs = 0; }
  // novaKonusuyor: EchoGate::refEnv > farMin; net/netRun: EchoGate; outRms: yankı silme çıkışı; esik: EchoGate::esik
  uint32_t adim(bool novaKonusuyor, bool net, int netRun, float outRms, float esik, uint32_t parcaMs) {
    if (!novaKonusuyor) { sifirla(); return 0; }
    if (!sozMs) {
      if (net) { sozMs = (uint32_t)netRun * parcaMs; boslukMs = 0; }
      return sozMs;
    }
    if (net || outRms > esik * powf(10.0f, devamDb / 20.0f)) {
      sozMs += parcaMs;
      boslukMs = 0;
    } else if ((boslukMs += parcaMs) > boslukSinir) {
      sifirla();
    }
    return sozMs;
  }
};

// Referans hizası (2.9.12): referans sayacı ile mikrofon sayacı arasındaki fark (refOff). Hoparlör ve
// mikrofon aynı saatten türediği için gerçek fark sabittir; yalnızca bir akış atlarsa (DMA boşalması,
// mikrofon saatinin yeniden kurulması) birden değişir. Fark her okumada iki görevin zaman damgasından
// çıkarılır ve görevlerin uyanma gecikmesi kadar titrer: son 15 ölçümün ortancası bile birkaç örnek
// gezer. 23 Kasım 18:59 kaydının WAV'ında iki cümle arasında hiza 1-4 örnek kaymış görünüyor; tek
// örneklik kayma 2 kHz'te silmeyi birkaç dB'e indirir ve yankı silme her kaymada yeniden öğrenir.
// Bu yüzden ortanca oturduktan sonra değer sabit tutulur; ortanca sabit değerden 'esik' örnekten fazla
// uzaklaşır ve art arda 'kalici' ölçüm uzak kalırsa (gerçek atlama) yeni değere geçilir.
// 2.9.21: eşik 16 -> 80 örnek. Gerçek atlama en az bir DMA bloğudur (hoparlör 240 örnek @24 kHz = 160 @16 kHz,
// mikrofon 320); 80 (yarım blok) altındaki her değişim ölçüm gürültüsüdür. 29 Kasım 02:11 kaydında (WebRTC,
// işlemci yükü yüksek) ortanca 30-60 örnek gidip geldi, 224 sn'de 127 kez yeniden hizalandı ve yankı silme
// her seferinde yeniden öğrendiği için oturamadı (bastırma 20-25 dB'den 5-10 dB'e düştü). WebSocket'te
// titreşim en çok 11 örnekti; orada davranış değişmez.
struct RefHiza {
  int esik = 80;             // örnek (5 ms, yarım blok); bundan küçük farklar titreşim sayılır
  int kalici = 10;           // ardışık uzak ölçüm (~200 ms)
  int32_t deger = 0;         // kullanılan fark
  bool oturdu = false;
  int uzakN = 0;
  uint32_t atlama = 0;       // oturduktan sonra yeni değere geçiş sayısı
  int32_t sapma = 0;         // ortancanın sabit değerden en büyük farkı (son okumadan beri)
  void sifirla() { oturdu = false; uzakN = 0; }
  // ortanca: son ölçümlerin ortancası; dolu: ölçüm geçmişi doldu (oturmak için).
  // Dönüş: oturduktan sonra değer değiştiyse true (kayda yazmak için).
  bool besle(int32_t ortanca, bool dolu) {
    if (!oturdu) {
      deger = ortanca;
      if (dolu) { oturdu = true; uzakN = 0; }
      return false;
    }
    int32_t f = ortanca - deger, a = f < 0 ? -f : f;
    if (a > sapma) sapma = a;
    if (a <= esik) { uzakN = 0; return false; }
    if (++uzakN < kalici) return false;
    deger = ortanca;
    uzakN = 0;
    atlama++;
    return true;
  }
  int32_t sapmaAl() { int32_t s = sapma; sapma = 0; return s; }
};

// Bantlara ayrılmış seviye (2.9.12): 1 kHz altı 2. dereceden Butterworth alçak geçiren (16 kHz).
// Üst bant = toplam - alt bant (enerji olarak; yaklaşık). Yankı silmenin 1 kHz altında iyi, üstünde
// zayıf kaldığı kayıtta görüldü; kayıt satırı bunu bantlara ayırıp gösterir.
struct AltBant {
  float z1 = 0, z2 = 0;
  // fc = 1000 Hz, fs = 16000 Hz, Q = 0.7071 (çift doğrusal dönüşüm)
  static constexpr float B0 = 0.02995458f, B1 = 0.05990916f, B2 = 0.02995458f, A1 = -1.45424359f, A2 = 0.57406192f;
  // x[0..n) için alt bant enerjisi (toplam kare); toplam enerji 'hep'e yazılır
  double enerji(const int16_t *x, size_t n, double &hep) {
    double lo = 0, all = 0;
    for (size_t i = 0; i < n; i++) {
      float v = (float)x[i];
      float y = B0 * v + z1;
      z1 = B1 * v - A1 * y + z2;
      z2 = B2 * v - A2 * y;
      lo += (double)y * y;
      all += (double)v * v;
    }
    hep = all;
    return lo;
  }
};

// Ses kısma kazancı (çalma görevinde blok başına): hedefe hızlı iner (2 blok), yavaş çıkar (~150 ms).
struct DuckGain {
  float g = 1.0f;
  // target: 1 ya da kısık kazanç. Dönüş: bu bloğun sonundaki kazanç (blok içinde g0'dan buna doğrusal geçilir)
  float step(float target) {
    if (target < g) g = g - (1.0f - target) * 0.5f < target ? target : g - (1.0f - target) * 0.5f;
    else if (target > g) g = g + 0.07f > target ? target : g + 0.07f;
    return g;
  }
};

}  // namespace echomath
