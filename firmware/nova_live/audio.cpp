// Nova V2 — ses katmanı
//
// Mikrofonlar: I2S1, 16 kHz, 32 bit stereo. İki INMP441 aynı hatta,
//              biri sol biri sağ kanalı dolduruyor.
// Amfiler:     I2S0, 24 kHz, 16 bit stereo. Tek I2S çıkışı iki amfinin
//              pinlerine birden yönlendiriliyor. Amfilerin SD pini boşta
//              olduğu için (L+R)/2 çalıyorlar; iki kanala aynı örnek yazılır.
#include "audio.h"
#include "link.h"
#include "netlog.h"
#include <math.h>
#include "play_engine.h"
#include "resample.h"
#include "loudness.h"
#include "psbuf.h"
#include "driver/i2s_std.h"
#include "driver/gpio.h"
#include "soc/i2s_periph.h"
#include "soc/gpio_sig_map.h"
#include "esp_rom_gpio.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/idf_additions.h"
#include "esp_heap_caps.h"
#include "echo_math.h"
#include "seskayit.h"
extern "C" {
#include "esp_aec.h"
}

static i2s_chan_handle_t txChan = nullptr;
static i2s_chan_handle_t rxChan = nullptr;
static QueueHandle_t micQ = nullptr;
static const int MIC_Q_N = 6;                 // en az derinlik (480 ms; PSRAM yoksa)
// 2.9.39: oturumda 3 sn. Ağ takılınca gönderim bekliyor; 480 ms'de sözün ortası atılıyordu (21 Aralık: 39 parça, ~3 sn)
static const int MIC_Q_OTURUM = 38;
static int micQKap = MIC_Q_N;                 // kuyruğun gerçek boyu (ön kayıt için büyük, PSRAM'de)
static volatile int micQSinir = MIC_Q_N;      // şu an izin verilen derinlik (micDerinKuyruk)
static TaskHandle_t playH = nullptr, micH = nullptr;
static volatile bool running = false;
static volatile uint32_t micDrops = 0;

static PlayEngine engine;
static uint8_t *ringMem = nullptr;
static size_t ringCap = 0;
static volatile int volumePct = DEFAULT_VOLUME;
static volatile bool kapiOgren = false;       // ses açıldı: kapı artık yankının oranını yeniden öğrensin (2.9.41)

static volatile uint16_t lvlSpk = 0, lvlMicL = 0, lvlMicR = 0;
static Loudness loud;        // çalma yolunda: süzgeç + kazanç + sınırlayıcı + ses ayarı

// ---------- hoparlör arayüzü ----------
size_t spkWrite(const uint8_t *data, size_t len) { return engine.write(data, len); }
void spkFlush() { engine.flush(); }
void spkSoftFlush(int fadeMs) {
  if (fadeMs <= 0) engine.flush();
  else engine.softFlush((size_t)SPK_RATE * (size_t)fadeMs / 1000);
}
void spkHold(int fadeMs) { engine.hold((size_t)SPK_RATE * (size_t)fadeMs / 1000); }
void spkResume() { engine.resume(); }
void spkMarkEnd() { engine.markEnd(); }

void spkSetVolume(int percent) {
  percent = constrain(percent, 0, 100);
  if (percent > volumePct) kapiOgren = true;
  volumePct = percent;
  // Kulağa doğrusal gelsin diye karesel eğri: %50 = 0.25 (V1'deki seviye)
  float g = percent / 100.0f;
  engine.setGainQ15(32768);             // çalma motoru sesi olduğu gibi verir; ses ayarı sınırlayıcıdan sonra uygulanır
  loud.setVolume(g * g);
}

int spkGetVolume() { return volumePct; }
uint32_t spkBufferedMs() { return (uint32_t)(engine.count() / 2) * 1000UL / SPK_RATE; }
size_t spkFree() { size_t used = engine.count(); return ringCap > used + 2 ? ringCap - 2 - used : 0; }
bool audioIsPlaying() { return engine.isActive(); }
bool audioTakePlayStart() { return engine.takeStart(); }
bool audioTakePlayEnd() { return engine.takeEnd(); }

uint16_t spkLevel()      { return lvlSpk; }
uint16_t micLevelLeft()  { return lvlMicL; }
uint16_t micLevelRight() { return lvlMicR; }
uint32_t spkOverflowCount() { return engine.overflowCount(); }
uint32_t spkUnderrunCount() { return engine.underrunCount(); }
uint32_t micDropCount()     { return micDrops; }
void audioStackFree(uint32_t *playB, uint32_t *micB) {
  if (playB) *playB = playH ? (uint32_t)uxTaskGetStackHighWaterMark(playH) : 0;
  if (micB)  *micB  = micH  ? (uint32_t)uxTaskGetStackHighWaterMark(micH)  : 0;
}
void spkSetBoostDb(float db) { loud.setBoostDb(db); }
void spkSetPrebufMs(int ms) {
  if (ms < 20) ms = 20;
  engine.setPrebuf((size_t)SPK_RATE * 2 * (size_t)ms / 1000);
}

// Görevlerin çalışma tamponları PSRAM'de (audioBegin alır): iç RAM şifreli bağlantıya kalsın.
// I2S sürücüsü okurken / yazarken kendi DMA tamponuna kopyaladığı için bunların PSRAM'de olması sorun değil.
static int16_t *playMono = nullptr;           // SPK_BLOCK örnek
static int16_t *playStereo = nullptr;         // SPK_BLOCK * 2 örnek
static int32_t *micRaw = nullptr;             // MIC_RAW_N kelime: 20 ms stereo
static int16_t *micFrame = nullptr;           // MIC_FRAME_SAMPLES örnek
static uint8_t *micDrop = nullptr;            // MIC_FRAME_BYTES
static const size_t MIC_RAW_N = 320 * 2;

// ---------- yankı silme: referans ----------
// Hoparlöre giden son ses (ses ayarı ve gürlük artırmadan sonra) 16 kHz'e indirilip bu halkada tutulur.
// Hoparlör ve mikrofon aynı saatten türer (24 ve 16 kHz, tam 3:2) ve ikisi de hiç durmadan akar; bu
// yüzden iki sayaç arasındaki fark sabit kalır. Fark, iki görevin son okuma / yazma anlarından ölçülür
// (refOff). Hoparlöre yazılan bir örneğin mikrofona ulaşma süresi (DMA kuyrukları + hava) ise 'a'
// ölçümüyle bulunur (echoDelay). Mikrofon örneği m'nin yankısı, referans örneği m + refOff - echoDelay'dir.
static const uint32_t REF_N = 65536;            // ~4 sn, 2'nin kuvveti
// Yankı silmenin girişindeki pay (config.h ECHO_IN_HEADROOM_DB): giriş kısılır, çıkış aynı kadar yükseltilir.
// Seviye satırları kısılmamış mikrofonun ölçeğinde yazılır (ECHO_HEAD_DB eklenir).
static const float ECHO_IN_GAIN = 1.0f / (float)(1 << (ECHO_IN_HEADROOM_DB / 6));
static const float ECHO_HEAD_DB = 6.0206f * (ECHO_IN_HEADROOM_DB / 6);
static inline int16_t sat16(float m) { return m > 32767.0f ? 32767 : (m < -32768.0f ? -32768 : (int16_t)lroundf(m)); }
static int16_t *refRing = nullptr;
static volatile uint32_t refTotal = 0;          // halkaya yazılan toplam örnek
static Downsampler24to16 refDown;
static volatile uint32_t refSeq = 0;            // tek sayıdayken yazılıyor (okuyan yarım değer almasın)
static volatile int64_t refStampUs = 0;         // son hoparlör yazımının anı
static volatile uint32_t refStampTotal = 0;     // o andaki referans sayacı

static bool refStamp(int64_t &us, uint32_t &tot) {
  for (int i = 0; i < 4; i++) {
    uint32_t s = refSeq;
    if (s & 1) { taskYIELD(); continue; }
    us = refStampUs;
    tot = refStampTotal;
    if (refSeq == s) return true;
  }
  return false;
}

// 2.9.19 (ölçüm): net sözün en son başladığı an. Kesmenin zaman çizgisinde
// "ses yankı mı, gerçekten söz mü" sorusuna cihazın kendi cevabı (link.cpp [kesme] satırı).
static volatile uint32_t netBasAt = 0;
uint32_t echoNetSince() { return netBasAt; }
// 2.9.25 (hibrit hızlı kesme): Nova konuşurken kullanıcının söz süresi (ms). 2.9.28: echo_math.h NetSozSayac
static volatile uint32_t netSpeechMs = 0;
static echomath::NetSozSayac netSay;
uint32_t echoNetHeldMs() { return netSpeechMs; }
static volatile bool aecOn;

// ---------- çalma görevi ----------
static void playTask(void *) {
  int16_t *const mono = playMono;
  int16_t *const stereo = playStereo;
  const size_t stereoBytes = SPK_BLOCK * 2 * sizeof(int16_t);
  uint32_t actBlocks = 0, quietBlocks = 0;
  while (running) {
    uint16_t inPeak = engine.renderBlock(stereo, mono, millis());
    // Gürlük artırma: motorun çıkışı (iki kanalda aynı örnek) tek kanal olarak işlenir.
    for (int i = 0; i < SPK_BLOCK; i++) mono[i] = stereo[2 * i];
    loud.statsEnable(inPeak > 0);
    loud.process(mono, mono, SPK_BLOCK);
    uint16_t peak = 0;
    for (int i = 0; i < SPK_BLOCK; i++) {
      int16_t v = mono[i];
      uint16_t a = (uint16_t)(v < 0 ? -(int32_t)v : v);
      if (a > peak) peak = a;
      stereo[2 * i] = v;
      stereo[2 * i + 1] = v;
    }
    lvlSpk = peak;
    if (refRing) {                              // yankı silmenin referansı: hoparlöre giden sesin 16 kHz kopyası
      int16_t r16[SPK_BLOCK * 2 / 3];
      size_t n16 = refDown.process(mono, SPK_BLOCK, r16);
      uint32_t t = refTotal;
      for (size_t i = 0; i < n16; i++) refRing[(t + i) & (REF_N - 1)] = r16[i];
      refTotal = t + (uint32_t)n16;
    }
    // Bir konuşma bitince (1,3 sn sessizlik) gelen sesin seviyesini yaz: kazancı ayarlamak için.
    // 1,3 sn: cümle arası duraklamada satır bölünmesin (GPT-Live yarım saniyeyi aşan duraklamalar yapıyor).
    if (inPeak > 0) { actBlocks++; quietBlocks = 0; }
    else if (actBlocks && ++quietBlocks >= 130) {
      if (actBlocks >= 50)                      // 2.9.41: her cevapta (sesin oturumdan oturuma değişip değişmediği görülsün)
        Log.printf("[ses] çalınan %.1f sn | gelen ses: tepe %.1f dB, ortalama %.1f dB | sınırlayıcı en çok %.1f dB kıstı | ses ayarı %%%d\n",
                      loud.statSamples() / (float)SPK_RATE, loud.statPeakDb(), loud.statRmsDb(), loud.statLimitDb(), (int)volumePct);
      loud.clearStats();
      actBlocks = 0;
    }
    size_t written = 0;
    // Ses yokken de sessizlik yazılır: saat hiç durmaz, amfi açılıp kapanmaz.
    i2s_channel_write(txChan, stereo, stereoBytes, &written, portMAX_DELAY);
    refSeq = refSeq + 1;                        // yazım bitti: an ve sayaç birlikte kaydedilir
    refStampUs = esp_timer_get_time();
    refStampTotal = refTotal;
    refSeq = refSeq + 1;
  }
  vTaskDelete(nullptr);
}

