#include "ses.h"
#include <math.h>
#include <string.h>
#include "../../nova_live/config.h"   // nova_live: pinler, MIC_SHIFT, SPK_* (yalnızca #define)
#include "../../nova_live/loudness.h" // nova_live: süzgeç + kazanç + sınırlayıcı (çalma yolu nova_live'daki gibi)
#include "kayit.h"
#include "driver/i2s_std.h"
#include "driver/gpio.h"
#include "soc/i2s_periph.h"
#include "esp_rom_gpio.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/stream_buffer.h"
#include "freertos/idf_additions.h"
#include "esp_opus_enc.h"
#include "esp_opus_dec.h"

namespace {

// Mikrofon: 20 ms çerçeve, 16 kHz mono -> Opus. Hoparlör: 24 kHz.
const int MIC_HZ = 16000, CERCEVE = 320;              // 20 ms
const int HOP_HZ = 24000, HOP_PARCA = 240;            // 10 ms
const int ON_TAMPON_MS = 60;                          // çalmaya başlamadan önce biriktirilen
const uint32_t HALKA_BAYT = HOP_HZ * 2 * 2;           // 2 sn mono 16 bit
// Kapı (yankı silme yokken): hoparlörden ses çıktıktan sonra bu kadar ms modele sessizlik gider
const int KAPI_KUYRUK_MS = 300;
const int HOP_SES_ESIK = 300;                         // çözülen sesin "konuşma" sayıldığı RMS
const int MIK_SES_ESIK = 400;                         // mikrofonda konuşma (RMS, 16 bit)
const int SOZ_BITTI_MS = 500;                         // bu kadar sessizlik: kullanıcının sözü bitti

i2s_chan_handle_t tx = nullptr, rx = nullptr;
Loudness ses;
StreamBufferHandle_t halka = nullptr;                 // çözülmüş ses (mono 24 kHz), PSRAM
QueueHandle_t gelenQ = nullptr;                       // Opus paketleri (PSRAM)
struct Paket { int16_t n; uint8_t b[400]; };
volatile bool akis = false;
int (*gonderFn)(const uint8_t *, int, uint32_t) = nullptr;
SesSayac say = {};
portMUX_TYPE sayKilit = portMUX_INITIALIZER_UNLOCKED;

volatile int64_t hopSesSonUs = 0;                     // hoparlöre en son yüksek ses yazılan an
volatile int64_t ilkModelSesiUs = 0, akisBasladiUs = 0;  // 0.3: oturumda modelden ilk ses
volatile uint32_t mikTepeEkran = 0, hopTepeEkran = 0;    // 0.5: ekran için (okununca sıfırlanır)
TaskHandle_t mikH = nullptr, cozH = nullptr;
const int SESSIZ_RMS = 80;                             // bunun altı "sessiz" parça (sunucunun sessizlik paketleri ~0)
const int TAMPON_FAZLA_MS = 140;                       // tampon ön tamponu bu kadar aşarsa sessiz parçalar atılır
volatile int64_t sozSonUs = 0, sozBittiUs = 0;        // kullanıcının en son konuştuğu an / sözün bittiği an
volatile bool konusuyor = false, cevapBekleniyor = false;
volatile int cevapMs = -1;

int64_t simdiUs() { return esp_timer_get_time(); }
uint32_t rmsOf(const int16_t *s, int n) {
  uint64_t q = 0;
  for (int i = 0; i < n; i++) q += (int64_t)s[i] * s[i];
  return n ? (uint32_t)sqrtf((float)(q / (uint64_t)n)) : 0;
}

void ikinciPin(int pin, uint32_t sinyal) {
  gpio_reset_pin((gpio_num_t)pin);
  gpio_set_direction((gpio_num_t)pin, GPIO_MODE_OUTPUT);
  esp_rom_gpio_connect_out_signal(pin, sinyal, false, false);
}

bool i2sKur() {
  i2s_chan_config_t tc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  tc.dma_desc_num = 6;
  tc.dma_frame_num = HOP_PARCA;
  tc.auto_clear = true;
  if (i2s_new_channel(&tc, &tx, nullptr) != ESP_OK) return false;
  i2s_std_config_t t = {};
  t.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(HOP_HZ);
  t.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
  t.gpio_cfg.mclk = I2S_GPIO_UNUSED;
  t.gpio_cfg.bclk = (gpio_num_t)PIN_AMP_R_BCLK;
  t.gpio_cfg.ws = (gpio_num_t)PIN_AMP_R_LRC;
  t.gpio_cfg.dout = (gpio_num_t)PIN_AMP_R_DIN;
  t.gpio_cfg.din = I2S_GPIO_UNUSED;
  if (i2s_channel_init_std_mode(tx, &t) != ESP_OK) return false;
  ikinciPin(PIN_AMP_L_BCLK, i2s_periph_signal[I2S_NUM_0].m_tx_bck_sig);   // sol amfi aynı sinyali alır
  ikinciPin(PIN_AMP_L_LRC, i2s_periph_signal[I2S_NUM_0].m_tx_ws_sig);
  ikinciPin(PIN_AMP_L_DIN, i2s_periph_signal[I2S_NUM_0].data_out_sig);

  i2s_chan_config_t rc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
  rc.dma_desc_num = 6;
  rc.dma_frame_num = CERCEVE;
  if (i2s_new_channel(&rc, nullptr, &rx) != ESP_OK) return false;
  i2s_std_config_t r = {};
  r.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(MIC_HZ);
  r.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO);
  r.gpio_cfg.mclk = I2S_GPIO_UNUSED;
  r.gpio_cfg.bclk = (gpio_num_t)PIN_MIC_SCK;
  r.gpio_cfg.ws = (gpio_num_t)PIN_MIC_WS;
  r.gpio_cfg.dout = I2S_GPIO_UNUSED;
  r.gpio_cfg.din = (gpio_num_t)PIN_MIC_SD;
  if (i2s_channel_init_std_mode(rx, &r) != ESP_OK) return false;
  if (i2s_channel_enable(tx) != ESP_OK || i2s_channel_enable(rx) != ESP_OK) return false;
  gpio_set_drive_capability((gpio_num_t)PIN_MIC_SCK, (gpio_drive_cap_t)MIC_DRIVE);   // nova_live'daki sürüş gücü
  gpio_set_drive_capability((gpio_num_t)PIN_MIC_WS, (gpio_drive_cap_t)MIC_DRIVE);
  return true;
}

