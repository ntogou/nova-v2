// WebRTC taşıması (Aşama 4, 2.9.20). Ne yaptığı tasima_rtc.h'de. Başlangıç noktası deneme programı
// (firmware/nova_webrtc_deneme/main/rtc.cpp, ses.cpp; kartta 23 Kasım'da çalıştı: POST 1,7 sn, ICE-lite 2,5 sn,
// session.started 4,2 sn). Yalnızca ESP-IDF'in NOVA_RTC derlemesinde derlenir; Arduino IDE'de bu dosya boş.
//
// Görevler:
//   ağ görevi (link)  baglan / olayGonder / al / sesGonder / kapat: kayıt satırları yalnızca buradan yazılır
//   nova_peer         esp_peer_main_loop (ICE, DTLS, SRTP, SCTP); geri çağrılar burada, yalnızca kuyruğa yazar
//   nova_rtc_kur      açılışta bir kez: Opus kodlayıcı ve çözücü, DTLS sertifikası; sonra kendini siler
//   nova_opus         oturum boyunca (2.9.22): mikrofonu Opus'a kodlar ve yollar; gelen Opus'u 24 kHz PCM'e çözer.
//                     Yığını iç RAM'de (yer varsa), aralıksız 15 ms çalışınca 1-2 ms bırakır (çekirdek 0 kilitlenmesin).
// Kuyruklar PSRAM'de (FreeRTOS halka tamponu, öğe öğe): gelen olaylar, gelen Opus, çözülmüş ses, giden mikrofon.
// esp_peer'in kendi belleği de PSRAM'de (2.9.22, dosyanın sonu): iç RAM WebRTC oturumunda ~45 KB'a düşüyordu.
#ifdef NOVA_RTC
#include "tasima_rtc.h"
#include "config.h"
#include "rtc_govde.h"
#include "psjson.h"
#include <stdio.h>
#include <string.h>
#include "esp_peer.h"
#include "esp_peer_default.h"
#include "esp_opus_enc.h"
#include "esp_opus_dec.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "freertos/ringbuf.h"
#include "freertos/idf_additions.h"

#include <stdarg.h>
#include "netlog.h"
#include "utf8kopya.h"
#include "audio.h"