// ---------- mikrofon öz-testi ve tanısı ----------
// Açılışta mikrofonlardan veri gelip gelmediğine bakılır. Gelmiyorsa ESP kendi
// pinlerini ölçer: saat gerçekten çıkıyor mu, hatlar bir yere kısa mı, teller
// başka sırada mı. Sonuç Serial'e "[mik]" satırları olarak yazılır.
static volatile uint8_t micState = MIC_UNKNOWN;
static volatile bool micBusy = false;
static char micText[180] = "test ediliyor";
static bool rxOn = false;
static int micPinSck = PIN_MIC_SCK, micPinWs = PIN_MIC_WS, micPinSd = PIN_MIC_SD;

static volatile bool micRetestReq = false;
// Hangi mikrofon kullanılıyor: 0 = ikisinin ortalaması, 1 = yalnız sol, 2 = yalnız sağ.
// MIC_MODE 0 iken canlı izleme belirler: biri bozulursa sağlam olanla devam edilir.
static volatile int micUse = MIC_MODE;
uint8_t micDiag() { return micState; }
// Canlı izleme: son 250 ms'lik pencerede kanal gerçek mikrofon verisi taşıyor mu
static volatile bool liveAlive[2] = {false, false};
static volatile uint8_t liveChgPct[2] = {0, 0};
bool micAlive(int ch) { return liveAlive[ch & 1]; }
int micChangePct(int ch) { return liveChgPct[ch & 1]; }
void micRetest() { micRetestReq = true; }
const char *micDiagText() { return micText; }

static const int MIC_PINS[3] = {PIN_MIC_SCK, PIN_MIC_WS, PIN_MIC_SD};
static const char *const MIC_PIN_NAMES[3] = {"SCK", "WS", "SD"};

static void rxEnable()  { if (!rxOn) { i2s_channel_enable(rxChan);  rxOn = true;  } }
static void rxDisable() { if (rxOn)  { i2s_channel_disable(rxChan); rxOn = false; } }

// Üç mikrofon pinini de boşa alır (giriş, çekme yok, normal sürüş gücü).
static void micPinsRelease() {
  for (int i = 0; i < 3; i++) {
    gpio_num_t p = (gpio_num_t)MIC_PINS[i];
    gpio_set_pull_mode(p, GPIO_FLOATING);
    gpio_set_drive_capability(p, GPIO_DRIVE_CAP_DEFAULT);
    gpio_set_direction(p, GPIO_MODE_INPUT);
  }
}

// Saat hatlarının (SCK, WS) sürüş gücü: 0 en zayıf (~5 mA) ... 3 en güçlü (~40 mA).
// Hatta bir yük varsa güçlü sürüş, mikrofona ulaşan saat seviyesini biraz yükseltir.
static const int micDrive = MIC_DRIVE;
static void applyMicDrive(int sck, int ws) {
  gpio_set_drive_capability((gpio_num_t)sck, (gpio_drive_cap_t)micDrive);
  gpio_set_drive_capability((gpio_num_t)ws, (gpio_drive_cap_t)micDrive);
}

// Mikrofon I2S'inin örnekleme hızı. Normalde MIC_RATE (16 kHz, SCK 1,024 MHz). Mikrofonlar
// tam hızda cevap vermezse yarı hıza (8 kHz, SCK 512 kHz) inilir ve ses yazılımda 16 kHz'e tamamlanır.
static volatile int micRate = MIC_RATE;
static void rxEnable();
static void rxDisable();
static void micSetClock(int hz) {
  rxDisable();
  i2s_std_clk_config_t c = I2S_STD_CLK_DEFAULT_CONFIG((uint32_t)hz);
  i2s_channel_reconfig_std_clock(rxChan, &c);
  rxEnable();
  micRate = hz;
}

// Hangi mikrofonlardan veri geldiğini anlatan metinler (bit 0 = sol, bit 1 = sağ).
static const char *const MIC_MASK_TXT[4] = {
  "mikrofonlardan veri gelmiyor (çalışırken kesildi)",
  "sol tamam, SAĞ MİKROFONDAN VERİ YOK", "sağ tamam, SOL MİKROFONDAN VERİ YOK", "tamam"};
// Normal hızda değilsek durum metninin sonuna eklenen not.
static const char *rateNote() { return micRate == MIC_RATE ? "" : " (yarı hızda, 8 kHz)"; }

static void micSetPins(int sck, int ws, int sd) {
  rxDisable();
  micPinsRelease();                 // eski saat çıkışı başka pinde asılı kalmasın
  i2s_std_gpio_config_t g = {};
  g.mclk = I2S_GPIO_UNUSED;
  g.bclk = (gpio_num_t)sck;
  g.ws = (gpio_num_t)ws;
  g.dout = I2S_GPIO_UNUSED;
  g.din = (gpio_num_t)sd;
  i2s_channel_reconfig_std_gpio(rxChan, &g);
  rxEnable();
  micPinSck = sck; micPinWs = ws; micPinSd = sd;
  applyMicDrive(sck, ws);
}

// Açılıştan beri sayaçlar: 250 ms'lik pencere sayısı, sol / sağ mikrofonun canlı olduğu pencereler, kesinti sayısı.
static volatile uint32_t healthWin = 0, healthL = 0, healthR = 0, healthOutages = 0;
void micHealth(uint32_t *windows, uint32_t *left, uint32_t *right, uint32_t *outages) {
  *windows = healthWin; *left = healthL; *right = healthR; *outages = healthOutages;
}

struct MicStats {
  uint32_t n;
  int32_t mn[2], mx[2];
  uint32_t changes[2];              // bir önceki örnekten farklı olanlar
  uint32_t big[2];                  // tam ölçeğe yakın olanlar
  uint32_t raw[2][3];               // ilk üç ham kelime
};

// ms boyunca okur ve kanal başına istatistik çıkarır.
static void micProbe(int ms, MicStats &s) {
  static int32_t *probeBuf = nullptr;           // PSRAM'de, ilk testte alınır
  int32_t *buf = psLazy(probeBuf, MIC_RAW_N);
  memset(&s, 0, sizeof(s));
  if (!buf) return;
  s.mn[0] = s.mn[1] = INT32_MAX;
  s.mx[0] = s.mx[1] = INT32_MIN;
  int32_t prev[2] = {0, 0};
  int skip = 6;                     // tamponda bekleyen eski 120 ms atılır
  uint32_t start = millis();
  while (millis() - start < (uint32_t)ms + 120) {
    size_t got = 0;
    if (i2s_channel_read(rxChan, buf, MIC_RAW_N * sizeof(int32_t), &got, pdMS_TO_TICKS(200)) != ESP_OK) continue;
    if (skip > 0) { skip--; continue; }
    for (size_t i = 0; i < got / 8; i++) {
      for (int c = 0; c < 2; c++) {
        if (s.n < 3) s.raw[c][s.n] = (uint32_t)buf[2 * i + c];
        int32_t v = buf[2 * i + c] >> 8;          // 24 bit örnek
        if (v < s.mn[c]) s.mn[c] = v;
        if (v > s.mx[c]) s.mx[c] = v;
        if (v != prev[c]) s.changes[c]++;
        if (v >= (1 << 22) || v <= -(1 << 22)) s.big[c]++;
        prev[c] = v;
      }
      s.n++;
    }
  }
}

// Canlı mikrofon: neredeyse her örnek bir öncekinden farklıdır (kendi gürültüsü)
// ve değerler tam ölçekte gezmez. Boştaki ya da kısa hat bunu sağlamaz.
static bool chanAlive(const MicStats &s, int c) {
  if (s.n < 1000) return false;
  if ((int64_t)s.mx[c] - s.mn[c] <= 32) return false;      // 0 / -1 arasında gidip gelen boş hat
  return s.changes[c] * 100 / s.n >= 60 && s.big[c] * 100 / s.n < 10;
}

static void printStats(const char *baslik, const MicStats &s) {
  if (s.n == 0) { Log.printf("[mik] %s: I2S'ten hiç örnek okunamadı\n", baslik); return; }
  Log.printf("[mik] %s: %u örnek | L %ld..%ld değişim %%%u ham %08lx %08lx %08lx | R %ld..%ld değişim %%%u ham %08lx %08lx %08lx\n",
                baslik, (unsigned)s.n,
                (long)s.mn[0], (long)s.mx[0], (unsigned)(s.n ? s.changes[0] * 100 / s.n : 0),
                (unsigned long)s.raw[0][0], (unsigned long)s.raw[0][1], (unsigned long)s.raw[0][2],
                (long)s.mn[1], (long)s.mx[1], (unsigned)(s.n ? s.changes[1] * 100 / s.n : 0),
                (unsigned long)s.raw[1][0], (unsigned long)s.raw[1][1], (unsigned long)s.raw[1][2]);
}

// Pinin 2000 okumada yüzde kaç "1" olduğu. Okuma aralığı bilerek düzensiz:
// saat sinyaliyle aynı adıma düşüp hep aynı yeri okumasın.
static int pinHighPct(int pin, int samples = 2000) {
  int hi = 0;
  for (int i = 0; i < samples; i++) {
    hi += gpio_get_level((gpio_num_t)pin);
    esp_rom_delay_us(17 + (i & 15));
  }
  return hi * 100 / samples;
}

// WS pinindeki yükselen kenarları 20 ms sayar. 16000 civarı çıkmalı.
static int wsFreqHz(int pin) {
  int edges = 0, last = gpio_get_level((gpio_num_t)pin);
  int64_t t0 = esp_timer_get_time();
  while (esp_timer_get_time() - t0 < 20000) {
    int v = gpio_get_level((gpio_num_t)pin);
    if (v && !last) edges++;
    last = v;
  }
  return edges * 50;
}

// Bir hattı en zayıf sürüşle (yaklaşık 5 mA) önce 1'e, sonra 0'a iter ve
// bıraktıktan sonra ne olduğuna bakar. Sağlam, boştaki bir hatta sonuç
// it1=100 tut1=100 it0=0 tut0=0 olur. Seri 100 ohm dirençler ve 5 mA sınırı
// yüzünden hat kısa olsa bile pine ya da mikrofona zarar vermez.
struct LineRes { int it1, tut1, it0, tut0; };

static void lineTest(int pin, LineRes &r) {
  gpio_num_t p = (gpio_num_t)pin;
  gpio_set_drive_capability(p, GPIO_DRIVE_CAP_0);
  gpio_set_pull_mode(p, GPIO_PULLUP_ONLY);
  gpio_set_level(p, 1);
  gpio_set_direction(p, GPIO_MODE_INPUT_OUTPUT);
  esp_rom_delay_us(500);
  r.it1 = pinHighPct(pin, 200);                   // 1'e iterken
  gpio_set_direction(p, GPIO_MODE_INPUT);         // bırak, yalnızca iç çekme direnci kalsın
  vTaskDelay(pdMS_TO_TICKS(10));
  r.tut1 = pinHighPct(pin, 200);
  gpio_set_pull_mode(p, GPIO_PULLDOWN_ONLY);
  gpio_set_level(p, 0);
  gpio_set_direction(p, GPIO_MODE_INPUT_OUTPUT);
  esp_rom_delay_us(500);
  r.it0 = pinHighPct(pin, 200);                   // 0'a iterken
  gpio_set_direction(p, GPIO_MODE_INPUT);
  vTaskDelay(pdMS_TO_TICKS(10));
  r.tut0 = pinHighPct(pin, 200);
  gpio_set_pull_mode(p, GPIO_FLOATING);
  gpio_set_drive_capability(p, GPIO_DRIVE_CAP_DEFAULT);
}