// ---- mikrofon -> Opus -> WebRTC
void mikGorevi(void *) {
  esp_opus_enc_config_t c = ESP_OPUS_ENC_CONFIG_DEFAULT();
  c.sample_rate = MIC_HZ;
  c.channel = 1;
  c.bitrate = 24000;
  c.frame_duration = ESP_OPUS_ENC_FRAME_DURATION_20_MS;
  c.application_mode = ESP_OPUS_ENC_APPLICATION_VOIP;
  c.complexity = 1;          // 0.5: 3'te çekirdek 1 doluyordu (kodlama ort. 10-15 ms / 20 ms); çözücü geride kaldı
  c.enable_fec = true;
  void *enc = nullptr;
  if (esp_opus_enc_open(&c, sizeof(c), &enc) != ESP_AUDIO_ERR_OK) {
    kayitYaz("[ses] HATA: Opus kodlayıcı açılamadı");
    vTaskDeleteWithCaps(nullptr);
    return;
  }
  int inSz = 0, outSz = 0;
  esp_opus_enc_get_frame_size(enc, &inSz, &outSz);
  kayitYaz("[ses] Opus kodlayıcı: 16 kHz mono, 20 ms, 24 kb/sn, karmaşıklık 1 (giriş %d B, çıkış en çok %d B)", inSz, outSz);
  int32_t *ham = (int32_t *)heap_caps_malloc(CERCEVE * 2 * 4, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
  int16_t *pcm = (int16_t *)heap_caps_malloc(CERCEVE * 2, MALLOC_CAP_SPIRAM);
  uint8_t *opus = (uint8_t *)heap_caps_malloc(outSz > 0 ? outSz : 1500, MALLOC_CAP_SPIRAM);
  float hpY = 0, hpX = 0;                               // DC atıcı (~100 Hz)
  int sessizN = 0;
  uint32_t pts = 0;
  for (;;) {
    size_t got = 0;
    if (i2s_channel_read(rx, ham, CERCEVE * 2 * 4, &got, pdMS_TO_TICKS(200)) != ESP_OK || got < CERCEVE * 2 * 4) continue;
    for (int i = 0; i < CERCEVE; i++) {
      float m = 0.5f * (float)((ham[2 * i] >> MIC_SHIFT) + (ham[2 * i + 1] >> MIC_SHIFT));
      float y = m - hpX + 0.961f * hpY;
      hpX = m;
      hpY = y;
      float v = y * (MIC_UPLINK_GAIN_Q8 / 256.0f);   // 0.3: Nova'daki gibi 2x (nova_live link.cpp)
      // 0.5: yumuşak sınır. 2x'te yüksek sesli sözün tepesi kırpılıyordu (01:41 kaydı, 0 dBFS); 24000'in
      // üstü tanh ile 32767'ye yaklaştırılır, sert kırpma yok.
      float av = v < 0 ? -v : v;
      if (av > 24000.0f) {
        float u = 24000.0f + 8767.0f * tanhf((av - 24000.0f) / 8767.0f);
        v = v < 0 ? -u : u;
      }
      pcm[i] = (int16_t)v;
    }
    int64_t t = simdiUs();
    // Kullanıcının sözü: yalnızca hoparlör susarken bakılır (yoksa Nova'nın kendi sesi sayılır)
    bool hopSusuyor = t - hopSesSonUs > (int64_t)KAPI_KUYRUK_MS * 1000;
    uint32_t r = rmsOf(pcm, CERCEVE);
    if (akis && hopSusuyor) {
      uint32_t tp = 0;
      for (int i = 0; i < CERCEVE; i++) { uint32_t a = (uint32_t)(pcm[i] < 0 ? -(int32_t)pcm[i] : pcm[i]); if (a > tp) tp = a; }
      portENTER_CRITICAL(&sayKilit);
      if (tp > say.mikTepe) say.mikTepe = tp;
      if (tp > mikTepeEkran) mikTepeEkran = tp;
      if (r > MIK_SES_ESIK) say.mikSesliCerceve++;
      portEXIT_CRITICAL(&sayKilit);
    }
    if (hopSusuyor && r > MIK_SES_ESIK) {
      sozSonUs = t;
      sessizN = 0;
      if (!konusuyor) konusuyor = true;
    } else if (konusuyor && ++sessizN * 20 >= SOZ_BITTI_MS) {
      konusuyor = false;
      sozBittiUs = sozSonUs;
      cevapBekleniyor = true;
    }
    if (!akis || !gonderFn) { pts += 20; continue; }
    portENTER_CRITICAL(&sayKilit);
    say.toplamCerceve++;
    if (!hopSusuyor) say.kapaliCerceve++;
    portEXIT_CRITICAL(&sayKilit);
    if (!hopSusuyor) memset(pcm, 0, CERCEVE * 2);       // Nova konuşuyor: modele sessizlik (yankı silme yok)
    esp_audio_enc_in_frame_t in = {};
    in.buffer = (uint8_t *)pcm;
    in.len = CERCEVE * 2;
    esp_audio_enc_out_frame_t out = {};
    out.buffer = opus;
    out.len = outSz > 0 ? outSz : 1500;
    int64_t a = simdiUs();
    esp_audio_err_t e = esp_opus_enc_process(enc, &in, &out);
    uint32_t us = (uint32_t)(simdiUs() - a);
    if (e == ESP_AUDIO_ERR_OK && out.encoded_bytes > 0) {
      int g = gonderFn(opus, (int)out.encoded_bytes, pts);
      portENTER_CRITICAL(&sayKilit);
      say.kodlamaUs += us; say.kodlamaN++;
      if (us > say.kodlamaEnCokUs) say.kodlamaEnCokUs = us;
      if (g == 0) { say.gidenBayt += out.encoded_bytes; say.gidenPaket++; } else say.gonderHatasi++;
      portEXIT_CRITICAL(&sayKilit);
    }
    pts += 20;
  }
}

// ---- WebRTC -> Opus çözücü -> sınırlayıcı -> halka
void cozGorevi(void *) {
  esp_opus_dec_cfg_t c = {};
  c.sample_rate = HOP_HZ;
  c.channel = 1;
  c.frame_duration = ESP_OPUS_DEC_FRAME_DURATION_INVALID;    // paket süresi ne gelirse (çıkış 60 ms'ye göre)
  c.self_delimited = false;
  void *dec = nullptr;
  if (esp_opus_dec_open(&c, sizeof(c), &dec) != ESP_AUDIO_ERR_OK) {
    kayitYaz("[ses] HATA: Opus çözücü açılamadı");
    vTaskDeleteWithCaps(nullptr);
    return;
  }
  const int OUT = HOP_HZ * 120 / 1000 * 2;                  // 120 ms'ye yetecek kadar
  int16_t *pcm = (int16_t *)heap_caps_malloc(OUT, MALLOC_CAP_SPIRAM);
  int16_t *isl = (int16_t *)heap_caps_malloc(OUT, MALLOC_CAP_SPIRAM);
  Paket *p = (Paket *)heap_caps_malloc(sizeof(Paket), MALLOC_CAP_SPIRAM);
  for (;;) {
    if (xQueueReceive(gelenQ, p, portMAX_DELAY) != pdTRUE) continue;
    esp_audio_dec_in_raw_t raw = {};
    raw.buffer = p->b;
    raw.len = (uint32_t)p->n;
    esp_audio_dec_out_frame_t fr = {};
    fr.buffer = (uint8_t *)pcm;
    fr.len = OUT;
    esp_audio_dec_info_t info = {};
    int64_t a = simdiUs();
    esp_audio_err_t e = esp_opus_dec_decode(dec, &raw, &fr, &info);
    uint32_t us = (uint32_t)(simdiUs() - a);
    if (e != ESP_AUDIO_ERR_OK || !fr.decoded_size) {
      portENTER_CRITICAL(&sayKilit); say.cozmeHatasi++; portEXIT_CRITICAL(&sayKilit);
      continue;
    }
    int n = (int)(fr.decoded_size / 2);
    portENTER_CRITICAL(&sayKilit);
    say.cozmeUs += us; say.cozmeN++;
    if (us > say.cozmeEnCokUs) say.cozmeEnCokUs = us;
    portEXIT_CRITICAL(&sayKilit);
    if (!akis) continue;
    uint32_t r = rmsOf(pcm, n);
    {
      uint32_t tp = 0;
      for (int i = 0; i < n; i++) { uint32_t a = (uint32_t)(pcm[i] < 0 ? -(int32_t)pcm[i] : pcm[i]); if (a > tp) tp = a; }
      if (tp > hopTepeEkran) hopTepeEkran = tp;
    }
    // 0.5: tampon şiştiyse (01:41 kaydında 270 -> 650 ms) sessiz parçalar atılır: gecikme birikmez, söz kesilmez
    if (r < SESSIZ_RMS && sesTamponMs() > (uint32_t)(ON_TAMPON_MS + TAMPON_FAZLA_MS)) {
      portENTER_CRITICAL(&sayKilit); say.atilanSessizMs += (uint32_t)(n * 1000 / HOP_HZ); portEXIT_CRITICAL(&sayKilit);
      continue;
    }
    if (r > HOP_SES_ESIK) {
      int64_t t = simdiUs();
      portENTER_CRITICAL(&sayKilit); say.hopSesliCerceve++; portEXIT_CRITICAL(&sayKilit);
      if (!ilkModelSesiUs) ilkModelSesiUs = t;
      if (cevapBekleniyor && sozBittiUs) {          // kullanıcının sözünden sonra ilk yüksek ses
        cevapMs = (int)((t - sozBittiUs) / 1000);
        cevapBekleniyor = false;
      }
      // Hoparlörden çıkacağı an: halkada bekleyen kadar sonra
      hopSesSonUs = t + (int64_t)sesTamponMs() * 1000;
    }
    ses.process(pcm, isl, (size_t)n);
    xStreamBufferSend(halka, isl, (size_t)n * 2, 0);
  }
}

// ---- halka -> I2S (stereo kopya)
void calGorevi(void *) {
  int16_t *mono = (int16_t *)heap_caps_malloc(HOP_PARCA * 2, MALLOC_CAP_INTERNAL);
  int16_t *st = (int16_t *)heap_caps_malloc(HOP_PARCA * 4, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
  bool caliyor = false;
  int64_t bosAt = 0;
  for (;;) {
    size_t var = xStreamBufferBytesAvailable(halka);
    if (!caliyor && var >= (size_t)HOP_HZ * 2 * ON_TAMPON_MS / 1000) {
      caliyor = true;
      // Boşaldıktan hemen sonra ses yeniden geldiyse cümlenin ortasında takılmıştır (cevabın sonu değil)
      if (bosAt && simdiUs() - bosAt < 400000) { portENTER_CRITICAL(&sayKilit); say.bosalma++; portEXIT_CRITICAL(&sayKilit); }
      bosAt = 0;
    }
    size_t n = 0;
    if (caliyor) n = xStreamBufferReceive(halka, mono, HOP_PARCA * 2, 0);
    if (caliyor && n < HOP_PARCA * 2) {
      if (n == 0) {                                  // tampon boşaldı: yeniden biriktir
        caliyor = false;
        bosAt = simdiUs();
      }
      memset((uint8_t *)mono + n, 0, HOP_PARCA * 2 - n);
    }
    if (!caliyor) memset(mono, 0, HOP_PARCA * 2);
    for (int i = 0; i < HOP_PARCA; i++) st[2 * i] = st[2 * i + 1] = mono[i];
    size_t w = 0;
    i2s_channel_write(tx, st, HOP_PARCA * 4, &w, pdMS_TO_TICKS(100));
  }
}

}  // namespace

bool sesBasla(int sesYuzde, int (*gonder)(const uint8_t *, int, uint32_t)) {
  gonderFn = gonder;
  if (!i2sKur()) { kayitYaz("[ses] HATA: I2S kurulamadı"); return false; }
  ses.setup((float)HOP_HZ, SPK_HPF_HZ, SPK_BOOST_DB_GPTLIVE, powf(10.0f, SPK_CEILING_DB / 20.0f), 3.0f, SPK_LIMIT_REL_MS);
  float g = (sesYuzde < 0 ? 0 : sesYuzde > 100 ? 100 : sesYuzde) / 100.0f;
  ses.setVolume(g * g);                                  // nova_live'daki gibi karesel eğri
  halka = xStreamBufferCreateWithCaps(HALKA_BAYT, 1, MALLOC_CAP_SPIRAM);
  gelenQ = xQueueCreateWithCaps(64, sizeof(Paket), MALLOC_CAP_SPIRAM);   // 0.5: 32 -> 64 (01:41'de taştı)
  if (!halka || !gelenQ) { kayitYaz("[ses] HATA: tampon ayrılamadı"); return false; }
  // Opus görevlerinin yığını büyük (Espressif örneği 40 KB): PSRAM'de, iç RAM'i yemesin
  // 0.5: çözücü çekirdek 0'a (WiFi ve WebRTC'nin yanına); kodlayıcı ve çalma çekirdek 1'de. 0.4'te üçü de
  // çekirdek 1'deydi; kodlayıcı (öncelik 10) çözücüyü (9) bekletiyor, gelen paket kuyruğu taşıyordu.
  bool ok = xTaskCreatePinnedToCoreWithCaps(mikGorevi, "mik", 40 * 1024, nullptr, 10, &mikH, 1, MALLOC_CAP_SPIRAM) == pdPASS &&
            xTaskCreatePinnedToCoreWithCaps(cozGorevi, "coz", 40 * 1024, nullptr, 9, &cozH, 0, MALLOC_CAP_SPIRAM) == pdPASS &&
            xTaskCreatePinnedToCore(calGorevi, "cal", 4096, nullptr, 12, nullptr, 1) == pdPASS;
  if (!ok) kayitYaz("[ses] HATA: ses görevleri kurulamadı");
  kayitYaz("[ses] hoparlör 24 kHz, mikrofon 16 kHz; ses %%%d, gürlük +%.0f dB; yankı silme yok (Nova konuşurken modele sessizlik gider)",
           sesYuzde, (double)SPK_BOOST_DB_GPTLIVE);
  return ok;
}

void sesAkis(bool acik) {
  akis = acik;
  if (acik) { ilkModelSesiUs = 0; akisBasladiUs = simdiUs(); }
  if (!acik) {
    xQueueReset(gelenQ);
    xStreamBufferReset(halka);
    cevapBekleniyor = false;
    cevapMs = -1;
  }
}

void sesGelen(const uint8_t *opus, int n) {
  if (!gelenQ || n <= 0) return;
  static Paket p;                                        // yalnızca WebRTC görevinden çağrılır
  if (n > (int)sizeof(p.b)) n = sizeof(p.b);
  p.n = (int16_t)n;
  memcpy(p.b, opus, (size_t)n);
  portENTER_CRITICAL(&sayKilit);
  say.gelenBayt += (uint32_t)n;
  say.gelenPaket++;
  if (n > 20) say.sesliPaket++;
  portEXIT_CRITICAL(&sayKilit);
  if (xQueueSend(gelenQ, &p, 0) != pdTRUE) { portENTER_CRITICAL(&sayKilit); say.kuyrukTasma++; portEXIT_CRITICAL(&sayKilit); }
}

void sesSayacAl(SesSayac *s, bool sifirla) {
  portENTER_CRITICAL(&sayKilit);
  *s = say;
  if (sifirla) say = SesSayac{};
  portEXIT_CRITICAL(&sayKilit);
}

uint32_t sesTamponMs() { return halka ? (uint32_t)(xStreamBufferBytesAvailable(halka) / 2 * 1000 / HOP_HZ) : 0; }

int sesCevapGecikmesi() {
  int v = cevapMs;
  cevapMs = -1;
  return v;
}
bool sesKullaniciKonusuyor() { return konusuyor; }

bool sesNovaKonusuyor() { return simdiUs() < hopSesSonUs + 250000; }
uint32_t sesMikTepeAl() { uint32_t v = mikTepeEkran; mikTepeEkran = 0; return v; }
uint32_t sesHopTepeAl() { uint32_t v = hopTepeEkran; hopTepeEkran = 0; return v; }
void sesYigin(uint32_t *mikBos, uint32_t *cozBos) {
  *mikBos = mikH ? (uint32_t)uxTaskGetStackHighWaterMark(mikH) : 0;
  *cozBos = cozH ? (uint32_t)uxTaskGetStackHighWaterMark(cozH) : 0;
}

uint32_t sesIlkModelSesiMs() {
  int64_t a = ilkModelSesiUs, b = akisBasladiUs;
  return a && b && a > b ? (uint32_t)((a - b) / 1000) : 0;
}

// İki kısa ton (660 Hz + 880 Hz, 120'şer ms, ~-14 dBFS): "konuşabilirsin". Sınırlayıcıdan geçmez.
void sesBip() {
  if (!halka) return;
  static int16_t b[HOP_HZ * 260 / 1000];
  const int N1 = HOP_HZ * 120 / 1000, BOS = HOP_HZ * 20 / 1000, N = N1 * 2 + BOS;
  for (int i = 0; i < N; i++) {
    int k = i < N1 ? i : (i < N1 + BOS ? -1 : i - N1 - BOS);
    float f = i < N1 ? 660.0f : 880.0f;
    float zarf = k < 0 ? 0.0f : (k < 240 ? k / 240.0f : (k > N1 - 240 ? (N1 - k) / 240.0f : 1.0f));
    b[i] = k < 0 ? 0 : (int16_t)(6500.0f * zarf * sinf(6.2831853f * f * k / HOP_HZ));
  }
  hopSesSonUs = simdiUs() + (int64_t)(sesTamponMs() + 300) * 1000;   // bip çalarken mikrofon modele sessizlik yollar
  xStreamBufferSend(halka, b, (size_t)N * 2, pdMS_TO_TICKS(50));
}
uint32_t sesSonKonusmaMs() { return (uint32_t)(sozSonUs / 1000); }