// ---------------------------------------------------------------- esp_peer'in belleği PSRAM'de (2.9.22)
// 02:42 kaydında iç RAM bağlanmadan önce 107 KB, oturumda (yankı silme dahil) 47-50 KB idi; WebSocket'te 74-83 KB.
// Farkın çoğu esp_peer'in küçük ayırmaları (4 KB altı malloc iç RAM'e gider). Derlenmiş kütüphanedeki
// (libpeer_default.a) malloc / calloc / realloc çağrıları derlemede nova_peer_* adına çevriliyor
// (derleme_araclari/idf_nova/ekler/esp_peer_psram.patch: objcopy --redefine-sym); kaynaktan derlenen kısmı
// media_lib_* kullanıyor (esp_peer'deki tanımlar zayıf, buradakiler geçer). free ortak: iki bellekten de bırakır.
// PSRAM'de yer yoksa iç RAM'e düşülür (sayılır).
static uint32_t peerAyirma = 0, peerIcDusen = 0;
static void *peerSay(void *p, bool ic) {
  __atomic_fetch_add(&peerAyirma, 1, __ATOMIC_RELAXED);
  if (p && ic) __atomic_fetch_add(&peerIcDusen, 1, __ATOMIC_RELAXED);
  return p;
}
extern "C" void *nova_peer_malloc(size_t n) {
  void *p = n ? heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : nullptr;
  return p ? peerSay(p, false) : peerSay(malloc(n), n != 0);
}
extern "C" void *nova_peer_calloc(size_t k, size_t n) {
  void *p = k && n ? heap_caps_calloc(k, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : nullptr;
  return p ? peerSay(p, false) : peerSay(calloc(k, n), k && n);
}
extern "C" void *nova_peer_realloc(void *eski, size_t n) {
  if (!n) return realloc(eski, 0);
  void *p = heap_caps_realloc(eski, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return p ? peerSay(p, false) : peerSay(realloc(eski, n), true);   // başarısızsa eski blok yerinde durur
}
extern "C" void *media_lib_malloc(size_t n) { return nova_peer_malloc(n); }
extern "C" void *media_lib_calloc(size_t k, size_t n) { return nova_peer_calloc(k, n); }
extern "C" void *media_lib_realloc(void *p, size_t n) { return nova_peer_realloc(p, n); }
static void peerBellekSayac(uint32_t *ayirma, uint32_t *icDusen) {
  *ayirma = __atomic_load_n(&peerAyirma, __ATOMIC_RELAXED);
  *icDusen = __atomic_load_n(&peerIcDusen, __ATOMIC_RELAXED);
}

namespace {

// Kayıt satırı tek parça yazılır (link.cpp'deki logLine gibi; o dosyaya özel). Yalnızca ağ görevinden çağrılır.
void logLine(const char *fmt, ...) {
  char b[512];
  va_list a;
  va_start(a, fmt);
  int n = vsnprintf(b, sizeof(b) - 1, fmt, a);
  va_end(a);
  size_t k = n < 0 ? 0 : (size_t)n;
  if (k > sizeof(b) - 2) k = utf8Kirp(b, sizeof(b) - 2);
  b[k] = '\n';
  Log.write((const uint8_t *)b, k + 1);
}

const size_t TEKLIF_CAP = 6 * 1024;
const size_t CEVAP_CAP = 96 * 1024;    // POST cevabı: SDP'nin yanında oturum ayarı da geri yazılabilir (kişilik + geçmiş)
const size_t HATA_CAP = 1024;
const size_t RB_OLAY = 192 * 1024;     // veri kanalından gelen olaylar (öğe en çok yarısı)
const size_t RB_GELEN = 32 * 1024;     // izden gelen, çözülmeyi bekleyen Opus paketleri
const size_t RB_SES = 96 * 1024;       // çözülmüş 24 kHz PCM (~2 sn)
const size_t RB_MIK = 32 * 1024;       // kodlanmayı bekleyen mikrofon (~0,8 sn)
const int MIK_N = MIC_RATE / 50;       // 20 ms'lik Opus çerçevesi
const int SES_N = SPK_RATE * 120 / 1000;   // bir Opus paketinin en uzunu (120 ms)
const uint32_t PEER_YIGIN = 24 * 1024, OPUS_YIGIN = 40 * 1024;   // deneme programındaki gibi (Opus yığın ister); PSRAM
const uint32_t OPUS_BEKLE_MS = 300;    // oturum açıldıktan sonra yankı silmenin kurulmasını en çok bu kadar bekle

struct MikParca {
  uint32_t pts;
  uint32_t konduMs;                    // 2.9.23: giden gecikme ölçümü (kuyruğa konduğu an)
  uint8_t sifir;                       // çerçeve tamamen sıfır (kapı kapalı ya da Nova konuşurken sessizlik)
  uint8_t bos[3];
  int16_t pcm[MIK_N];
};

enum Kip : uint8_t { K_KAPALI, K_TEKLIF, K_POST, K_BAGLANIYOR, K_ACIK, K_RED, K_BITTI };
enum IzTur : int16_t { IZ_DURUM, IZ_KANAL, IZ_KANAL_BASKA, IZ_KANAL_KAPANDI, IZ_UZAK_SES, IZ_COZULEN };
struct Iz { uint32_t t; int16_t tur; int16_t deger; uint32_t ek; };
const int IZ_N = 24;

struct Olcum {
  uint32_t gidenPaket, gidenBayt, gonderHata;
  uint32_t gelenPaket, gelenBayt;
  uint32_t olay, olayBayt, enBuyukOlay, kanalHata;
  uint32_t olayGidenBayt;              // 2.9.34: veri kanalından giden olaylar
  uint32_t kodN, kodEnCokUs, sifirN, onbellekN;
  uint64_t kodUs, sifirUs, cozUs;
  uint32_t cozN, cozEnCokUs, cozHata;
  uint32_t tasMik, tasGelen, tasSes, tasOlay;
  uint32_t nefes, enCokGeride;         // 2.9.22: Opus görevinin bıraktığı mola sayısı, kuyrukta en çok bekleyen mikrofon
  uint32_t gelenAraEnCokUs, gelenGecN, enCokGelen;   // 2.9.23: gelen RTP aralığı (jitter), >60 ms sayısı, gelen kuyruk zirvesi
  uint32_t gidisEnCokMs, gidisN, gidenSesli, gidenSessiz;   // 2.9.23: giden kuyruk+kodlama gecikmesi ve paket dağılımı
  uint64_t gidisSumMs;
};

portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
volatile int istenenBit = RTC_OPUS_BIT_HIZI, istenenKar = RTC_OPUS_KARMASIKLIK;   // 2.9.34
const uint32_t OPUS_YIGIN_BUYUK = 64 * 1024;   // karmaşıklık > 1: yığın PSRAM'de ve büyük (iç RAM'deki 26 KB yetmeyebilir)

struct Durum {
  // açılışta bir kez
  volatile int opusDurum = 0;          // 0 kuruluyor, 1 hazır (kodlayıcı, çözücü, DTLS sertifikası), -1 kurulamadı
  uint8_t *paket = nullptr;            // kodlanmış çerçeve (PSRAM)
  int16_t *pcm = nullptr;              // çözülmüş paket (PSRAM)
  // oturumun Opus görevleri (2.9.24: kodlama çekirdek 0, çözme çekirdek 1)
  TaskHandle_t opusH = nullptr, cozH = nullptr;
  volatile bool opusCalis = false, opusBitti = true, cozBitti = true;
  bool opusIc = false, cozIc = false;   // kodlama / çözme yığını iç RAM'de
  uint32_t acikAt = 0;                 // oturum açıldığı an (Opus görevleri yankı silmeden sonra kurulur)
  uint64_t oncekiKodUs = 0, oncekiCozUs = 0;   // durum satırında işlemci payı (son dönem, ayrı çekirdekler)
  uint32_t oncekiAt = 0;
  SemaphoreHandle_t kilit = nullptr;   // peer'i Opus görevi (gönderirken) ile kapatma arasında korur
  RingbufHandle_t rbOlay = nullptr, rbGelen = nullptr, rbSes = nullptr, rbMik = nullptr;
  void *enc = nullptr, *dec = nullptr;
  int encCikis = 0;
  // 2.9.34 (EES475): Opus ayarı çalışma anında (sonraki oturumda geçerli; görev başında uygulanır)
  int etkinBit = RTC_OPUS_BIT_HIZI, etkinKar = RTC_OPUS_KARMASIKLIK;
  uint32_t yiginBos = 0;               // kodlama görevinin yığınında en az kalan (bayt; oturum sonunda yazılır)
  char *teklif = nullptr, *cevap = nullptr, *bekleyen = nullptr;
  // bağlantı
  esp_peer_handle_t peer = nullptr;
  volatile bool peerCalis = false, peerBitti = true;
  volatile bool teklifVar = false, medya = false, kanalAcik = false, kanalKapandi = false, baglanamadi = false, koptu = false;
  volatile uint16_t kanalId = 0;
  volatile Kip kip = K_KAPALI;
  bool basladi = false;
  uint32_t t0 = 0, teklifAt = 0, postAt = 0, cevapAt = 0, durumAt = 0, pts = 0;
  int64_t sonGelenUs = 0;
  volatile bool ilkCozYazildi = false;
  char url[128] = "", yetki[200] = "", oturumId[48] = "";
  // al / birak
  int tutulan = 0;                     // 0 yok, Tasima::OLAY ya da Tasima::SES
  void *oge = nullptr;
  RingbufHandle_t ogeRb = nullptr;     // nullptr: uydurulan hata olayı (bekleyen)
  const uint8_t *gelenP = nullptr;
  size_t gelenN = 0, bekleyenN = 0;
  // hata
  char hata[200] = "", sebep[120] = "", govde[400] = "";
  int http = 0;
  bool bagHata = false;
  // ölçüm (birden çok görev yazar: mux ile)
  Olcum o = {};
  TasimaSayac sayac;
  // zaman çizgisi: geri çağrılar yazar, ağ görevi kayda basar
  Iz iz[IZ_N];
  volatile uint8_t izY = 0, izO = 0;
};
Durum R;

uint32_t simdi() { return (uint32_t)(esp_timer_get_time() / 1000); }
uint32_t gecen(uint32_t a) { return simdi() - a; }

void izEkle(int16_t tur, int16_t deger, uint32_t ek = 0) {
  uint32_t t = simdi();
  portENTER_CRITICAL(&mux);
  uint8_t y = R.izY, s = (uint8_t)((y + 1) % IZ_N);
  if (s != R.izO) {
    R.iz[y].t = t;
    R.iz[y].tur = tur;
    R.iz[y].deger = deger;
    R.iz[y].ek = ek;
    R.izY = s;
  }
  portEXIT_CRITICAL(&mux);
}

const char *durumAdi(esp_peer_state_t s) {
  switch (s) {
    case ESP_PEER_STATE_CLOSED: return "kapandı";
    case ESP_PEER_STATE_DISCONNECTED: return "koptu";
    case ESP_PEER_STATE_NEW_CONNECTION: return "yeni bağlantı";
    case ESP_PEER_STATE_CANDIDATE_GATHERING: return "ICE adayları toplanıyor";
    case ESP_PEER_STATE_PAIRING: return "ICE eşleşiyor";
    case ESP_PEER_STATE_PAIRED: return "ICE eşleşti";
    case ESP_PEER_STATE_CONNECTING: return "DTLS kuruluyor";
    case ESP_PEER_STATE_CONNECTED: return "bağlandı (ICE + DTLS)";
    case ESP_PEER_STATE_CONNECT_FAILED: return "BAĞLANAMADI";
    case ESP_PEER_STATE_DATA_CHANNEL_CONNECTED: return "SCTP bağlandı";
    case ESP_PEER_STATE_DATA_CHANNEL_OPENED: return "veri kanalı açıldı";
    case ESP_PEER_STATE_DATA_CHANNEL_CLOSED: return "veri kanalı kapandı";
    case ESP_PEER_STATE_REMOTE_AUDIO_TRACK_ADDED: return "uzak ses izi geldi";
    default: return nullptr;
  }
}

void izBas() {
  for (;;) {
    Iz z;
    bool var = false;
    portENTER_CRITICAL(&mux);
    if (R.izO != R.izY) {
      z = R.iz[R.izO];
      R.izO = (uint8_t)((R.izO + 1) % IZ_N);
      var = true;
    }
    portEXIT_CRITICAL(&mux);
    if (!var) return;
    unsigned t = (unsigned)(z.t - R.t0);
    if (z.tur == IZ_DURUM) {
      const char *ad = durumAdi((esp_peer_state_t)z.deger);
      if (ad) logLine("[rtc] %5u ms: %s (iç RAM boş %u KB)", t, ad, (unsigned)z.ek);
    } else if (z.tur == IZ_KANAL) {
      logLine("[rtc] %5u ms: veri kanalı \"oai-events\" açık (akış %d)", t, (int)z.deger);
    } else if (z.tur == IZ_KANAL_BASKA) {
      logLine("[rtc] %5u ms: başka bir veri kanalı açıldı (akış %d), kullanılmıyor", t, (int)z.deger);
    } else if (z.tur == IZ_KANAL_KAPANDI) {
      logLine("[rtc] %5u ms: veri kanalı kapandı", t);
    } else if (z.tur == IZ_UZAK_SES) {
      logLine("[rtc] uzak ses: %s, %u Hz, %d kanal", z.ek >> 31 ? "Opus" : "Opus değil", (unsigned)(z.ek & 0x7fffffff), (int)z.deger);
    } else if (z.tur == IZ_COZULEN) {
      logLine("[rtc] çözülen ilk paket: %u ms (%u B, %d kanal @ %u Hz)",
              (unsigned)(z.ek >> 16), (unsigned)(z.ek & 0xffffu), (int)z.deger, (unsigned)SPK_RATE);
    }
  }
}

// ---------------------------------------------------------------- esp_peer geri çağrıları (nova_peer görevi)
int onState(esp_peer_state_t s, void *) {
  izEkle(IZ_DURUM, (int16_t)s, (uint32_t)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
  if (s == ESP_PEER_STATE_CONNECTED) R.medya = true;
  if (s == ESP_PEER_STATE_DATA_CHANNEL_CONNECTED && R.peer) {
    // Kart SCTP'de sunucu rolünde: kanal kendiliğinden açılmaz, elle açılır (deneme programı, Espressif'in örneği)
    esp_peer_data_channel_cfg_t c = {};
    c.type = ESP_PEER_DATA_CHANNEL_RELIABLE;
    c.ordered = true;
    c.label = (char *)"oai-events";
    esp_peer_create_data_channel(R.peer, &c);
  }
  if (s == ESP_PEER_STATE_CONNECT_FAILED) R.baglanamadi = true;
  // Koptu: yalnızca oturum açıkken (kurulurken ara durum olarak gelebiliyor; deneme programı)
  if ((s == ESP_PEER_STATE_DISCONNECTED || s == ESP_PEER_STATE_CONNECT_FAILED) && R.kip == K_ACIK) R.koptu = true;
  if (s == ESP_PEER_STATE_DISCONNECTED || s == ESP_PEER_STATE_CONNECT_FAILED || s == ESP_PEER_STATE_CLOSED) R.medya = false;
  return 0;
}

int onMsg(esp_peer_msg_t *m, void *) {
  if (!m || m->type != ESP_PEER_MSG_TYPE_SDP || !R.teklif || R.teklifVar) return 0;
  size_t n = m->size > 0 ? (size_t)m->size : strlen((const char *)m->data);
  if (n >= TEKLIF_CAP) n = TEKLIF_CAP - 1;
  memcpy(R.teklif, m->data, n);
  R.teklif[n] = 0;
  R.teklifVar = true;
  return 0;
}

int onAudioInfo(esp_peer_audio_stream_info_t *i, void *) {
  if (i) izEkle(IZ_UZAK_SES, (int16_t)i->channel, (i->codec == ESP_PEER_AUDIO_CODEC_OPUS ? 0x80000000u : 0) | (i->sample_rate & 0x7fffffff));
  return 0;
}

int onAudio(esp_peer_audio_frame_t *f, void *) {
  // 2.9.22: oturum açılmadan gelen ses kuyruğa girmez (çalınmıyordu; Opus görevi oturumla kuruluyor)
  if (!f || f->size <= 0 || !R.rbGelen || R.kip != K_ACIK) return 0;
  int64_t simdiUs = esp_timer_get_time();
  uint32_t dtUs = R.sonGelenUs > 0 && simdiUs > R.sonGelenUs ? (uint32_t)(simdiUs - R.sonGelenUs) : 0;
  R.sonGelenUs = simdiUs;
  bool ok = xRingbufferSend(R.rbGelen, f->data, (size_t)f->size, 0) == pdTRUE;
  UBaseType_t gBek = 0;
  vRingbufferGetInfo(R.rbGelen, nullptr, nullptr, nullptr, nullptr, &gBek);
  portENTER_CRITICAL(&mux);
  if (dtUs > R.o.gelenAraEnCokUs) R.o.gelenAraEnCokUs = dtUs;
  if (dtUs > 60000) R.o.gelenGecN++;
  if ((uint32_t)gBek > R.o.enCokGelen) R.o.enCokGelen = (uint32_t)gBek;
  if (ok) { R.o.gelenPaket++; R.o.gelenBayt += (uint32_t)f->size; }
  else R.o.tasGelen++;
  portEXIT_CRITICAL(&mux);
  if (ok && R.cozH) xTaskNotifyGive(R.cozH);
  return 0;
}

int onVideoInfo(esp_peer_video_stream_info_t *, void *) { return 0; }
int onVideo(esp_peer_video_frame_t *, void *) { return 0; }

int onChannelOpen(esp_peer_data_channel_info_t *ch, void *) {
  if (!ch) return 0;
  // Kanalı kart açıyor; sunucu da açarsa ilk açılan "oai-events" kullanılır (olaylar ikisinden de alınır)
  if (!R.kanalAcik && ch->label && !strcmp(ch->label, "oai-events")) {
    R.kanalId = ch->stream_id;
    R.kanalAcik = true;
    izEkle(IZ_KANAL, (int16_t)ch->stream_id);
  } else {
    izEkle(IZ_KANAL_BASKA, (int16_t)ch->stream_id);
  }
  return 0;
}

int onChannelClose(esp_peer_data_channel_info_t *, void *) {
  R.kanalAcik = false;
  R.kanalKapandi = true;
  if (R.kip == K_ACIK) R.koptu = true;
  izEkle(IZ_KANAL_KAPANDI, 0);
  return 0;
}

int onData(esp_peer_data_frame_t *f, void *) {
  if (!f || f->size <= 0 || !R.rbOlay) return 0;
  void *p = nullptr;
  if (xRingbufferSendAcquire(R.rbOlay, &p, (size_t)f->size + 1, 0) != pdTRUE || !p) {
    portENTER_CRITICAL(&mux);
    R.o.tasOlay++;
    portEXIT_CRITICAL(&mux);
    return 0;
  }
  memcpy(p, f->data, (size_t)f->size);
  ((char *)p)[f->size] = 0;                // link'e giden metin sıfırla biter
  xRingbufferSendComplete(R.rbOlay, p);
  return 0;
}

void peerGorevi(void *h) {
  esp_peer_handle_t p = (esp_peer_handle_t)h;
  while (R.peerCalis) {
    esp_peer_main_loop(p);
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  R.peerBitti = true;
  vTaskDeleteWithCaps(nullptr);
}

// ---------------------------------------------------------------- Opus görevleri
// Açılışta bir kez (nova_rtc_kur, yığın PSRAM'de): kodlayıcı, çözücü, tamponlar, DTLS sertifikası. Sonra kendini siler.
void opusKurGorevi(void *) {
  esp_opus_enc_config_t c = ESP_OPUS_ENC_CONFIG_DEFAULT();
  c.sample_rate = MIC_RATE;
  c.channel = 1;
  c.bitrate = RTC_OPUS_BIT_HIZI;
  c.frame_duration = ESP_OPUS_ENC_FRAME_DURATION_20_MS;
  c.application_mode = ESP_OPUS_ENC_APPLICATION_VOIP;
  c.complexity = RTC_OPUS_KARMASIKLIK;
  c.enable_fec = RTC_OPUS_FEC != 0;
  bool ok = esp_opus_enc_open(&c, sizeof(c), &R.enc) == ESP_AUDIO_ERR_OK && R.enc;
  int inSz = 0, outSz = 0;
  if (ok) esp_opus_enc_get_frame_size(R.enc, &inSz, &outSz);
  R.encCikis = outSz > 0 ? outSz : 1500;
  R.etkinBit = RTC_OPUS_BIT_HIZI;
  R.etkinKar = RTC_OPUS_KARMASIKLIK;
  esp_opus_dec_cfg_t d = {};
  d.sample_rate = SPK_RATE;            // hoparlör yolunun hızı: çevirici gerekmez
  d.channel = 1;
  d.frame_duration = ESP_OPUS_DEC_FRAME_DURATION_INVALID;   // paket süresi ne gelirse
  d.self_delimited = false;
  ok = ok && esp_opus_dec_open(&d, sizeof(d), &R.dec) == ESP_AUDIO_ERR_OK && R.dec;
  R.paket = (uint8_t *)heap_caps_malloc((size_t)R.encCikis, MALLOC_CAP_SPIRAM);
  R.pcm = (int16_t *)heap_caps_malloc(SES_N * 2, MALLOC_CAP_SPIRAM);
  ok = ok && R.paket && R.pcm;
  if (ok) esp_peer_pre_generate_cert();          // DTLS sertifikası önceden: ilk bağlanma kısalır
  R.opusDurum = ok ? 1 : -1;
  vTaskDeleteWithCaps(nullptr);
}

// 2.9.34: istenen bit hızı / karmaşıklık farklıysa kodlayıcıyı ayarla (görevin başında, kodlama yokken).
// Karmaşıklığın ayarlayıcısı yok: kodlayıcı kapatılıp yeni ayarla açılır.
void opusAyarUygula() {
  int b = istenenBit, k = istenenKar;
  if (k != R.etkinKar || !R.enc) {
    if (R.enc) esp_opus_enc_close(R.enc);
    R.enc = nullptr;
    esp_opus_enc_config_t c = ESP_OPUS_ENC_CONFIG_DEFAULT();
    c.sample_rate = MIC_RATE;
    c.channel = 1;
    c.bitrate = b;
    c.frame_duration = ESP_OPUS_ENC_FRAME_DURATION_20_MS;
    c.application_mode = ESP_OPUS_ENC_APPLICATION_VOIP;
    c.complexity = k;
    c.enable_fec = RTC_OPUS_FEC != 0;
    if (esp_opus_enc_open(&c, sizeof(c), &R.enc) != ESP_AUDIO_ERR_OK || !R.enc) {
      R.enc = nullptr;
      logLine("[rtc] HATA: Opus kodlayıcı %d kb/sn, karmaşıklık %d ile açılamadı", b / 1000, k);
      return;
    }
    int inSz = 0, outSz = 0;
    esp_opus_enc_get_frame_size(R.enc, &inSz, &outSz);
    if (outSz > R.encCikis) {
      uint8_t *yeni = (uint8_t *)heap_caps_malloc((size_t)outSz, MALLOC_CAP_SPIRAM);
      if (yeni) { heap_caps_free(R.paket); R.paket = yeni; R.encCikis = outSz; }
    }
    R.etkinKar = k;
    R.etkinBit = b;
  } else if (b != R.etkinBit) {
    if (esp_opus_enc_set_bitrate(R.enc, b) == ESP_AUDIO_ERR_OK) R.etkinBit = b;
    else logLine("[rtc] UYARI: Opus bit hızı %d kb/sn yapılamadı", b / 1000);
  }
}

// Oturum boyunca (nova_opus, çekirdek 0): mikrofon -> Opus -> ses izi.
void opusGorevi(void *) {
  opusAyarUygula();
  if (R.enc) esp_opus_enc_reset(R.enc);           // önceki oturumun süzgeç durumları taşınmasın
  uint8_t *paket = R.paket;
  // Sessizlik önbelleği (2.9.21, 2.9.24 düzeltmesi): 32 kb/sn'de 20 ms paket 80 bayt (64'ten büyük); 160 B pay.
  // Art arda RTC_SESSIZ_ONBELLEK sıfır çerçeve kodlandıktan sonra son paket aynen yollanır.
  uint8_t sessiz[160];
  size_t sessizN = 0;
  int sifirArdisik = 0;
  // Mola (2.9.22): aralıksız RTC_OPUS_NEFES_MS çalışınca en az 1 ms bırakılır (çekirdek 0 kilitlenmesin).
  int64_t uyandi = esp_timer_get_time();
  auto nefes = [&]() {
    int64_t t = esp_timer_get_time();
    if (t - uyandi < (int64_t)RTC_OPUS_NEFES_MS * 1000) return;
    vTaskDelay(2);
    uyandi = esp_timer_get_time();
    portENTER_CRITICAL(&mux);
    R.o.nefes++;
    portEXIT_CRITICAL(&mux);
  };
  while (R.opusCalis) {
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(20));
    uyandi = esp_timer_get_time();
    UBaseType_t bekleyen = 0;
    vRingbufferGetInfo(R.rbMik, nullptr, nullptr, nullptr, nullptr, &bekleyen);
    if (bekleyen > R.o.enCokGeride) {
      portENTER_CRITICAL(&mux);
      R.o.enCokGeride = (uint32_t)bekleyen;
      portEXIT_CRITICAL(&mux);
    }
    size_t n = 0;
    // giden: mikrofon -> Opus -> ses izi
    MikParca *m;
    while (R.opusCalis && (m = (MikParca *)xRingbufferReceive(R.rbMik, &n, 0)) != nullptr) {
      if (R.medya && R.peer) {
        const uint8_t *veri = paket;
        size_t boy = 0;
        uint32_t us = 0;
        bool onbellek = m->sifir && sessizN && sifirArdisik >= RTC_SESSIZ_ONBELLEK;
        if (!R.enc) { vRingbufferReturnItem(R.rbMik, m); continue; }   // 2.9.34: kodlayıcı açılamadı
        if (onbellek) {
          veri = sessiz;
          boy = sessizN;
        } else {
          esp_audio_enc_in_frame_t in = {};
          in.buffer = (uint8_t *)m->pcm;
          in.len = MIK_N * 2;
          esp_audio_enc_out_frame_t out = {};
          out.buffer = paket;
          out.len = (uint32_t)R.encCikis;
          int64_t a = esp_timer_get_time();
          esp_audio_err_t e = esp_opus_enc_process(R.enc, &in, &out);
          us = (uint32_t)(esp_timer_get_time() - a);
          if (e == ESP_AUDIO_ERR_OK) boy = out.encoded_bytes;
          if (m->sifir) {
            if (++sifirArdisik >= RTC_SESSIZ_ONBELLEK && boy && boy <= sizeof(sessiz)) {
              memcpy(sessiz, paket, boy);
              sessizN = boy;
            }
          } else {
            sifirArdisik = 0;
          }
        }
        int g = -1;
        if (boy > 0) {
          xSemaphoreTake(R.kilit, portMAX_DELAY);
          if (R.peer && R.medya) {
            esp_peer_audio_frame_t f = {};
            f.pts = m->pts;
            f.data = (uint8_t *)veri;
            f.size = (int)boy;
            g = esp_peer_send_audio(R.peer, &f);
          }
          xSemaphoreGive(R.kilit);
        }
        uint32_t gidisMs = simdi() - m->konduMs;
        portENTER_CRITICAL(&mux);
        if (onbellek) {
          R.o.onbellekN++;
        } else {
          R.o.kodN++;
          R.o.kodUs += us;
          if (us > R.o.kodEnCokUs) R.o.kodEnCokUs = us;
          if (m->sifir) { R.o.sifirN++; R.o.sifirUs += us; }
        }
        if (g == 0) {
          R.o.gidenPaket++;
          R.o.gidenBayt += (uint32_t)boy;
          R.o.gidisSumMs += gidisMs;
          R.o.gidisN++;
          if (gidisMs > R.o.gidisEnCokMs) R.o.gidisEnCokMs = gidisMs;
          if (m->sifir) R.o.gidenSessiz++;
          else R.o.gidenSesli++;
        } else {
          R.o.gonderHata++;
        }
        portEXIT_CRITICAL(&mux);
      }
      vRingbufferReturnItem(R.rbMik, m);
      nefes();
    }
  }
  R.yiginBos = (uint32_t)uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t);
  R.opusBitti = true;
  vTaskDeleteWithCaps(nullptr);
}

// Oturum boyunca (nova_opus_dec, çekirdek 1): ses izi -> Opus çözücü -> link (SES).
// Kodlamadan ayrı görevde çalışır: gelen ses mikrofon kodlamasını hiç beklemez (2.9.24).
void opusCozGorevi(void *) {
  esp_opus_dec_reset(R.dec);
  int16_t *pcm = R.pcm;
  int64_t uyandi = esp_timer_get_time();
  while (R.opusCalis) {
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(20));
    uyandi = esp_timer_get_time();
    size_t n = 0;
    uint8_t *p;
    while (R.opusCalis && (p = (uint8_t *)xRingbufferReceive(R.rbGelen, &n, 0)) != nullptr) {
      esp_audio_dec_in_raw_t raw = {};
      raw.buffer = p;
      raw.len = (uint32_t)n;
      esp_audio_dec_out_frame_t fr = {};
      fr.buffer = (uint8_t *)pcm;
      fr.len = SES_N * 2;
      esp_audio_dec_info_t info = {};
      int64_t a = esp_timer_get_time();
      esp_audio_err_t e = esp_opus_dec_decode(R.dec, &raw, &fr, &info);
      uint32_t us = (uint32_t)(esp_timer_get_time() - a);
      vRingbufferReturnItem(R.rbGelen, p);
      bool iyi = e == ESP_AUDIO_ERR_OK && fr.decoded_size > 0;
      bool tasti = false;
      if (iyi && !R.ilkCozYazildi) {
        R.ilkCozYazildi = true;
        uint32_t ms = (uint32_t)(fr.decoded_size * 1000 / (2 * SPK_RATE));
        izEkle(IZ_COZULEN, (int16_t)(info.channel ? info.channel : 1), ((ms & 0xffffu) << 16) | ((uint32_t)fr.decoded_size & 0xffffu));
      }
      if (iyi && R.kip == K_ACIK) tasti = xRingbufferSend(R.rbSes, pcm, fr.decoded_size, 0) != pdTRUE;
      portENTER_CRITICAL(&mux);
      if (iyi) {
        R.o.cozN++;
        R.o.cozUs += us;
        if (us > R.o.cozEnCokUs) R.o.cozEnCokUs = us;
      } else {
        R.o.cozHata++;
      }
      if (tasti) R.o.tasSes++;
      portEXIT_CRITICAL(&mux);
      int64_t t = esp_timer_get_time();
      if (t - uyandi >= (int64_t)RTC_OPUS_NEFES_MS * 1000) { vTaskDelay(1); uyandi = esp_timer_get_time(); }
    }
  }
  R.cozBitti = true;
  vTaskDeleteWithCaps(nullptr);
}

// Oturumun Opus görevlerini kurar (ağ görevi, al()): kodlama çekirdek 0'da, çözme çekirdek 1'de (yer varsa ikisi de iç RAM).
bool opusBaslat() {
  size_t bos = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  size_t blok = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  bool buyuk = istenenKar > 1;          // 2.9.34: yüksek karmaşıklık daha çok yığın ister (ölçülmedi): PSRAM'de 64 KB
  bool ic = !buyuk && bos >= RTC_OPUS_IC_YIGIN + RTC_OPUS_IC_PAY && blok >= RTC_OPUS_IC_YIGIN + 1024;
  R.opusCalis = true;
  R.opusBitti = false;
  R.cozBitti = false;
  TaskHandle_t h = nullptr, ch = nullptr;
  bool kuruldu = false;
  if (ic)
    kuruldu = xTaskCreatePinnedToCoreWithCaps(opusGorevi, "nova_opus", RTC_OPUS_IC_YIGIN, nullptr, RTC_OPUS_ONCELIK, &h,
                                              RTC_OPUS_CEKIRDEK, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) == pdPASS;
  R.opusIc = kuruldu;
  if (!kuruldu)
    kuruldu = xTaskCreatePinnedToCoreWithCaps(opusGorevi, "nova_opus", buyuk ? OPUS_YIGIN_BUYUK : OPUS_YIGIN, nullptr, RTC_OPUS_ONCELIK, &h,
                                              RTC_OPUS_CEKIRDEK, MALLOC_CAP_SPIRAM) == pdPASS;
  R.cozIc = false;
  if (kuruldu) {
    R.opusH = h;
    size_t bosCoz = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    size_t blokCoz = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    bool cozIc = bosCoz >= RTC_OPUS_COZ_IC_YIGIN + RTC_OPUS_IC_PAY && blokCoz >= RTC_OPUS_COZ_IC_YIGIN + 1024;
    bool cozOk = false;
    if (cozIc)
      cozOk = xTaskCreatePinnedToCoreWithCaps(opusCozGorevi, "nova_opus_dec", RTC_OPUS_COZ_IC_YIGIN, nullptr, RTC_OPUS_COZ_ONCELIK, &ch,
                                              RTC_OPUS_COZ_CEKIRDEK, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) == pdPASS;
    R.cozIc = cozOk;
    if (!cozOk)
      cozOk = xTaskCreatePinnedToCoreWithCaps(opusCozGorevi, "nova_opus_dec", RTC_OPUS_COZ_YIGIN, nullptr, RTC_OPUS_COZ_ONCELIK, &ch,
                                              RTC_OPUS_COZ_CEKIRDEK, MALLOC_CAP_SPIRAM) == pdPASS;
    if (!cozOk) {
      R.opusCalis = false;
      xTaskNotifyGive(R.opusH);
      for (int i = 0; i < 100 && !R.opusBitti; i++) vTaskDelay(pdMS_TO_TICKS(10));
      R.opusH = nullptr;
      R.cozBitti = true;
      kuruldu = false;
    } else {
      R.cozH = ch;
    }
  } else {
    R.cozBitti = true;
  }
  if (!kuruldu) {
    R.opusCalis = false;
    R.opusBitti = true;
    R.cozBitti = true;
    snprintf(R.hata, sizeof(R.hata), "webrtc: Opus görevleri kurulamadı (bellek)");
    logLine("[rtc] HATA: Opus görevleri kurulamadı (iç RAM boş %u KB, PSRAM'de de yer yok)", (unsigned)(bos / 1024));
    return false;
  }
  logLine("[rtc] Opus görevi (%d kb/sn, karmaşıklık %d): yığın %s (%u KB, çekirdek %d) + çözme %s (%u KB, çekirdek %d); iç RAM boş %u -> %u KB",
          istenenBit / 1000, istenenKar, R.opusIc ? "iç RAM'de" : "PSRAM'de",
          (unsigned)((R.opusIc ? RTC_OPUS_IC_YIGIN : (buyuk ? OPUS_YIGIN_BUYUK : OPUS_YIGIN)) / 1024), RTC_OPUS_CEKIRDEK,
          R.cozIc ? "iç RAM'de" : "PSRAM'de",
          (unsigned)((R.cozIc ? RTC_OPUS_COZ_IC_YIGIN : RTC_OPUS_COZ_YIGIN) / 1024), RTC_OPUS_COZ_CEKIRDEK,
          (unsigned)(bos / 1024), (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
  return true;
}

// Oturumun Opus görevlerini durdurur (ağ görevi). esp_peer kapatıldıktan sonra çağrılır: uyandıran geri çağrı kalmaz.
void opusDurdur() {
  if (!R.opusH && !R.cozH) return;
  R.opusCalis = false;
  if (R.opusH) xTaskNotifyGive(R.opusH);
  if (R.cozH) xTaskNotifyGive(R.cozH);
  for (int i = 0; i < 100 && (!R.opusBitti || !R.cozBitti); i++) vTaskDelay(pdMS_TO_TICKS(10));
  if (!R.opusBitti || !R.cozBitti) logLine("[rtc] UYARI: Opus görevleri 1 sn'de durmadı; bırakıldı");
  else if (R.yiginBos) logLine("[rtc] Opus kodlama (%d kb/sn, karmaşıklık %d): yığında en az %u B boş kaldı", R.etkinBit / 1000,
                               R.etkinKar, (unsigned)R.yiginBos);
  R.opusH = nullptr;
  R.cozH = nullptr;
}

// ---------------------------------------------------------------- ağ görevinin yardımcıları
void bosalt(RingbufHandle_t rb) {
  if (!rb) return;
  size_t n;
  void *p;
  while ((p = xRingbufferReceive(rb, &n, 0)) != nullptr) vRingbufferReturnItem(rb, p);
}

void tutulaniBirak() {
  if (!R.tutulan) return;
  if (R.ogeRb) vRingbufferReturnItem(R.ogeRb, R.oge);
  else R.bekleyenN = 0;
  R.tutulan = 0;
  R.oge = nullptr;
  R.ogeRb = nullptr;
  R.gelenP = nullptr;
  R.gelenN = 0;
}

void peerKapat() {
  if (!R.peer) return;
  R.medya = false;
  R.peerCalis = false;
  for (int i = 0; i < 300 && !R.peerBitti; i++) vTaskDelay(pdMS_TO_TICKS(10));
  xSemaphoreTake(R.kilit, portMAX_DELAY);
  esp_peer_handle_t p = R.peer;
  R.peer = nullptr;
  xSemaphoreGive(R.kilit);
  if (!R.peerBitti) {
    // Görev esp_peer'in içinde takıldı: kapatmak çökertebilir. Bellek (PSRAM) bu açılışta geri alınmaz.
    logLine("[rtc] UYARI: WebRTC görevi 3 sn'de durmadı; bağlantı kapatılmadan bırakıldı");
    return;
  }
  esp_peer_disconnect(p);
  esp_peer_close(p);
}

void durumYaz(const char *bas) {
  Olcum o;
  portENTER_CRITICAL(&mux);
  o = R.o;
  portEXIT_CRITICAL(&mux);
  uint32_t yigin = R.opusH && !R.opusBitti ? (uint32_t)uxTaskGetStackHighWaterMark(R.opusH) : 0;
  uint32_t cozYigin = R.cozH && !R.cozBitti ? (uint32_t)uxTaskGetStackHighWaterMark(R.cozH) : 0;
  // işlemci payı: kodlama (ç0) ve çözme (ç1) ayrı ölçülür (2.9.24)
  uint32_t simd = simdi(), ara = simd - R.oncekiAt;
  float kodPay = ara ? (float)(o.kodUs - R.oncekiKodUs) / 10.0f / (float)ara : 0.0f;
  float cozPay = ara ? (float)(o.cozUs - R.oncekiCozUs) / 10.0f / (float)ara : 0.0f;
  R.oncekiKodUs = o.kodUs;
  R.oncekiCozUs = o.cozUs;
  R.oncekiAt = simd;
  logLine("[rtc] %s: giden %u paket (%u KB, gönderilemeyen %u) | gelen ses %u paket (%u KB) | olay %u (%u KB, en büyük %u B, gidemeyen %u) | taşan: mikrofon %u, gelen paket %u, çözülmüş ses %u, olay %u",
          bas, (unsigned)o.gidenPaket, (unsigned)(o.gidenBayt / 1024), (unsigned)o.gonderHata, (unsigned)o.gelenPaket,
          (unsigned)(o.gelenBayt / 1024), (unsigned)o.olay, (unsigned)(o.olayBayt / 1024), (unsigned)o.enBuyukOlay,
          (unsigned)o.kanalHata, (unsigned)o.tasMik, (unsigned)o.tasGelen, (unsigned)o.tasSes, (unsigned)o.tasOlay);
  uint32_t kodSes = o.kodN > o.sifirN ? o.kodN - o.sifirN : 0;
  uint64_t kodSesUs = o.kodUs > o.sifirUs ? o.kodUs - o.sifirUs : 0;
  uint32_t ayirma, icDusen;
  peerBellekSayac(&ayirma, &icDusen);
  logLine("[rtc] %s: Opus kodlama (20 ms'lik çerçeve) sesli ort. %.1f ms, sessiz ort. %.1f ms, en çok %.1f ms (%u kodlandı, %u sessiz önbellekten) | çözme ort. %.2f ms, en çok %.1f ms (%u paket, hata %u) | işlemci payı son %u sn'de kod %%%.0f (ç%d), çöz %%%.0f (ç%d), mola %u, kuyrukta en çok %u çerçeve | Opus yığını (%s) en az %u B boş, çöz %u B (%s) | iç RAM boş %u KB | esp_peer PSRAM'den %u ayırma (iç RAM'e düşen %u)",
          bas, kodSes ? (float)kodSesUs / 1000.0f / kodSes : 0.0f, o.sifirN ? (float)o.sifirUs / 1000.0f / o.sifirN : 0.0f,
          o.kodEnCokUs / 1000.0f, (unsigned)o.kodN, (unsigned)o.onbellekN, o.cozN ? (float)o.cozUs / 1000.0f / o.cozN : 0.0f,
          o.cozEnCokUs / 1000.0f, (unsigned)o.cozN, (unsigned)o.cozHata, (unsigned)((ara + 500) / 1000), kodPay, RTC_OPUS_CEKIRDEK,
          cozPay, RTC_OPUS_COZ_CEKIRDEK, (unsigned)o.nefes, (unsigned)o.enCokGeride, R.opusIc ? "iç RAM" : "PSRAM",
          (unsigned)yigin, (unsigned)cozYigin, R.cozIc ? "iç RAM" : "PSRAM",
          (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024), (unsigned)ayirma, (unsigned)icDusen);
  logLine("[rtc] %s akış: gelen paket aralığı en çok %.0f ms (>60 ms: %u, bekleyen en çok %u) | giden gecikme ort. %.1f ms, en çok %u ms (sesli %u, sessiz %u)",
          bas, o.gelenAraEnCokUs / 1000.0f, (unsigned)o.gelenGecN, (unsigned)o.enCokGelen,
          o.gidisN ? (float)o.gidisSumMs / (float)o.gidisN : 0.0f, (unsigned)o.gidisEnCokMs,
          (unsigned)o.gidenSesli, (unsigned)o.gidenSessiz);
}

void kapatIc() {
  tutulaniBirak();
  peerKapat();
  izBas();
  if (R.basladi) durumYaz("oturum özeti");
  opusDurdur();
  R.basladi = false;
  bosalt(R.rbMik);
  bosalt(R.rbGelen);
  bosalt(R.rbSes);
  bosalt(R.rbOlay);
  R.bekleyenN = 0;
  R.kip = K_KAPALI;
}

// POST /v1/live/sessions (deneme programındaki gibi). Cevap R.cevap'a; HTTP durumu döner (-1: gidemedi).
int postAt(const char *govde, size_t len, size_t *alinan) {
  esp_http_client_config_t c = {};
  c.url = R.url;
  c.method = HTTP_METHOD_POST;
  c.timeout_ms = 15000;
  c.crt_bundle_attach = esp_crt_bundle_attach;
  c.buffer_size = 4096;
  c.buffer_size_tx = 2048;
  *alinan = 0;
  R.cevap[0] = 0;
  esp_http_client_handle_t h = esp_http_client_init(&c);
  if (!h) return -1;
  esp_http_client_set_header(h, "Authorization", R.yetki);
  esp_http_client_set_header(h, "Content-Type", "application/json");
  int kod = -1;
  if (esp_http_client_open(h, (int)len) == ESP_OK) {
    size_t w = 0;
    while (w < len) {
      int r = esp_http_client_write(h, govde + w, (int)(len - w));
      if (r <= 0) break;
      w += (size_t)r;
    }
    if (w == len && esp_http_client_fetch_headers(h) >= 0) {
      kod = esp_http_client_get_status_code(h);
      for (;;) {
        int r = esp_http_client_read(h, R.cevap + *alinan, (int)(CEVAP_CAP - 1 - *alinan));
        if (r <= 0) break;
        *alinan += (size_t)r;
        if (*alinan >= CEVAP_CAP - 1) break;
      }
    }
  }
  R.cevap[*alinan] = 0;
  esp_http_client_close(h);
  esp_http_client_cleanup(h);
  return kod;
}

// İlk olay (session.start): POST, cevaptaki SDP esp_peer'e
bool kurulumGonder(const char *tx, size_t len) {
  size_t cap = len + strlen(R.teklif) + 1024;
  char *g = (char *)heap_caps_malloc(cap, MALLOC_CAP_SPIRAM);
  size_t gl = g ? rtcgovde::govdeYaz(tx, len, R.teklif, g, cap) : 0;
  if (!gl) {
    if (g) heap_caps_free(g);
    snprintf(R.hata, sizeof(R.hata), "webrtc: kurulum POST gövdesine çevrilemedi (%u B)", (unsigned)len);
    R.kip = K_BITTI;
    return false;
  }
  R.kip = K_POST;
  R.postAt = simdi();
  size_t alinan = 0;
  int kod = postAt(g, gl, &alinan);
  heap_caps_free(g);
  unsigned sure = (unsigned)gecen(R.postAt);
  R.http = kod;
  if (kod == 200 || kod == 201) {
    JsonDocument filtre(psJsonAlloc());
    filtre["transport"]["sdp"] = true;
    filtre["session"]["id"] = true;
    JsonDocument d(psJsonAlloc());
    DeserializationError err = deserializeJson(d, R.cevap, alinan, DeserializationOption::Filter(filtre));
    const char *sdp = err ? nullptr : d["transport"]["sdp"].as<const char *>();
    const char *id = d["session"]["id"] | "";
    strncpy(R.oturumId, id, sizeof(R.oturumId) - 1);
    R.oturumId[sizeof(R.oturumId) - 1] = 0;
    if (!sdp || !*sdp) {
      snprintf(R.govde, sizeof(R.govde), "%.390s", R.cevap);
      snprintf(R.hata, sizeof(R.hata), "webrtc: POST cevabında transport.sdp yok (HTTP %d, %u B%s)", kod, (unsigned)alinan,
               alinan >= CEVAP_CAP - 1 ? ", kesildi" : "");
      R.kip = K_BITTI;
      return false;
    }
    char oz[480];
    int aday = rtcgovde::sdpOzet(sdp, oz, sizeof(oz));
    logLine("[rtc] %5u ms: POST /v1/live/sessions -> HTTP %d (%u ms, cevap %u B), oturum %s", (unsigned)gecen(R.t0), kod, sure,
            (unsigned)alinan, R.oturumId[0] ? R.oturumId : "?");
    logLine("[rtc] SDP cevabı (%d sunucu adayı): %s", aday, oz);
    esp_peer_msg_t m = {};
    m.type = ESP_PEER_MSG_TYPE_SDP;
    m.data = (uint8_t *)sdp;
    m.size = (int)strlen(sdp);
    esp_peer_send_msg(R.peer, &m);
    R.kip = K_BAGLANIYOR;
    R.cevapAt = simdi();
    return true;
  }
  snprintf(R.govde, sizeof(R.govde), "%.390s", R.cevap);
  logLine("[rtc] POST /v1/live/sessions -> HTTP %d (%u ms)", kod, sure);
  if (kod == 400 || kod == 401 || kod == 403 || kod == 404 || kod == 422 || kod == 429) {
    // Ayar ya da anahtar reddi: link bunu WebSocket'teki gibi bir "error" olayı olarak alır (ayar merdiveni)
    if (R.cevap[0]) logLine("[rtc] sunucunun yanıtı: %.380s", R.cevap);
    R.bekleyenN = rtcgovde::hataOlayi(kod, R.cevap, R.bekleyen, HATA_CAP);
    R.kip = K_RED;
    if (R.bekleyenN) return true;
    snprintf(R.hata, sizeof(R.hata), "webrtc: POST reddedildi (HTTP %d)", kod);
    return false;
  }
  if (kod < 0) snprintf(R.hata, sizeof(R.hata), "webrtc: POST /v1/live/sessions gönderilemedi (ağ ya da TLS)");
  else snprintf(R.hata, sizeof(R.hata), "webrtc: POST /v1/live/sessions -> HTTP %d", kod);
  R.kip = K_BITTI;
  return false;
}

}  // namespace

// ---------------------------------------------------------------- TasimaRtc
bool TasimaRtc::basla(Tasima *ws) {
  ws_ = ws;
  R.kilit = xSemaphoreCreateMutex();
  R.rbOlay = xRingbufferCreateWithCaps(RB_OLAY, RINGBUF_TYPE_NOSPLIT, MALLOC_CAP_SPIRAM);
  R.rbGelen = xRingbufferCreateWithCaps(RB_GELEN, RINGBUF_TYPE_NOSPLIT, MALLOC_CAP_SPIRAM);
  R.rbSes = xRingbufferCreateWithCaps(RB_SES, RINGBUF_TYPE_NOSPLIT, MALLOC_CAP_SPIRAM);
  R.rbMik = xRingbufferCreateWithCaps(RB_MIK, RINGBUF_TYPE_NOSPLIT, MALLOC_CAP_SPIRAM);
  R.teklif = (char *)heap_caps_malloc(TEKLIF_CAP, MALLOC_CAP_SPIRAM);
  R.cevap = (char *)heap_caps_malloc(CEVAP_CAP, MALLOC_CAP_SPIRAM);
  R.bekleyen = (char *)heap_caps_malloc(HATA_CAP, MALLOC_CAP_SPIRAM);
  bool ok = ws_ && R.kilit && R.rbOlay && R.rbGelen && R.rbSes && R.rbMik && R.teklif && R.cevap && R.bekleyen &&
            xTaskCreatePinnedToCoreWithCaps(opusKurGorevi, "nova_rtc_kur", OPUS_YIGIN, nullptr, RTC_OPUS_ONCELIK, nullptr,
                                            RTC_OPUS_CEKIRDEK, MALLOC_CAP_SPIRAM) == pdPASS;
  if (!ok) {
    logLine("[rtc] UYARI: WebRTC hazırlanamadı (bellek); bu açılışta WebSocket'le konuşulacak");
    return false;
  }
  logLine("[rtc] WebRTC derlemesi: konuşma WebRTC'den (Opus %d kb/sn, karmaşıklık %d, çekirdek %d)",
          RTC_OPUS_BIT_HIZI / 1000, RTC_OPUS_KARMASIKLIK, RTC_OPUS_CEKIRDEK);
  return true;
}

bool TasimaRtc::baglan(const char *host, uint16_t port, const char *yol, const char *basliklar, uint32_t sureMs) {
  R.hata[0] = R.sebep[0] = R.govde[0] = 0;
  R.http = 0;
  R.bagHata = false;
  uint32_t n = simdi();
  if (R.kip != K_KAPALI || R.peer) kapatIc();

  for (int i = 0; i < 1000 && R.opusDurum == 0; i++) vTaskDelay(pdMS_TO_TICKS(10));   // açılışta sertifika üretiliyor olabilir
  if (R.opusDurum <= 0) {
    snprintf(R.hata, sizeof(R.hata), "webrtc: Opus ve DTLS sertifikası hazır değil");
    return false;
  }
  if (!rtcgovde::yetkiAl(basliklar, R.yetki, sizeof(R.yetki))) {
    snprintf(R.hata, sizeof(R.hata), "webrtc: anahtar başlığı yok");
    return false;
  }
  if (port == 443) snprintf(R.url, sizeof(R.url), "https://%s%s", host, yol);
  else snprintf(R.url, sizeof(R.url), "https://%s:%u%s", host, (unsigned)port, yol);

  bosalt(R.rbMik);
  bosalt(R.rbGelen);
  bosalt(R.rbSes);
  bosalt(R.rbOlay);
  portENTER_CRITICAL(&mux);
  memset(&R.o, 0, sizeof(R.o));
  R.izO = R.izY;
  portEXIT_CRITICAL(&mux);
  R.sayac = TasimaSayac();
  R.teklifVar = false;
  R.medya = false;
  R.kanalAcik = false;
  R.kanalKapandi = false;
  R.baglanamadi = false;
  R.koptu = false;
  R.basladi = false;
  R.oturumId[0] = 0;
  R.t0 = n;
  R.pts = 0;
  R.sonGelenUs = 0;
  R.ilkCozYazildi = false;

  esp_peer_default_cfg_t ek = {};
  ek.agent_recv_timeout = 500;
  ek.ice_use_lite_mode = true;               // Espressif'in OpenAI örneğindeki gibi (sunucu ice-lite)
  ek.rtp_cfg.send_pool_size = 64 * 1024;     // yeniden gönderim için giden RTP geçmişi; varsayılan 400 KB, ses için ~20 sn yeter
  esp_peer_cfg_t c = {};
  c.role = ESP_PEER_ROLE_CONTROLLING;
  c.audio_info.codec = ESP_PEER_AUDIO_CODEC_OPUS;
  c.audio_info.sample_rate = MIC_RATE;
  c.audio_info.channel = 1;
  c.audio_dir = ESP_PEER_MEDIA_DIR_SEND_RECV;
  c.enable_data_channel = true;
  c.manual_ch_create = true;
  c.extra_cfg = &ek;
  c.extra_size = sizeof(ek);
  c.on_state = onState;
  c.on_msg = onMsg;
  c.on_video_info = onVideoInfo;
  c.on_audio_info = onAudioInfo;
  c.on_audio_data = onAudio;
  c.on_video_data = onVideo;
  c.on_channel_open = onChannelOpen;
  c.on_data = onData;
  c.on_channel_close = onChannelClose;
  esp_peer_handle_t p = nullptr;
  if (esp_peer_open(&c, esp_peer_get_default_impl(), &p) != ESP_PEER_ERR_NONE || !p) {
    snprintf(R.hata, sizeof(R.hata), "webrtc: esp_peer açılamadı");
    return false;
  }
  xSemaphoreTake(R.kilit, portMAX_DELAY);
  R.peer = p;
  xSemaphoreGive(R.kilit);
  R.peerCalis = true;
  R.peerBitti = false;
  if (xTaskCreatePinnedToCoreWithCaps(peerGorevi, "nova_peer", PEER_YIGIN, p, 18, nullptr, 0, MALLOC_CAP_SPIRAM) != pdPASS) {
    R.peerBitti = true;
    peerKapat();
    snprintf(R.hata, sizeof(R.hata), "webrtc: görev kurulamadı");
    return false;
  }
  R.kip = K_TEKLIF;                          // teklif gelene kadar da "açık" sayılır (kapatılabilsin)
  esp_peer_new_connection(p);
  uint32_t sinir = sureMs < 10000 ? sureMs : 10000;
  while (!R.teklifVar && gecen(n) < sinir) vTaskDelay(pdMS_TO_TICKS(10));
  izBas();
  if (!R.teklifVar) {
    snprintf(R.hata, sizeof(R.hata), "webrtc: SDP teklifi %u ms'de hazırlanmadı", (unsigned)sinir);
    kapatIc();
    return false;
  }
  R.teklifAt = simdi();
  {                                          // Opus tercihleri (mono, 24 kHz çalma); olmazsa teklif olduğu gibi
    char *d = (char *)heap_caps_malloc(TEKLIF_CAP, MALLOC_CAP_SPIRAM);
    if (d && rtcgovde::teklifDuzelt(R.teklif, d, TEKLIF_CAP)) memcpy(R.teklif, d, strlen(d) + 1);
    if (d) heap_caps_free(d);
  }
  char oz[480];
  int aday = rtcgovde::sdpOzet(R.teklif, oz, sizeof(oz));
  logLine("[rtc] %5u ms: SDP teklifi hazır (%u B, %d aday): %s", (unsigned)gecen(n), (unsigned)strlen(R.teklif), aday, oz);
  return true;
}

bool TasimaRtc::acik() const {
  Kip k = R.kip;
  return k == K_TEKLIF || k == K_POST || k == K_BAGLANIYOR || k == K_ACIK;
}

void TasimaRtc::kapat() {
  kapatIc();
}

bool TasimaRtc::olayGonder(size_t uzunluk) {
  const char *tx = ws_->txTampon();
  if (R.kip == K_TEKLIF) return kurulumGonder(tx, uzunluk);
  if (R.kip != K_ACIK || !R.kanalAcik || !R.peer) return false;
  esp_peer_data_frame_t f = {};
  f.type = ESP_PEER_DATA_CHANNEL_STRING;
  f.stream_id = R.kanalId;
  f.data = (uint8_t *)tx;
  f.size = (int)uzunluk;
  bool ok = esp_peer_send_data(R.peer, &f) == ESP_PEER_ERR_NONE;
  if (ok) {
    portENTER_CRITICAL(&mux);
    R.o.olayGidenBayt += (uint32_t)uzunluk;
    portEXIT_CRITICAL(&mux);
  }
  if (!ok) {
    portENTER_CRITICAL(&mux);
    R.o.kanalHata++;
    portEXIT_CRITICAL(&mux);
    logLine("[rtc] UYARI: olay veri kanalına gönderilemedi (%u B): %.*s", (unsigned)uzunluk, (int)(uzunluk < 60 ? uzunluk : 60), tx);
  }
  return ok;
}

bool TasimaRtc::sesGonder(const int16_t *pcm, size_t ornek) {
  if (R.kip != K_ACIK) return true;          // oturum açılmadan gelen ses atılır (bağlantı kopmuş sayılmaz)
  for (size_t i = 0; i + MIK_N <= ornek; i += MIK_N) {
    uint32_t pts = R.pts;
    R.pts += 20;                             // çerçeve düşse de saat ilerler (sunucu kayıp paket görür)
    void *p = nullptr;
    if (xRingbufferSendAcquire(R.rbMik, &p, sizeof(MikParca), 0) != pdTRUE || !p) {
      portENTER_CRITICAL(&mux);
      R.o.tasMik++;
      portEXIT_CRITICAL(&mux);
      continue;
    }
    MikParca *m = (MikParca *)p;
    m->pts = pts;
    m->konduMs = simdi();
    memcpy(m->pcm, pcm + i, MIK_N * 2);
    bool sifir = true;
    for (int j = 0; j < MIK_N; j++)
      if (m->pcm[j]) { sifir = false; break; }
    m->sifir = sifir;
    xRingbufferSendComplete(R.rbMik, p);
  }
  if (R.opusH) xTaskNotifyGive(R.opusH);
  return true;
}

int TasimaRtc::al() {
  if (R.tutulan) return R.tutulan;
  izBas();
  if (R.kip == K_RED) {
    if (!R.bekleyenN) return KAPANDI;
    R.gelenP = (const uint8_t *)R.bekleyen;
    R.gelenN = R.bekleyenN;
    R.ogeRb = nullptr;
    R.tutulan = OLAY;
    return OLAY;
  }
  if (R.kip != K_BAGLANIYOR && R.kip != K_ACIK) return KAPANDI;
  if (R.kip == K_ACIK && !R.opusH && (micEchoActive() || gecen(R.acikAt) >= OPUS_BEKLE_MS) && !opusBaslat()) {
    snprintf(R.sebep, sizeof(R.sebep), "%.110s", R.hata);
    R.kip = K_BITTI;
    return KAPANDI;
  }
  if (R.kip == K_ACIK && gecen(R.durumAt) >= RTC_DURUM_MS) {
    R.durumAt = simdi();
    durumYaz("durum");
  }
  size_t n = 0;
  void *p = xRingbufferReceive(R.rbOlay, &n, 0);
  if (p) {
    R.oge = p;
    R.ogeRb = R.rbOlay;
    R.gelenP = (const uint8_t *)p;
    R.gelenN = n ? n - 1 : 0;
    R.tutulan = OLAY;
    R.sayac.alinanMesaj++;
    R.sayac.alinanBayt += (uint32_t)R.gelenN;
    if (R.gelenN > R.sayac.enBuyukMesaj) R.sayac.enBuyukMesaj = R.gelenN;
    portENTER_CRITICAL(&mux);
    R.o.olay++;
    R.o.olayBayt += (uint32_t)R.gelenN;
    if (R.gelenN > R.o.enBuyukOlay) R.o.enBuyukOlay = (uint32_t)R.gelenN;
    portEXIT_CRITICAL(&mux);
    if (R.kip == K_BAGLANIYOR && rtcgovde::turMu((const char *)p, R.gelenN, "session.started")) {
      R.kip = K_ACIK;
      R.basladi = true;
      R.durumAt = R.acikAt = R.oncekiAt = simdi();
      R.oncekiKodUs = R.oncekiCozUs = 0;
      logLine("[rtc] %5u ms: oturum hazır (teklif %u ms, POST %u ms, ICE + DTLS + veri kanalı + session.started %u ms; iç RAM boş %u KB)",
              (unsigned)gecen(R.t0), (unsigned)(R.teklifAt - R.t0), (unsigned)(R.cevapAt - R.postAt),
              (unsigned)gecen(R.cevapAt), (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
    }
    return OLAY;
  }
  if (R.kip == K_ACIK) {
    p = xRingbufferReceive(R.rbSes, &n, 0);
    if (p) {
      R.oge = p;
      R.ogeRb = R.rbSes;
      R.gelenP = (const uint8_t *)p;
      R.gelenN = n & ~(size_t)1;
      R.tutulan = SES;
      R.sayac.alinanBayt += (uint32_t)n;
      return SES;
    }
    if (R.koptu) {
      snprintf(R.sebep, sizeof(R.sebep), "webrtc bağlantısı koptu (%s)", R.kanalKapandi ? "veri kanalı kapandı" : "ICE");
      snprintf(R.hata, sizeof(R.hata), "webrtc: koptu");
      R.kip = K_BITTI;
      return KAPANDI;
    }
    return YOK;
  }
  // K_BAGLANIYOR: kurulamadıysa bağlantı hatası (ayar reddi değil; link merdiveni inmez, yeniden dener)
  const char *neden = nullptr;
  char b[80];
  if (R.baglanamadi) neden = "ICE/DTLS kurulamadı (BAĞLANAMADI)";
  else if (gecen(R.cevapAt) > RTC_KURULUM_MS) {
    snprintf(b, sizeof(b), "%s (%u ms)", !R.medya ? "ICE + DTLS kurulmadı" : !R.kanalAcik ? "veri kanalı açılmadı" : "session.started gelmedi",
             (unsigned)RTC_KURULUM_MS);
    neden = b;
  }
  if (!neden) return YOK;
  snprintf(R.hata, sizeof(R.hata), "webrtc: %s", neden);
  snprintf(R.sebep, sizeof(R.sebep), "%.110s", R.hata);
  R.bagHata = true;
  R.kip = K_BITTI;
  return KAPANDI;
}

const uint8_t *TasimaRtc::gelen() { return R.gelenP; }
size_t TasimaRtc::gelenUzunluk() const { return R.gelenN; }
size_t TasimaRtc::gelenKap() const { return RB_OLAY / 2; }
void TasimaRtc::birak() { tutulaniBirak(); }

TasimaSayac TasimaRtc::sayac() const {
  TasimaSayac s = R.sayac;
  portENTER_CRITICAL(&mux);
  s.agGiden = R.o.gidenBayt + R.o.olayGidenBayt;
  s.agGelen = R.o.gelenBayt + R.o.olayBayt;
  s.kodUs = R.o.kodUs;
  s.kodMs = R.o.kodN * 20;
  portEXIT_CRITICAL(&mux);
  return s;
}

void rtcOpusAyarla(int bitHizi, int karmasiklik) {
  if (bitHizi >= 6000 && bitHizi <= 64000) istenenBit = bitHizi;
  if (karmasiklik >= 0 && karmasiklik <= 10) istenenKar = karmasiklik;
}
int rtcOpusBit() { return istenenBit; }
int rtcOpusKar() { return istenenKar; }
const char *TasimaRtc::kapanisSebebi() const { return R.sebep; }
const char *TasimaRtc::hata() const { return R.hata; }
int TasimaRtc::httpDurum() const { return R.http; }
const char *TasimaRtc::httpGovde() const { return R.govde; }
bool TasimaRtc::baglantiHatasi() const { return R.bagHata; }
int TasimaRtc::onTamponMs() const { return RTC_PREBUF_MS; }

#endif  // NOVA_RTC