// 0: temiz, 1: GND'ye sıkı kısa, 2: GND'ye dirençli çekiliyor,
// 3: 3V3'e sıkı kısa, 4: 3V3'e dirençli çekiliyor
static int lineVerdict(const LineRes &r) {
  if (r.it1 < 50) return 1;
  if (r.it0 > 50) return 3;
  if (r.tut1 < 50) return 2;
  if (r.tut0 > 50) return 4;
  return 0;
}

static const char *const LINE_VERDICT_TEXT[5] = {
  "temiz", "GND'ye KISA", "GND'ye dirençle çekiliyor", "3V3'e KISA", "3V3'e dirençle çekiliyor"
};

static void setMicResult(uint8_t state, const char *text) {
  strlcpy(micText, text, sizeof(micText));
  micState = state;
  Log.printf("[mik] SONUÇ: %s\n", micText);
}

static void pinDrive(int pin, int level) {
  gpio_num_t p = (gpio_num_t)pin;
  gpio_set_pull_mode(p, GPIO_FLOATING);
  gpio_set_drive_capability(p, GPIO_DRIVE_CAP_0);       // en zayıf sürüş (~5 mA): hiçbir şeye zarar vermez
  gpio_set_level(p, level);
  gpio_set_direction(p, GPIO_MODE_OUTPUT);
}

// Kapasite testi: hat 1'e sürülür, sonra yalnızca iç aşağı çekme dirence (~45k) bırakılır ve
// 0'a inmesi kaç mikrosaniye sürüyor ölçülür. Süre hattaki kapasiteyle orantılıdır. Karşılaştırma
// için hiçbir şeye bağlı olmayan bir pin de ölçülür. Bilgi amaçlıdır, hüküm vermez.
static int32_t fallTimeUs(int pin) {
  gpio_num_t p = (gpio_num_t)pin;
  pinDrive(pin, 1);
  vTaskDelay(pdMS_TO_TICKS(5));
  gpio_set_pull_mode(p, GPIO_PULLDOWN_ONLY);
  int64_t t0 = esp_timer_get_time();
  gpio_set_direction(p, GPIO_MODE_INPUT);
  int32_t us = -1;
  int same = 0;
  while (esp_timer_get_time() - t0 < 30000) {
    if (!gpio_get_level(p)) {
      if (++same >= 3) { us = (int32_t)(esp_timer_get_time() - t0); break; }
    } else {
      same = 0;
    }
  }
  pinDrive(pin, 0);
  return us;
}

static void micCapTest() {
  for (int i = 0; i < 3; i++) pinDrive(MIC_PINS[i], 0);
  vTaskDelay(pdMS_TO_TICKS(50));
  // Her pin 5 kez ölçülür, en küçüğü alınır: araya giren kesmeler ölçümü yalnızca uzatabilir.
  const int pins[4] = {MIC_PINS[0], MIC_PINS[1], MIC_PINS[2], PIN_FREE_REF};
  int32_t val[4];
  for (int i = 0; i < 4; i++) {
    val[i] = -1;
    for (int k = 0; k < 5; k++) {
      int32_t us = fallTimeUs(pins[i]);
      if (us >= 0 && (val[i] < 0 || us < val[i])) val[i] = us;
    }
  }
  gpio_set_pull_mode((gpio_num_t)PIN_FREE_REF, GPIO_FLOATING);
  gpio_set_direction((gpio_num_t)PIN_FREE_REF, GPIO_MODE_INPUT);
  char txt[4][20];
  for (int i = 0; i < 4; i++) {
    if (val[i] < 0) snprintf(txt[i], sizeof(txt[i]), "30 ms'de inmedi");
    else snprintf(txt[i], sizeof(txt[i]), "%ld us", (long)val[i]);
  }
  Log.printf("[mik] kapasite testi (1'den bırakılıp zayıfça 0'a çekildi, iniş süresi, 5 ölçümün en kısası): SCK %s | WS %s | SD %s | boş pin GPIO%d %s\n",
                txt[0], txt[1], txt[2], PIN_FREE_REF, txt[3]);
}

static int popcount32(uint32_t v) { int n = 0; while (v) { n += v & 1; v >>= 1; } return n; }

// İç döngü testi: mikrofon olmadan ESP'nin alıcısını ve yazılımı sınar. ESP'nin kendi
// ürettiği WS sinyali, kartın içinde (pinlerde tel oynamadan) I2S veri girişine verilir.
// WS sol kanal boyunca 0, sağ kanal boyunca 1'dir; bu yüzden sol kelimeler 0'lardan,
// sağ kelimeler 1'lerden oluşmalı (kenardaki tek bit farklı olabilir). Böyle okunuyorsa
// saat üretimi, veri girişi, I2S çevre birimi ve okuma kodu doğru çalışıyor demektir.
static bool micLoopback() {
  uint32_t dinSig = i2s_periph_signal[I2S_NUM_1].data_in_sig;
  gpio_input_enable((gpio_num_t)PIN_MIC_WS);
  esp_rom_gpio_connect_in_signal(PIN_MIC_WS, dinSig, false);
  vTaskDelay(pdMS_TO_TICKS(60));
  MicStats lb;
  micProbe(200, lb);
  esp_rom_gpio_connect_in_signal(PIN_MIC_SD, dinSig, false);       // veri girişini mikrofon hattına geri ver
  int onesL = popcount32(lb.raw[0][2]), onesR = popcount32(lb.raw[1][2]);
  bool steady = lb.n > 1000 && lb.changes[0] <= 2 && lb.changes[1] <= 2;
  bool pattern = (onesL <= 2 && onesR >= 30) || (onesR <= 2 && onesL >= 30);
  bool ok = steady && pattern;
  Log.printf("[mik] iç döngü testi (ESP kendi WS sinyalini veri girişine verdi): %u örnek, sol kelime %08lx, sağ kelime %08lx, değişen %u/%u\n",
                (unsigned)lb.n, (unsigned long)lb.raw[0][2], (unsigned long)lb.raw[1][2],
                (unsigned)lb.changes[0], (unsigned)lb.changes[1]);
  if (ok) Log.println("[mik]   -> ALICI SAĞLAM: ESP ve yazılım veri girişindeki bitleri doğru okuyor (beklenen: biri 0'lar, diğeri 1'ler).");
  else    Log.println("[mik]   -> ALICI SORUNLU: beklenen desen okunmadı. Hata ESP ya da yazılım tarafında; bu satırları gönder.");
  return ok;
}

static void micSelfTest() {
  MicStats st;
  char msg[180];
  if (micRate != MIC_RATE) micSetClock(MIC_RATE);  // test hep tam hızda yapılır
  applyMicDrive(PIN_MIC_SCK, PIN_MIC_WS);
  vTaskDelay(pdMS_TO_TICKS(450));                 // mikrofonların uyanma süresi
  micProbe(500, st);
  bool l = chanAlive(st, 0), r = chanAlive(st, 1);
  if (l || r) {
    printStats("veri", st);
    setMicResult(MIC_OK, MIC_MASK_TXT[(l ? 1 : 0) | (r ? 2 : 0)]);
    return;
  }

  Log.println("[mik] ---- mikrofonlardan veri yok, ESP pinlerini kendisi ölçüyor (4 sn kadar) ----");
  printStats("ham veri", st);
  bool garbage = st.n && (st.changes[0] * 100 / st.n >= 5 || st.changes[1] * 100 / st.n >= 5);

  // 1) ESP saat üretiyor mu? Çıkış pinlerinin girişini de açıp kendi sinyalimizi okuyoruz.
  gpio_input_enable((gpio_num_t)PIN_MIC_SCK);
  gpio_input_enable((gpio_num_t)PIN_MIC_WS);
  int sckPct = pinHighPct(PIN_MIC_SCK);
  int wsPct = pinHighPct(PIN_MIC_WS);
  int wsHz = wsFreqHz(PIN_MIC_WS);
  bool clkOk = sckPct >= 20 && sckPct <= 80 && wsPct >= 20 && wsPct <= 80 && wsHz > 14000 && wsHz < 18000;
  Log.printf("[mik] ESP saat çıkışı: SCK(GPIO%d) %%%d, WS(GPIO%d) %%%d, WS frekansı %d Hz -> %s\n",
                PIN_MIC_SCK, sckPct, PIN_MIC_WS, wsPct, wsHz,
                clkOk ? "SAAT VAR (beklenen: %50, %50, 16000)" : "SAAT YOK");

  // 2) Saatler çalışırken veri hattı. ESP hattı zayıfça 1'e iter: mikrofon hattı 0'da tutuyorsa
  //    (çip ayakta ama susuyor) ESP kazanamaz (it1 düşük); hat boştaysa ESP kazanır (it1 = 100).
  int sdBos = pinHighPct(PIN_MIC_SD);
  LineRes sdRun;
  lineTest(PIN_MIC_SD, sdRun);
  Log.printf("[mik] SD(GPIO%d) saat varken: boşta %%%d | it1=%d tut1=%d it0=%d tut0=%d\n",
                PIN_MIC_SD, sdBos, sdRun.it1, sdRun.tut1, sdRun.it0, sdRun.tut0);

  // 2b) Mikrofonsuz iç döngü: alıcı ve yazılım sağlam mı?
  bool loopOk = micLoopback();

  // 3) Saatler durmuşken üç hattın her biri. SCK ve WS mikrofonun girişidir: saat yokken
  //    sıkıca 0'da ya da 1'de duruyorlarsa bir yere kısadır. SD mikrofonun çıkışıdır: saat
  //    durduğunda çalışan bir mikrofon hattı son bitte tutabilir, bu kısa sayılmaz.
  rxDisable();
  micPinsRelease();
  vTaskDelay(pdMS_TO_TICKS(120));
  LineRes lr[3];
  int verdict[3];
  for (int i = 0; i < 3; i++) {
    lineTest(MIC_PINS[i], lr[i]);
    verdict[i] = lineVerdict(lr[i]);
    const char *vt = LINE_VERDICT_TEXT[verdict[i]];
    if (i == 2 && (verdict[i] == 1 || verdict[i] == 3)) vt = "mikrofon hattı tutuyor (kısa değil, bilgi)";
    Log.printf("[mik] hat %s(GPIO%d) saat yokken: it1=%d tut1=%d it0=%d tut0=%d -> %s\n",
                  MIC_PIN_NAMES[i], MIC_PINS[i], lr[i].it1, lr[i].tut1, lr[i].it0, lr[i].tut0, vt);
  }

  // 3b) Kapasite testi (bilgi)
  micCapTest();
  micPinsRelease();

#if MIC_TRY_PIN_ORDERS
  // 4) Teller başka sırada mı lehimlenmiş? Üç pinin diğer beş sıralaması denenir.
  //    Saat pinleri bu sırada en zayıf sürüşte: yanlış pine saat gitse de zararsız.
  static const uint8_t PERM[5][3] = {{1, 0, 2}, {0, 2, 1}, {2, 1, 0}, {1, 2, 0}, {2, 0, 1}};
  bool found = false;
  for (int k = 0; k < 5 && running; k++) {
    int sck = MIC_PINS[PERM[k][0]], ws = MIC_PINS[PERM[k][1]], sd = MIC_PINS[PERM[k][2]];
    micSetPins(sck, ws, sd);
    gpio_set_drive_capability((gpio_num_t)sck, GPIO_DRIVE_CAP_0);
    gpio_set_drive_capability((gpio_num_t)ws, GPIO_DRIVE_CAP_0);
    gpio_set_pull_mode((gpio_num_t)sd, GPIO_PULLDOWN_ONLY);
    vTaskDelay(pdMS_TO_TICKS(450));
    MicStats ps;
    micProbe(350, ps);
    bool ok = chanAlive(ps, 0) || chanAlive(ps, 1);
    Log.printf("[mik] tel sırası denemesi SCK=GPIO%d WS=GPIO%d SD=GPIO%d: %s\n", sck, ws, sd, ok ? "VERİ GELDİ" : "yok");
    if (ok) {
      found = true;
      gpio_set_drive_capability((gpio_num_t)sck, GPIO_DRIVE_CAP_DEFAULT);
      gpio_set_drive_capability((gpio_num_t)ws, GPIO_DRIVE_CAP_DEFAULT);
      gpio_set_pull_mode((gpio_num_t)sd, GPIO_FLOATING);
      snprintf(msg, sizeof(msg), "teller farklı sırada, bu açılış için düzeltildi. config.h: PIN_MIC_SCK %d, PIN_MIC_WS %d, PIN_MIC_SD %d",
               sck, ws, sd);
      setMicResult(MIC_REMAPPED, msg);
      break;
    }
  }
  if (found) return;
#endif
  micSetPins(PIN_MIC_SCK, PIN_MIC_WS, PIN_MIC_SD);

  // 5) Hüküm. Önce kesin olanlar: saat hatlarında sıkı kısa, sonra saat, sonra geri kalan.
  for (int i = 0; i < 2; i++) {
    if (verdict[i] != 1 && verdict[i] != 3) continue;
    snprintf(msg, sizeof(msg), "HAT SORUNU: %s hattı (GPIO%d) %s", MIC_PIN_NAMES[i], MIC_PINS[i], LINE_VERDICT_TEXT[verdict[i]]);
    setMicResult(MIC_LINE_FAULT, msg);
    Log.println("[mik] Bu ölçüm ESP pininden yapıldı: kısa, pin ile mikrofon arasındaki yolda (direnç, tel, mikrofon bacağı).");
    return;
  }
  if (!clkOk) {
    snprintf(msg, sizeof(msg), "YAZILIM: ESP saat üretmiyor (SCK %%%d, WS %%%d, %d Hz)", sckPct, wsPct, wsHz);
    setMicResult(MIC_NO_CLOCK, msg);
    return;
  }
  if (!loopOk) {
    setMicResult(MIC_NO_CLOCK, "YAZILIM/ESP: iç döngü testi kaldı, alıcı kendi sinyalini doğru okuyamıyor");
    return;
  }
  bool sdActive = sdRun.it0 >= 10 || sdRun.tut0 >= 10 || (sdRun.tut1 >= 10 && sdRun.tut1 <= 90);
  if (garbage && sdBos >= 3 && sdBos <= 97) {
    setMicResult(MIC_GARBAGE, "VERİ BOZUK: mikrofon veri hattını sürüyor ama gelen bitler ses değil");
  } else if (sdActive) {
    setMicResult(MIC_SILENT, "MİKROFONLAR GİDİP GELİYOR: test başında veri yoktu, test sırasında veri hattı canlandı");
  } else if (sdRun.it1 < 80) {
    setMicResult(MIC_SILENT, "MİKROFON SUSUYOR: çip ayakta (veri hattını 0'da tutuyor) ama ses vermiyor");
  } else {
    setMicResult(MIC_SILENT, "MİKROFON SESSİZ: saat var, alıcı sağlam, mikrofonlar veri hattını sürmüyor");
  }
  Log.println("[mik] Mikrofonlar kendiliğinden geri gelirse haber verilir. Ayar karşılaştırması için 'd' (3 dakika, elsiz).");
}

// ---------- mikrofon görevi ----------
// Yüksek geçiren süzgeç (2. derece Butterworth). Mikrofonun DC kaymasını,
// 20 Hz altındaki dalgalanmayı ve 50 Hz vınlamasını atar; konuşmaya dokunmaz.
struct HighPass {
  float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, s1 = 0, s2 = 0;
  void design(float fc, float fs) {
    float w0 = 2.0f * (float)M_PI * fc / fs;
    float c = cosf(w0), alpha = sinf(w0) * 0.70710678f;    // Q = 1/sqrt(2)
    float a0 = 1.0f + alpha;
    b0 = (1.0f + c) * 0.5f / a0;
    b1 = -(1.0f + c) / a0;
    b2 = b0;
    a1 = -2.0f * c / a0;
    a2 = (1.0f - alpha) / a0;
    s1 = s2 = 0;
  }
  inline float run(float x) {
    float y = b0 * x + s1;
    s1 = b1 * x - a1 * y + s2;
    s2 = b2 * x - a2 * y;
    return y;
  }
};

// Açılış testinin hükmü tek seferliktir; mikrofonlar sonradan gidip gelebilir. Bu yüzden
// çalışırken de her 250 ms'de bir bakılır: kanal canlı mı? Durum 1 sn (gelme) ya da 2 sn
// (kesilme) boyunca aynı kalırsa hüküm güncellenir.
//
// Sessizlik türü yoklaması: bir kanal canlı değilken saniyede bir pencere, veri hattı zayıfça
// yukarı çekilerek okunur. Mikrofon çipi ayaktaysa ama susuyorsa hattı kendi diliminde 0'da
// tutar (kelime 0 okunur); çip hattı bırakmışsa (besleme ya da saat görmüyor) çekme direnci
// kazanır ve kelime 1'lerle dolar. Sol dilimi sol mikrofon, sağ dilimi sağ mikrofon sürer.
struct LiveMon {
  uint32_t n = 0, chg[2] = {0, 0}, big[2] = {0, 0};
  int32_t prev[2] = {0, 0}, mn[2] = {INT32_MAX, INT32_MAX}, mx[2] = {INT32_MIN, INT32_MIN};
  int cand = -1, candCount = 0;
  bool probe = false;                           // bu pencere yukarı çekmeyle okunuyor
  uint8_t sinceProbe = 0;
  uint32_t pn = 0, pz[2] = {0, 0}, pf[2] = {0, 0};
  char pendCls[2] = {0, 0}, lastCls[2] = {0, 0};
  void clearWindow() {
    n = 0;
    chg[0] = chg[1] = big[0] = big[1] = 0;
    mn[0] = mn[1] = INT32_MAX;
    mx[0] = mx[1] = INT32_MIN;
    pn = 0;
    pz[0] = pz[1] = pf[0] = pf[1] = 0;
  }
  void restart() { clearWindow(); cand = -1; candCount = 0; probe = false; sinceProbe = 0; pendCls[0] = pendCls[1] = 0; }
};

static void liveReset(LiveMon &m) {
  gpio_set_pull_mode((gpio_num_t)micPinSd, GPIO_FLOATING);
  m.restart();
}

// Kesinti takibi: mikrofonlar çalışırken susarsa süresi ölçülür. (2.2.5'te kesilince saat yeniden
// başlatılıyordu; kartta işe yaramadığı görüldü, kaldırıldı.) Yalnızca mikrofon görevinden kullanılır.
static bool outage = false;
static uint32_t outageAt = 0;                   // verinin kesildiği an (yaklaşık)

static void liveApply(int mask) {
  bool wasOk = micState == MIC_OK || micState == MIC_REMAPPED;
#if MIC_MODE == 0
  int use = mask == 1 ? 1 : (mask == 2 ? 2 : 0);
  micUse = use;                                 // biri susarsa ses yalnızca sağlam olandan alınır
#endif
  if (mask == 0) {
    if (!wasOk) return;                         // zaten arızalı: açılış testinin ayrıntılı hükmü kalsın
    strlcpy(micText, MIC_MASK_TXT[0], sizeof(micText));
    micState = MIC_SILENT;
    healthOutages = healthOutages + 1;
    outage = true;
    outageAt = millis() - 2000;                 // hüküm 2 sn sessizlikten sonra verilir
    Log.printf("[mik] UYARI: %s.\n", micText);
    return;
  }
  if (wasOk && micState == MIC_REMAPPED && mask == 3) return;   // tel sırası notu ekranda kalsın
  char want[120];
  snprintf(want, sizeof(want), "%s%s", MIC_MASK_TXT[mask], rateNote());
  if (wasOk && !strcmp(micText, want)) return;
  strlcpy(micText, want, sizeof(micText));
  micState = MIC_OK;
  if (!wasOk && outage) {
    uint32_t dur = millis() - outageAt - 1000;  // geri gelme hükmü 1 sn sonra verilir
    outage = false;
    Log.printf("[mik] mikrofon verisi GELDİ: %s (kesinti %u,%u sn sürdü)\n", micText, (unsigned)(dur / 1000), (unsigned)(dur % 1000 / 100));
    return;
  }
  Log.printf("[mik] mikrofon verisi %s: %s\n", wasOk ? "değişti" : "GELDİ", micText);
}

static const char *probeText(char cls) {
  switch (cls) {
    case 'A': return "çalışıyor";
    case 'Z': return "hattı 0'da tutuyor (çip ayakta ama susuyor)";
    case 'F': return "hattı bırakmış (çip hattı sürmüyor)";
    default:  return "karışık";
  }
}

static void liveWindow(LiveMon &m) {
  int mask = 0;
  bool alive[2];
  for (int c = 0; c < 2; c++) {
    uint32_t pct = m.chg[c] * 100 / m.n;
    alive[c] = (int64_t)m.mx[c] - m.mn[c] > 32 && pct >= 60 && m.big[c] * 100 / m.n < 10;
    liveChgPct[c] = (uint8_t)pct;
    liveAlive[c] = alive[c];
    if (alive[c]) mask |= 1 << c;
  }
  healthWin = healthWin + 1;
  if (alive[0]) healthL = healthL + 1;
  if (alive[1]) healthR = healthR + 1;
  if (m.probe) {                                // bu pencere zayıf yukarı çekmeyle okundu
    gpio_set_pull_mode((gpio_num_t)micPinSd, GPIO_FLOATING);
    m.probe = false;
    m.sinceProbe = 0;
    if (m.pn > 0 && mask != 3) {
      char cls[2];
      for (int c = 0; c < 2; c++)
        cls[c] = alive[c] ? 'A' : (m.pz[c] * 100 / m.pn >= 90 ? 'Z' : (m.pf[c] * 100 / m.pn >= 90 ? 'F' : 'M'));
      bool twice = cls[0] == m.pendCls[0] && cls[1] == m.pendCls[1];       // iki yoklama üst üste aynı
      m.pendCls[0] = cls[0];
      m.pendCls[1] = cls[1];
      if (twice && (cls[0] != m.lastCls[0] || cls[1] != m.lastCls[1])) {
        m.lastCls[0] = cls[0];
        m.lastCls[1] = cls[1];
        Log.printf("[mik] sessizken veri hattına bakıldı: SOL mikrofon %s | SAĞ mikrofon %s\n", probeText(cls[0]), probeText(cls[1]));
      }
    }
  } else if (mask == 3) {
    m.sinceProbe = 0;
    m.pendCls[0] = m.pendCls[1] = m.lastCls[0] = m.lastCls[1] = 0;
#if MIC_PROBE_SILENCE
  } else if (++m.sinceProbe >= 3) {
    m.probe = true;
    gpio_set_pull_mode((gpio_num_t)micPinSd, GPIO_PULLUP_ONLY);
#endif
  }
  m.clearWindow();
  if (mask == m.cand) m.candCount++;
  else { m.cand = mask; m.candCount = 1; }
  if (m.candCount == (mask ? 4 : 8)) liveApply(mask);
}

// ---------- yankı silme: mikrofon tarafı ----------
static volatile uint32_t micTotal = 0;          // mikrofon yolundan çıkan toplam örnek (16 kHz)
static int32_t offHist[15];
static int offN = 0, offPos = 0;
static volatile int32_t refOff = 0;             // referans sayacı - mikrofon sayacı (aynı anda)
static volatile bool refOffOk = false;
static echomath::RefHiza refHiza;               // refOff'u titreşimden ayıran sabit değer (2.9.12)
// Ölçüm geçmişini ve hizayı baştan kur: mikrofon saati durup yeniden başlayınca gerçek fark değişir.
static void hizaSifirla() { offN = 0; offPos = 0; refHiza.sifirla(); }
static volatile int echoDelayS = -1;            // ölçülen gecikme (örnek); < 0: ölçülmedi
static volatile float echoResid[4] = {-20.0f, -20.0f, -20.0f, -20.0f};   // ölçülen artık / referans (dB), NLP ayarına göre
static volatile int echoNlpSel = ECHO_NLP_DEFAULT;     // 0 normal, 1 güçlü, 3 kapalı (yalnızca doğrusal)
static bool aecLinear = false;                  // bu kurulumda NLP yok: yalnızca doğrusal silme
static volatile bool aecWant = false;
static aec_handle_t *aecH = nullptr;
static int aecC = 0, aecPos = 0;
static uint32_t aecStartIdx = 0;
static int16_t *aecIn = nullptr, *aecRef = nullptr, *aecOut = nullptr;
static echomath::EchoGate gate;
static seskayit::Halka recRing;                 // teşhis kaydı (2.9.6); kapalıyken boş
// Geriye dönük gönderme (2.8.7): kapı kapalıyken sıfırlanan son parçalar burada tutulur; kapı açılınca
// sözün başı ("Şe-", "Da-") kaybolmasın diye önce bunlar gönderilir.
#define LB_N ((ECHO_LOOKBACK_MS * 16 + 511) / 512)
static int16_t *lbBuf = nullptr;                // LB_N x aecC (PSRAM)
static int lbHead = 0, lbClosed = 0, lbEmit = 0;
static bool lbWasOpen = true;
static volatile uint32_t esLookback = 0;
static bool aecFirst = true;
// durum satırı için (her okumada sıfırlanır)
static volatile uint32_t esChunks = 0, esFar = 0, esOpenFar = 0, esMiss = 0, esProcUs = 0, esProcMax = 0;
static volatile float esResidSum = 0;
static volatile uint32_t esResidN = 0;
static volatile float esInDb = 0, esOutDb = 0;  // Nova konuşurken: mikrofon ve yankı silme çıkışı (dBFS toplamı)
// Nova konuşurken bantlara ayrılmış enerji (2.9.12): giriş ve çıkış, 1 kHz altı ve toplam
static volatile float esInLo = 0, esInAll = 0, esOutLo = 0, esOutAll = 0;
static echomath::AltBant bantIn, bantOut;       // süzgeç durumu her parçada sürer (yalnızca Nova konuşurken toplanır)
static volatile uint32_t esClip = 0, esFarSmp = 0;   // Nova konuşurken kırpılmış mikrofon örneği
// 'a' ölçümünün kaydı: mikrofon yolundan (yankı silmeden önce) ham örnekler
static int16_t *volatile capBuf = nullptr;
static volatile int capWant = 0, capPos = 0;
static volatile uint32_t capStart = 0;
static volatile int32_t capOff = 0;

static void *alignedAlloc(size_t n) {
  void *p = heap_caps_aligned_alloc(16, n, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!p) p = heap_caps_aligned_alloc(16, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (p) memset(p, 0, n);
  return p;
}

// AEC kurar. Çalışma belleği ECHO_AEC_PSRAM'e göre PSRAM'den ya da iç RAM'den. İç RAM'e yalnızca en büyük
// boş blok genişse geçilir: parçalı iç RAM'de ESP-SR'nin bellek alamayıp çökmesi riskine girilmez.
static aec_handle_t *aecMake(int mode, int nlp, int &chunk) {
  aec_config_t cfg = {};
  cfg.mic_num = 1;
  cfg.ref_num = 1;
  cfg.out_num = 1;
  cfg.filter_length = ECHO_FILTER_LEN;
  cfg.sample_rate = 16000;
  cfg.mode = (aec_mode_t)mode;
  cfg.nlp_level = (aec_nlp_level_t)nlp;
  bool bigInternal = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) >= 96 * 1024;
  aec_handle_t *h = nullptr;
  if (!ECHO_AEC_PSRAM && bigInternal) {
    cfg.caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    h = aec_create_from_config(&cfg);
  }
  if (!h) {
    cfg.caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    h = aec_create_from_config(&cfg);
  }
  chunk = h ? aec_get_chunksize(h) : 0;
  if (h && (chunk <= 0 || chunk > 1024)) { aec_destroy(h); h = nullptr; chunk = 0; }
  return h;
}

static void aecFreeBufs() {
  if (aecIn) heap_caps_free(aecIn);
  if (aecRef) heap_caps_free(aecRef);
  if (aecOut) heap_caps_free(aecOut);
  aecIn = aecRef = aecOut = nullptr;
}

// Mikrofon görevinden çağrılır: yankı silmeyi kurar / kaldırır
static void echoApply(bool on) {
  if (!on) {
    if (aecH) aec_destroy(aecH);
    aecH = nullptr;
    aecFreeBufs();
    aecOn = false;
    return;
  }
  if (echoDelayS < 0 || !refRing) {
    Log.println("[yankı] ölçülmemiş: yankı silme açılmadı ('a' ile ölç)");
    aecWant = false;
    return;
  }
  size_t inBefore = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  if (aecFirst)
    Log.printf("[yankı] yankı silme kuruluyor (iç RAM boş %u KB, en büyük blok %u KB)\n", (unsigned)(inBefore / 1024),
               (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
  int64_t t0 = esp_timer_get_time();
  int nlp = echoNlpSel;
  aecLinear = nlp == 3;
  aecH = aecMake(ECHO_AEC_MODE, aecLinear ? 0 : nlp, aecC);
  if (aecH) {
    aecIn = (int16_t *)alignedAlloc(aecC * 2);
    aecRef = (int16_t *)alignedAlloc(aecC * 2);
    aecOut = (int16_t *)alignedAlloc(aecC * 2);
  }
  if (!aecH || !aecIn || !aecRef || !aecOut) {
    Log.printf("[yankı] HATA: yankı silme kurulamadı (iç RAM boş %u KB)\n", (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
    if (aecH) aec_destroy(aecH);
    aecH = nullptr;
    aecFreeBufs();
    aecWant = false;
    return;
  }
  if (!lbBuf && ECHO_LOOKBACK_MS > 0 && aecC <= 512) lbBuf = (int16_t *)psAlloc((size_t)LB_N * 512 * 2);
  lbHead = lbClosed = lbEmit = 0;
  lbWasOpen = true;
  netSay.sifirla();
  netSay.devamDb = ECHO_FAST_DEVAM_DB;
  netSpeechMs = 0;
  aecPos = 0;
  if ((float)echoResid[nlp & 3] != gate.baseDb) gate.yenidenOgren();   // yeni 'a' ölçümü ya da NLP ayarı: -26 dB'den, hızlı öğrenerek (2.9.41)
  gate.set(echoResid[nlp & 3], ECHO_GATE_MARGIN_DB, (ECHO_GATE_HANG_MS * 16 + aecC - 1) / aecC);
  gate.netDb = ECHO_NET_DB;
  gate.netNeed = ECHO_NET_N;
  // 'a' ölçümü durağan hışırtıyla -42 dB verir ama konuşmada artık yankı -20 dB civarındadır (2.8.4 kaydı).
  // İlk oturumun ilk cümlesinde kapının kendi sesiyle açılmaması için canlı tahmin -26 dB tabanından başlar.
  if (gate.liveN == 0 && gate.liveDb < -26.0f) gate.liveDb = -26.0f;
  gate.hang = 0;
  aecOn = true;
  if (aecFirst) {
    aecFirst = false;
    Log.printf("[yankı] yankı silme kuruldu (NLP %s): parça %d örnek, %u ms, iç RAM %ld KB, gecikme %.1f ms\n", echoNlpName(nlp), aecC,
               (unsigned)((esp_timer_get_time() - t0) / 1000), ((long)inBefore - (long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL)) / 1024,
               echoDelayS / 16.0f);
  }
}

// Bir AEC parçası: hizalanmış referansı al, yankıyı sil, kapıya sor
static void echoChunk() {
  uint32_t start = aecStartIdx + (uint32_t)refOff - (uint32_t)echoDelayS - (uint32_t)ECHO_ADVANCE;
  uint32_t tot = refTotal;
  int32_t ahead = (int32_t)(tot - (start + (uint32_t)aecC));      // bu parçanın sonu yazılmış mı
  int32_t age = (int32_t)(tot - start);                           // halkadan silinmemiş mi
  if (ahead >= 0 && age < (int32_t)(REF_N - 4096)) {
    for (int i = 0; i < aecC; i++) aecRef[i] = refRing[(start + (uint32_t)i) & (REF_N - 1)];
  } else {
    memset(aecRef, 0, aecC * 2);
    esMiss = esMiss + 1;
  }
  int64_t t0 = esp_timer_get_time();
  if (aecLinear) aec_linear_process(aecH, aecIn, aecRef, aecOut);
  else aec_process(aecH, aecIn, aecRef, aecOut);
  uint32_t us = (uint32_t)(esp_timer_get_time() - t0);
  float refRms = echomath::rmsOf(aecRef, aecC), outRms = echomath::rmsOf(aecOut, aecC);
  bool far = refRms > gate.farMin;
  double inAll, outAll;
  double inLo = bantIn.enerji(aecIn, aecC, inAll), outLo = bantOut.enerji(aecOut, aecC, outAll);
  if (kapiOgren) { kapiOgren = false; gate.yenidenOgren(); }
  bool open = gate.decide(refRms, outRms);
  esChunks = esChunks + 1;
  esProcUs = esProcUs + us;
  if (us > esProcMax) esProcMax = us;
  if (far) {
    esFar = esFar + 1;
    uint32_t clip = 0;
    for (int i = 0; i < aecC; i++) if (aecIn[i] >= 32000 || aecIn[i] <= -32000) clip++;
    esClip = esClip + clip;
    esFarSmp = esFarSmp + (uint32_t)aecC;
    esInDb = esInDb + echomath::dbOf(echomath::rmsOf(aecIn, aecC));
    esOutDb = esOutDb + echomath::dbOf(outRms);
    esInLo = esInLo + (float)inLo; esInAll = esInAll + (float)inAll;
    esOutLo = esOutLo + (float)outLo; esOutAll = esOutAll + (float)outAll;
    if (open) esOpenFar = esOpenFar + 1;
    else { esResidSum = esResidSum + echomath::dbOf(outRms) - echomath::dbOf(refRms); esResidN = esResidN + 1; }
  }
  // Net söz (EchoGate::net): başladığı an ve birikmiş süresi, hızlı kesme için
  {
    static bool netWas = false;
    if (gate.net && !netWas) netBasAt = millis() | 1;
    netWas = gate.net;
    uint32_t chunkMs = (uint32_t)aecC * 1000u / 16000u;
    netSpeechMs = netSay.adim(gate.refEnv > gate.farMin, gate.net, gate.netRun, outRms, gate.esik, chunkMs);
  }
  // geriye dönük: bu parçanın ham hali saklanır; kapalı-açık geçişinde önceki kapalı parçalar gönderilecek
  if (lbBuf && LB_N > 0 && aecC <= 512) {
    memcpy(lbBuf + lbHead * aecC, aecOut, aecC * 2);
    lbHead = (lbHead + 1) % LB_N;
    bool uzak = gate.refEnv > gate.farMin;      // kapının kendi ölçüsü (referansın zarfı)
    if (open && !lbWasOpen && uzak && lbClosed > 0) {
      lbEmit = lbClosed < LB_N - 1 ? lbClosed : LB_N - 1;
      esLookback = esLookback + 1;
    }
    lbClosed = (!open && uzak) ? lbClosed + 1 : 0;
    lbWasOpen = open;
  }
  recRing.yaz(aecIn, aecRef, aecOut, open, aecC);   // teşhis kaydı açıksa (kapıdan önce ve sonra)
  if (!open) memset(aecOut, 0, aecC * 2);
}

// ---------------------------------------------------------------- teşhis kaydı (2.9.6)
static void *recAl(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
static void recBirak(void *p) { heap_caps_free(p); }

bool echoRecSet(bool on) {
  if (on) {
    if (recRing.hazir()) return true;
    bool ok = recRing.kur(recAl, recBirak, (uint32_t)ECHO_KAYIT_SN * 16000u);
    Log.printf(ok ? "[yankı] teşhis kaydı açık: araya girme açıkken son %d sn, 4 iz (%u KB PSRAM)\n"
                  : "[yankı] teşhis kaydı açılamadı: PSRAM'de %d sn için yer yok (%u KB gerekiyor)\n",
               ECHO_KAYIT_SN, (unsigned)(ECHO_KAYIT_SN * 16000u * 2u * seskayit::IZ_SAYISI / 1024u));
    return ok;
  }
  if (!recRing.hazir()) return true;
  recRing.donuk = true;
  vTaskDelay(pdMS_TO_TICKS(100));               // mikrofon görevi elindeki parçayı bitirsin
  recRing.sok(recBirak);
  Log.println("[yankı] teşhis kaydı kapandı, bellek bırakıldı");
  return true;
}
bool echoRecOn() { return recRing.hazir(); }
uint32_t echoRecFreeze() {
  if (!recRing.hazir()) return 0;
  recRing.donuk = true;
  vTaskDelay(pdMS_TO_TICKS(50));
  return recRing.ornekSayisi();
}
size_t echoRecRead(int track, uint32_t from, int16_t *out, size_t n) {
  return recRing.oku(track, from, out, n, 1.0f / ECHO_IN_GAIN);
}
void echoRecResume() { if (recRing.hazir()) recRing.donuk = false; }
bool echoRecFrozen() { return recRing.hazir() && recRing.donuk; }

// Dolan çerçeveyi kuyruğa koyar; izin verilen derinlik aşılmışsa en eskiler atılır
static void micKuyruga(const int16_t *cerceve, uint8_t *atik) {
  while ((int)uxQueueMessagesWaiting(micQ) >= micQSinir && xQueueReceive(micQ, atik, 0) == pdTRUE) micDrops = micDrops + 1;
  if (xQueueSend(micQ, cerceve, 0) != pdTRUE) micDrops = micDrops + 1;
}

static void micTask(void *) {
  int32_t *const raw = micRaw;                  // 20 ms stereo (PSRAM)
  static LiveMon live;
  int16_t *const frame = micFrame;
  uint8_t *const dropBuf = micDrop;
  size_t pos = 0;
  HighPass hpL, hpR;                            // kanal başına
  static Upsampler2x up2;                       // yarı hızda çalışırken 8 -> 16 kHz
  int curRate = 0;                              // süzgeçlerin kurulduğu hız (0: henüz kurulmadı)
  uint64_t sumL = 0, sumR = 0;
  uint32_t cnt = 0;

  micBusy = true;
  micSelfTest();
  micBusy = false;

  while (running) {
    if (micRetestReq) {                         // Serial'den "m": testi baştan çalıştır
      micRetestReq = false;
      micBusy = true;
      Log.println("[mik] test yeniden başlıyor");
      micSetPins(PIN_MIC_SCK, PIN_MIC_WS, PIN_MIC_SD);
      micSelfTest();
      micBusy = false;
      outage = false;
      liveReset(live);
      hizaSifirla();
    }
    if (curRate != micRate) {                   // hız değişti: süzgeçleri yeni hıza göre kur
      curRate = micRate;
      hpL.design(MIC_HPF_HZ, curRate);
      hpR.design(MIC_HPF_HZ, curRate);
      up2.reset();
      liveReset(live);
      hizaSifirla();
      sumL = sumR = 0;
      cnt = 0;
    }
    size_t got = 0;
    if (i2s_channel_read(rxChan, raw, MIC_RAW_N * sizeof(int32_t), &got, pdMS_TO_TICKS(200)) != ESP_OK || got == 0) continue;
    int64_t readUs = esp_timer_get_time();
    size_t frames = got / 8;
    bool half = curRate == MIC_RATE / 2;
    bool pass = half || curRate == MIC_RATE;    // ses yolu yalnızca 16 kHz ve 8 kHz'de geçerli
    if (pass && refRing) {
      // Okumanın bittiği anda referans ve mikrofon sayaçları arasındaki fark; son 15 ölçümün ortancası
      int64_t pUs;
      uint32_t pTot;
      if (refStamp(pUs, pTot)) {
        uint32_t micNext = micTotal + (uint32_t)(half ? frames * 2 : frames);
        int32_t off = (int32_t)(pTot + (uint32_t)((readUs - pUs) * 16 / 1000) - micNext);
        offHist[offPos] = off;
        offPos = (offPos + 1) % 15;
        if (offN < 15) offN++;
        int32_t s[15] = {};
        for (int k = 0; k < offN; k++) s[k] = offHist[k];
        for (int a = 1; a < offN; a++) { int32_t x = s[a]; int b = a - 1; while (b >= 0 && s[b] > x) { s[b + 1] = s[b]; b--; } s[b + 1] = x; }
        int32_t eski = refHiza.deger;
        if (refHiza.besle(s[offN / 2], offN >= 15))
          Log.printf("[yankı] referans hizası değişti: %ld -> %ld örnek (ses akışı atladı ya da ölçüm yeni yerine oturdu; yankı silme yeniden öğrenecek)\n",
                     (long)eski, (long)refHiza.deger);
        refOff = refHiza.deger;
        refOffOk = offN >= 5;
      }
    }
    if (aecWant != aecOn) echoApply(aecWant);
    uint32_t winLen = (uint32_t)curRate / 4, probeSkip = (uint32_t)curRate / 16;
    for (size_t i = 0; i < frames; i++) {
      for (int c = 0; c < 2; c++) {             // canlı izleme: 24 bit ham örnek üzerinden
        int32_t v = raw[2 * i + c] >> 8;
        if (v != live.prev[c]) live.chg[c]++;
        if (v >= (1 << 22) || v <= -(1 << 22)) live.big[c]++;
        if (v < live.mn[c]) live.mn[c] = v;
        if (v > live.mx[c]) live.mx[c] = v;
        live.prev[c] = v;
        // Yoklama penceresi: ilk 60 ms atlanır (çekme açılmadan önce tamponlanmış örnekler).
        if (live.probe && live.n >= probeSkip) {
          int ones = __builtin_popcount((uint32_t)raw[2 * i + c] & 0xFFFFFF00u);
          if (ones <= 2) live.pz[c]++;
          else if (ones >= 18) live.pf[c]++;
          if (c == 1) live.pn++;
        }
      }
      if (++live.n >= winLen) liveWindow(live);
      if (!pass) continue;
      int32_t l = raw[2 * i] >> MIC_SHIFT;
      int32_t r = raw[2 * i + 1] >> MIC_SHIFT;
      float yl = hpL.run((float)l);
      float yr = hpR.run((float)r);
      sumL += (uint64_t)fabsf(yl);
      sumR += (uint64_t)fabsf(yr);
      cnt++;
      int use = micUse;
      float mix = use == 1 ? yl : (use == 2 ? yr : (yl + yr) * 0.5f);
      float outv[2];
      int outn = 1;
      if (half) { up2.push(mix, outv[0], outv[1]); outn = 2; }    // 8 kHz -> 16 kHz
      else outv[0] = mix;
      for (int q = 0; q < outn; q++) {
        float m = outv[q];
        int16_t v = m > 32767.0f ? 32767 : (m < -32768.0f ? -32768 : (int16_t)lroundf(m));
        uint32_t idx = micTotal;
        micTotal = idx + 1;
        int16_t va = sat16(m * ECHO_IN_GAIN);   // yankı silmenin girişi: kırpılmasın diye kısılmış
        if (capBuf && capPos < capWant) {        // 'a' ölçümünün kaydı (yankı silmeye verilecek ölçekte)
          if (capPos == 0) { capStart = idx; capOff = refOff; }
          capBuf[capPos] = va;
          capPos = capPos + 1;
        }
        // Yankı silme açıksa örnekler AEC parçası kadar biriktirilir, temizlenmiş hali çerçeveye gider
        const int16_t *src = &v;
        int srcN = 1;
        if (aecH) {
          if (aecPos == 0) aecStartIdx = idx;
          aecIn[aecPos++] = va;
          if (aecPos < aecC) continue;
          aecPos = 0;
          echoChunk();
          const float up = 1.0f / ECHO_IN_GAIN;      // girişteki kısma geri alınır
          for (int k = 0; k < aecC; k++) aecOut[k] = sat16(aecOut[k] * up);
          src = aecOut;
          srcN = aecC;
          // Kapı şimdi açıldı: önce kapalıyken sıfırlanmış son parçalar (sözün başı) gönderilir
          for (; lbEmit > 0; lbEmit--) {
            const int16_t *eski = lbBuf + ((lbHead - 1 - lbEmit + 2 * LB_N) % LB_N) * aecC;
            for (int k = 0; k < aecC; k++) {
              frame[pos++] = sat16(eski[k] * up);
              if (pos == MIC_FRAME_SAMPLES) {
                pos = 0;
                micKuyruga(frame, dropBuf);
              }
            }
          }
        }
        for (int k = 0; k < srcN; k++) {
          frame[pos++] = src[k];
          if (pos == MIC_FRAME_SAMPLES) {
            pos = 0;
            micKuyruga(frame, dropBuf);
          }
        }
      }
    }
    if (!pass) { pos = 0; continue; }
    if (cnt >= (uint32_t)curRate) {             // saniyede bir kanal ortalamaları
      uint64_t aL = sumL / cnt, aR = sumR / cnt;
      lvlMicL = (uint16_t)(aL > 32767 ? 32767 : aL);
      lvlMicR = (uint16_t)(aR > 32767 ? 32767 : aR);
      sumL = 0;
      sumR = 0;
      cnt = 0;
    }
  }
  vTaskDelete(nullptr);
}

void micDerinKuyruk(bool derin) { micQSinir = derin || micQKap < MIC_Q_OTURUM ? micQKap : MIC_Q_OTURUM; }

bool micReadFrame(uint8_t *out) {
  if (!micQ) return false;
  return xQueueReceive(micQ, out, 0) == pdTRUE;
}

// ---------- yankı silme: dışarıya açılan kısım ----------
void echoSetCalibration(int delaySamples, const float residByNlp[4]) {
  echoDelayS = delaySamples;
  for (int i = 0; i < 4; i++) echoResid[i] = residByNlp[i];
}
void echoSetNlp(int nlp) { echoNlpSel = (nlp == 1 || nlp == 3) ? nlp : 0; }
int echoGetNlp() { return echoNlpSel; }
const char *echoNlpName(int nlp) { return nlp == 1 ? "güçlü" : nlp == 3 ? "kapalı (yalnız doğrusal)" : "normal"; }
int echoDelaySamples() { return echoDelayS; }
void micSetEchoCancel(bool on) { aecWant = on; }
bool micEchoActive() { return aecOn; }

size_t echoStatusText(char *b, size_t cap) {
  if (!cap) return 0;
  b[0] = 0;
  if (!aecOn) return 0;
  uint32_t ch = esChunks, far = esFar, open = esOpenFar, miss = esMiss, us = esProcUs, mx = esProcMax;
  uint32_t clip = esClip, farSmp = esFarSmp;
  float inDb = esInDb, outDb = esOutDb;
  float iLo = esInLo, iAll = esInAll, oLo = esOutLo, oAll = esOutAll;
  esInLo = 0; esInAll = 0; esOutLo = 0; esOutAll = 0;
  esChunks = 0; esFar = 0; esOpenFar = 0; esMiss = 0; esProcUs = 0; esProcMax = 0; esResidN = 0;
  esResidSum = 0; esInDb = 0; esOutDb = 0; esClip = 0; esFarSmp = 0;
  int n = snprintf(b, cap, "yankı (NLP %s): işlem %.1f ms (en çok %.1f) / %d ms", echoNlpName(aecLinear ? 3 : echoNlpSel),
                   ch ? us / 1000.0f / ch : 0.0f, mx / 1000.0f, aecC / 16);
  if (far && n > 0 && (size_t)n < cap)
    n += snprintf(b + n, cap - n, " | Nova konuşurken: mikrofon %.0f dBFS, silme sonrası %.0f dBFS (bastırma %.0f dB), kapı açık %%%u, kırpılan %%%.1f",
                  inDb / far + ECHO_HEAD_DB, outDb / far + ECHO_HEAD_DB, (inDb - outDb) / far, (unsigned)(100 * open / far),
                  farSmp ? 100.0f * clip / farSmp : 0.0f);
  if (far && n > 0 && (size_t)n < cap)       // kapının eşiği (artık / referans): ölçümden ve oturumdaki canlı orandan
    n += snprintf(b + n, cap - n, ", eşik %.0f dB (ölçüm %.0f, canlı %.0f)", gate.thresholdDb(), gate.baseDb, gate.liveDb);
  {                                          // bastırma bantlara ayrılmış: 1 kHz altı / üstü (2.9.12)
    float iHi = iAll - iLo, oHi = oAll - oLo;
    if (far && iLo > 0 && oLo > 0 && iHi > 0 && oHi > 0 && n > 0 && (size_t)n < cap)
      n += snprintf(b + n, cap - n, ", bastırma 1 kHz altı %.0f dB, üstü %.0f dB", 10.0f * log10f(iLo / oLo),
                    10.0f * log10f(iHi / oHi));
  }
  {                                          // referans hizası: titreşim ve gerçek atlamalar (2.9.12)
    int32_t sp = refHiza.sapmaAl();
    if (n > 0 && (size_t)n < cap)
      n += snprintf(b + n, cap - n, ", hiza titreşimi en çok %ld örnek", (long)sp);
    if (refHiza.atlama && n > 0 && (size_t)n < cap)
      n += snprintf(b + n, cap - n, " (açılıştan beri %u kez yeniden hizalandı)", (unsigned)refHiza.atlama);
  }
  uint32_t lb = esLookback;
  esLookback = 0;
  if (lb && n > 0 && (size_t)n < cap) n += snprintf(b + n, cap - n, ", geriye dönük %u", (unsigned)lb);
  if (miss && n > 0 && (size_t)n < cap) n += snprintf(b + n, cap - n, ", referanssız %u", (unsigned)miss);
  return n > 0 ? (size_t)n : 0;
}

static const char *aecName(int mode, int nlp) {
  static char b[64];
  snprintf(b, sizeof(b), "%s + NLP %s", mode == 5 ? "FD düşük maliyet" : mode == 6 ? "FD yüksek başarım" : "diğer",
           echoNlpName(nlp));
  return b;
}

// 'a': yankı ölçümü. Oturum kapalıyken çağrılır (ana döngüden; ~6 sn sürer). 0,5 sn sessizlik (ortam),
// ardından 3 sn hışırtı çalınır; mikrofon ve referans birlikte kaydedilir. Gecikme çapraz ilintiyle
// bulunur, sonra kayıt yankı silmeden kartın üstünde (çevrimdışı) geçirilip ne kadar bastırdığı ölçülür.
static const int OLC_AMB = 8000, OLC_SES = 48000, OLC_TOPLAM = OLC_AMB + OLC_SES;   // 16 kHz: 0,5 sn sessizlik + 3 sn ses
// Sessizlikte kayda başlar, 0,5 sn sonra 'uret'in 24 kHz sesini 3,2 sn çalar. cap: mikrofon (OLC_TOPLAM), ref: hoparlöre giden
// sesin aynı aralığı (mikrofon örneği k, gecikme d: ref[k + ECHO_DELAY_MAX - d]). Dönüş: hata metni ya da nullptr.
template <class F> static const char *yankiKaydi(int16_t *cap, int16_t *ref, F uret) {
  int16_t *blok = (int16_t *)psAlloc(2400 * 2);
  if (!blok) return "bellek yok";
  spkFlush();
  vTaskDelay(pdMS_TO_TICKS(300));
  capPos = 0;
  capWant = OLC_TOPLAM;
  capBuf = cap;
  uint32_t t0 = millis();
  while (capPos < OLC_AMB && millis() - t0 < 2000) vTaskDelay(pdMS_TO_TICKS(5));
  for (int blk = 0; blk < 32; blk++) {
    for (int i = 0; i < 2400; i++) blok[i] = uret();
    spkWrite((const uint8_t *)blok, 2400 * 2);
  }
  spkMarkEnd();
  while (capPos < capWant && millis() - t0 < 8000) vTaskDelay(pdMS_TO_TICKS(10));
  bool full = capPos >= capWant;
  capBuf = nullptr;
  free(blok);
  uint32_t rbase = capStart + (uint32_t)capOff - (uint32_t)ECHO_DELAY_MAX, tot = refTotal;
  const uint32_t rn = OLC_TOPLAM + ECHO_DELAY_MAX;
  if (!full) return "mikrofon kaydı tamamlanmadı";
  if (!refOffOk || (int32_t)(tot - (rbase + rn)) < 0 || (int32_t)(tot - rbase) >= (int32_t)REF_N) return "referans hizalanamadı";
  for (uint32_t j = 0; j < rn; j++) ref[j] = refRing[(rbase + j) & (REF_N - 1)];
  return nullptr;
}
// Kaydı yankı silmeden geçirir. from: başlangıç örneği, olc: seviyelerin toplanmaya başladığı örnek. false: kurulamadı.
struct YankiGecis { double mic2, out2, ref2, micLo, outLo; long n; uint32_t us, usMax, parca; int C, ramKb; };
static bool yankiGecir(const int16_t *cap, const int16_t *ref, int delay, int mode, int nlp, int from, int olc, YankiGecis &g) {
  memset(&g, 0, sizeof(g));
  size_t inBefore = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  aec_handle_t *h = aecMake(mode, nlp == 3 ? 0 : nlp, g.C);
  int16_t *bi = h ? (int16_t *)alignedAlloc(g.C * 2) : nullptr;
  int16_t *br = h ? (int16_t *)alignedAlloc(g.C * 2) : nullptr;
  int16_t *bo = h ? (int16_t *)alignedAlloc(g.C * 2) : nullptr;
  g.ramKb = h ? (int)(((long)inBefore - (long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL)) / 1024) : 0;
  bool ok = h && bi && br && bo;
  echomath::AltBant bantMic, bantOut;
  for (int s = from; ok && s + g.C <= OLC_TOPLAM; s += g.C) {
    memcpy(bi, cap + s, g.C * 2);
    memcpy(br, ref + s + ECHO_DELAY_MAX - (delay - ECHO_ADVANCE), g.C * 2);
    int64_t a = esp_timer_get_time();
    if (nlp == 3) aec_linear_process(h, bi, br, bo);
    else aec_process(h, bi, br, bo);
    uint32_t us = (uint32_t)(esp_timer_get_time() - a);
    g.us += us;
    if (us > g.usMax) g.usMax = us;
    g.parca++;
    double m, o, ml = bantMic.enerji(bi, g.C, m), ol = bantOut.enerji(bo, g.C, o);
    if (s >= olc) {
      g.mic2 += m; g.out2 += o; g.micLo += ml; g.outLo += ol;
      for (int i = 0; i < g.C; i++) g.ref2 += (double)br[i] * br[i];
      g.n += g.C;
    }
    if ((g.parca & 7) == 7) vTaskDelay(1);
  }
  if (bi) heap_caps_free(bi);
  if (br) heap_caps_free(br);
  if (bo) heap_caps_free(bo);
  if (h) aec_destroy(h);
  return ok && g.n > 0;
}
static float enerjiDb(double e, long n) { return echomath::dbOf((float)sqrt((e > 0 ? e : 0) / n)); }

static bool echoMeasureImpl(EchoCal &r, bool kademeli) {
  memset(&r, 0, sizeof(r));
  r.delay = -1;
  if (!running || !refRing || aecOn) { snprintf(r.err, sizeof(r.err), "ses yolu hazır değil"); return false; }
  struct Tampon {                                 // her çıkışta bırakılır
    int16_t *cap = (int16_t *)psAlloc(OLC_TOPLAM * 2), *ref = (int16_t *)psAlloc((OLC_TOPLAM + ECHO_DELAY_MAX) * 2);
    ~Tampon() { free(cap); free(ref); }
  } t;
  if (!t.cap || !t.ref) { snprintf(r.err, sizeof(r.err), "bellek yok"); return false; }
  // Her adım kayda yazılır: kart çökerse yeniden açılışta [önceki] satırlarında nerede kaldığı görünür.
  // 1) hışırtı (beyaz gürültü ~ -27 dBFS)
  Log.println("[yankı] 1/5 kayıt başlıyor");
  uint32_t seed = 0x1234567u;
  const char *hata = yankiKaydi(t.cap, t.ref, [&]() {
    seed = seed * 1664525u + 1013904223u;
    return (int16_t)(((int32_t)(seed >> 16) % 3000 - 1500) * 2);
  });
  if (hata) { snprintf(r.err, sizeof(r.err), "%s", hata); return false; }
  Log.println("[yankı] 2/5 kayıt tamam, gecikme aranıyor");
  r.ambientDb = echomath::dbOf(echomath::rmsOf(t.cap + 800, OLC_AMB - 1600)) + ECHO_HEAD_DB;
  r.echoDb = echomath::dbOf(echomath::rmsOf(t.cap + OLC_AMB + 8000, OLC_SES - 8000)) + ECHO_HEAD_DB;
  // 2) gecikme: hışırtının ortasından 1 sn'lik pencere
  const int s0 = OLC_AMB + 12000;
  echomath::LagResult lr = echomath::findLag(t.cap + s0, t.ref + s0, 16384, ECHO_DELAY_MAX, [] { vTaskDelay(1); });
  r.delay = lr.lag;
  r.quality = lr.quality;
  if (lr.lag < 0 || lr.quality < 8.0f || lr.lag < ECHO_ADVANCE + 16 || lr.lag > ECHO_DELAY_MAX - 16) {
    snprintf(r.err, sizeof(r.err), "yankı bulunamadı (güven %.1f): ses çok kısık ya da hoparlör kapalı olabilir", lr.quality);
    return false;
  }
  // 3) kayıt yankı silmeden geçirilir: üç NLP ayarı (güçlü, normal, kapalı = yalnızca doğrusal)
  const int nlps[3] = {1, 0, 3};
  for (int i = 0; i < 3; i++) {
    EchoCal::Run &run = r.run[i];
    run.mode = ECHO_AEC_MODE;
    run.nlp = nlps[i];
    Log.printf("[yankı] %d/5 gecikme %.1f ms; yankı silme deneniyor (%s, iç RAM boş %u KB, en büyük blok %u KB)\n", 3 + i,
               r.delay / 16.0f, aecName(run.mode, run.nlp), (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
               (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
    YankiGecis g;
    run.ok = yankiGecir(t.cap, t.ref, r.delay, run.mode, run.nlp, OLC_AMB + 2000, OLC_AMB + OLC_SES / 2, g);
    run.ramKb = g.ramKb;
    if (!run.ok) { Log.println("[yankı]     KURULAMADI"); continue; }
    float outDb = enerjiDb(g.out2, g.n);
    run.outDb = outDb + ECHO_HEAD_DB;
    run.erleDb = enerjiDb(g.mic2, g.n) - outDb;
    run.residRefDb = outDb - enerjiDb(g.ref2, g.n);
    run.cpuMs = g.us / 1000.0f / g.parca;
    run.cpuMaxMs = g.usMax / 1000.0f;
    run.chunkMs = g.C / 16.0f;
  }
  // 4) konuşmaya benzer ses dört ses ayarında: bozulmanın başladığı yer (2.9.41). Yalnızca doğrusal silme: NLP bozulmayı örter.
  if (kademeli) {
    static const int SES[4] = {60, 80, 90, 100};
    int eskiSes = volumePct;
    for (int i = 0; i < 4; i++) {
      echomath::SesKademe &k = r.kademe[i];
      k.ses = SES[i];
      spkSetVolume(k.ses);
      echomath::DenemeSesi ds;
      hata = yankiKaydi(t.cap, t.ref, [&]() { return ds.sonraki(); });
      YankiGecis g;
      k.ok = !hata && yankiGecir(t.cap, t.ref, r.delay, ECHO_AEC_MODE, 3, OLC_AMB + 2000, OLC_AMB + OLC_SES / 2, g);
      if (!k.ok) { Log.printf("[yankı] ses %%%d ölçülemedi: %s\n", k.ses, hata ? hata : "yankı silme kurulamadı"); break; }
      k.yankiDb = enerjiDb(g.mic2, g.n) + ECHO_HEAD_DB;
      k.hep = enerjiDb(g.mic2, g.n) - enerjiDb(g.out2, g.n);
      k.ust = enerjiDb(g.mic2 - g.micLo, g.n) - enerjiDb(g.out2 - g.outLo, g.n);
      Log.printf("[yankı] ses %%%d: yankı %.0f dBFS, doğrusal bastırma %.0f dB (1 kHz üstü %.0f dB)\n", k.ses, k.yankiDb, k.hep, k.ust);
    }
    spkSetVolume(eskiSes);
    if (r.kademe[3].ok) r.temizSes = echomath::temizSes(r.kademe, 4);
  }
  r.ok = r.run[0].ok && r.run[1].ok && r.run[2].ok;
  if (!r.ok) snprintf(r.err, sizeof(r.err), "yankı silme kurulamadı");
  return r.ok;
}

// Ölçüm kendi görevinde koşar: ESP-SR'nin yankı silmesi Arduino döngüsünün 8 KB'lık yığınına sığmayabilir.
static EchoCal *measOut = nullptr;
static volatile bool measDone = false, measOk = false;
static bool measKademeli = false;
static void echoMeasureTask(void *) {
  measOk = echoMeasureImpl(*measOut, measKademeli);
  measDone = true;
  vTaskDelete(nullptr);
}
bool echoMeasure(EchoCal &r, bool kademeli) {
  memset(&r, 0, sizeof(r));
  measOut = &r;
  measKademeli = kademeli;
  measDone = false;
  measOk = false;
  if (xTaskCreatePinnedToCore(echoMeasureTask, "nova_echo", 16384, nullptr, 2, nullptr, 1) != pdPASS) {
    snprintf(r.err, sizeof(r.err), "ölçüm görevi kurulamadı (bellek)");
    return false;
  }
  uint32_t t0 = millis();
  while (!measDone && millis() - t0 < 120000) vTaskDelay(pdMS_TO_TICKS(20));
  if (!measDone) { snprintf(r.err, sizeof(r.err), "ölçüm bitmedi"); return false; }
  return measOk;
}

const char *echoRunName(const EchoCal::Run &run) { return aecName(run.mode, run.nlp); }

// I2S çıkış sinyalini ikinci bir pine de kopyalar (sol amfi için)
static void mirrorOutput(int pin, uint32_t signal) {
  gpio_reset_pin((gpio_num_t)pin);
  gpio_set_direction((gpio_num_t)pin, GPIO_MODE_OUTPUT);
  esp_rom_gpio_connect_out_signal(pin, signal, false, false);
}

// Kapatılan tarafın veri pini 0'a çekilir: saatler akmaya devam eder, ses gitmez.
void audioRoute(bool left, bool right) {
  uint32_t sig = i2s_periph_signal[I2S_NUM_0].data_out_sig;
  esp_rom_gpio_connect_out_signal(PIN_AMP_L_DIN, left ? sig : SIG_GPIO_OUT_IDX, false, false);
  if (!left) gpio_set_level((gpio_num_t)PIN_AMP_L_DIN, 0);
  esp_rom_gpio_connect_out_signal(PIN_AMP_R_DIN, right ? sig : SIG_GPIO_OUT_IDX, false, false);
  if (!right) gpio_set_level((gpio_num_t)PIN_AMP_R_DIN, 0);
}

bool audioBegin() {
  // ----- çalma tamponu -----
  if (!ringMem) {
    bool ps = psramFound();
    ringCap = (size_t)SPK_RATE * 2 * (ps ? SPK_RING_MS : SPK_RING_MS_NOPSRAM) / 1000;
    ringMem = (uint8_t *)(ps ? ps_malloc(ringCap) : malloc(ringCap));
    if (!ringMem) { Log.println("[ses] tampon ayrılamadı"); return false; }
    Log.printf("[ses] çalma tamponu %u ms (%s)\n", (unsigned)(ringCap / 2 * 1000 / SPK_RATE), ps ? "PSRAM" : "heap");
  }
  engine.init(ringMem, ringCap, SPK_BLOCK, (size_t)SPK_RATE * 2 * SPK_PREBUF_MS / 1000);
  engine.setYeniden((size_t)SPK_RATE * 2 * SPK_YENIDEN_MS / 1000);
  loud.setup((float)SPK_RATE, SPK_HPF_HZ, SPK_BOOST_DB, powf(10.0f, SPK_CEILING_DB / 20.0f), 3.0f, SPK_LIMIT_REL_MS);
  loud.setOutMax(powf(10.0f, SPK_OUT_MAX_DB / 20.0f));
  spkSetVolume(volumePct);
  Log.printf("[ses] ses ayarı %%%d, gürlük artırma +%.0f dB (sınırlayıcı tavanı %.0f dB)\n", (int)volumePct, (double)SPK_BOOST_DB,
             (double)SPK_CEILING_DB);

  // ----- amfiler: I2S0 TX -----
  i2s_chan_config_t txc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  txc.dma_desc_num = 8;
  txc.dma_frame_num = SPK_BLOCK;
  txc.auto_clear = true;
  if (i2s_new_channel(&txc, &txChan, nullptr) != ESP_OK) return false;

  i2s_std_config_t tx = {};
  tx.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SPK_RATE);
  tx.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
  tx.gpio_cfg.mclk = I2S_GPIO_UNUSED;
  tx.gpio_cfg.bclk = (gpio_num_t)PIN_AMP_R_BCLK;
  tx.gpio_cfg.ws = (gpio_num_t)PIN_AMP_R_LRC;
  tx.gpio_cfg.dout = (gpio_num_t)PIN_AMP_R_DIN;
  tx.gpio_cfg.din = I2S_GPIO_UNUSED;
  if (i2s_channel_init_std_mode(txChan, &tx) != ESP_OK) return false;

  // Aynı üç sinyal sol amfinin pinlerine de gitsin
  mirrorOutput(PIN_AMP_L_BCLK, i2s_periph_signal[I2S_NUM_0].m_tx_bck_sig);
  mirrorOutput(PIN_AMP_L_LRC,  i2s_periph_signal[I2S_NUM_0].m_tx_ws_sig);
  mirrorOutput(PIN_AMP_L_DIN,  i2s_periph_signal[I2S_NUM_0].data_out_sig);

  // ----- mikrofonlar: I2S1 RX -----
  i2s_chan_config_t rxc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
  rxc.dma_desc_num = 6;
  rxc.dma_frame_num = 320;
  if (i2s_new_channel(&rxc, nullptr, &rxChan) != ESP_OK) return false;

  i2s_std_config_t rx = {};
  rx.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(MIC_RATE);
  rx.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO);
  rx.gpio_cfg.mclk = I2S_GPIO_UNUSED;
  rx.gpio_cfg.bclk = (gpio_num_t)PIN_MIC_SCK;
  rx.gpio_cfg.ws = (gpio_num_t)PIN_MIC_WS;
  rx.gpio_cfg.dout = I2S_GPIO_UNUSED;
  rx.gpio_cfg.din = (gpio_num_t)PIN_MIC_SD;
  if (i2s_channel_init_std_mode(rxChan, &rx) != ESP_OK) return false;

  if (i2s_channel_enable(txChan) != ESP_OK) return false;
  if (i2s_channel_enable(rxChan) != ESP_OK) return false;
  applyMicDrive(PIN_MIC_SCK, PIN_MIC_WS);
  rxOn = true;

  // Çalışma tamponları ve mikrofon kuyruğu (6 x 2,5 KB) PSRAM'de; kuyruk alınamazsa iç RAM'de
  psLazy(refRing, REF_N);                       // yankı silmenin referans halkası (128 KB, PSRAM)
  psLazy(playMono, SPK_BLOCK);
  psLazy(playStereo, SPK_BLOCK * 2);
  psLazy(micRaw, MIC_RAW_N);
  psLazy(micFrame, MIC_FRAME_SAMPLES);
  psLazy(micDrop, MIC_FRAME_BYTES);
  if (!playMono || !playStereo || !micRaw || !micFrame || !micDrop) return false;
  if (!micQ && ON_KAYIT_MS > 0) {               // 2.9.37: ön kayıt için uzun kuyruk (8 sn = 250 KB)
    const int n = ON_KAYIT_MS / (MIC_FRAME_SAMPLES * 1000 / MIC_RATE);
    micQ = xQueueCreateWithCaps(n > MIC_Q_N ? n : MIC_Q_N, MIC_FRAME_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (micQ && n > MIC_Q_N) micQKap = n;
    micDerinKuyruk(false);
  }
  if (!micQ) micQ = xQueueCreateWithCaps(MIC_Q_N, MIC_FRAME_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!micQ) micQ = xQueueCreate(MIC_Q_N, MIC_FRAME_BYTES);
  if (!micQ) return false;
  running = true;
  xTaskCreatePinnedToCore(playTask, "nova_play", 8192, nullptr, 6, &playH, 1);   // seviye satırı ondalıklı yazdırıyor: yığın geniş
  xTaskCreatePinnedToCore(micTask, "nova_mic", 16384, nullptr, 5, &micH, 1);   // yankı silme (ESP-SR) yığın ister
  return true;
}

void audioStop() {
  if (!running) return;
  running = false;
  for (int i = 0; i < 100 && micBusy; i++) vTaskDelay(pdMS_TO_TICKS(100));   // öz-test sürüyorsa bitsin
  vTaskDelay(pdMS_TO_TICKS(300));               // görevler kendi kendine çıksın
  playH = micH = nullptr;
  if (txChan) { i2s_channel_disable(txChan); i2s_del_channel(txChan); txChan = nullptr; }
  if (rxChan) { rxDisable(); i2s_del_channel(rxChan); rxChan = nullptr; }
}
