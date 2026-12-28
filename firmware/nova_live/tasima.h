// Taşıma katmanı (Aşama 3, 2.9.13): link.cpp'nin konuşma sunucusuyla konuştuğu dar arayüz.
//
// link.cpp konuşmanın akışını yönetir (sıra, kesme, tampon, ücret); sağlayıcının mesajlarını proto.h
// (gptlive.cpp) yazar ve çözer. Bu katman yalnızca baytları taşır:
//   - olaylar: JSON metin (GPT-Live'ın olayları; WebSocket'te çerçeve, WebRTC'de veri kanalı)
//   - mikrofon sesi: 16 kHz mono (WebSocket'te sağlayıcının base64 ses mesajı, WebRTC'de Opus izi)
//   - gelen ses: WebSocket'te olayın içinde gelir (OLAY); WebRTC'de izden çözülmüş 24 kHz PCM (SES)
//   - bağlan / kapat / gecikme yoklaması / sayaçlar
// İki uygulaması var: WebSocket (TasimaWs, aşağıda; davranış 2.9.12'yle aynı) ve WebRTC (TasimaRtc,
// tasima_rtc.h; yalnızca ESP-IDF'in NOVA_RTC derlemesinde, 2.9.20). Bu dosya donanıma bağlı değil, masaüstünde sınanır.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "wsclient.h"

struct TasimaSayac {
  uint32_t alinanBayt = 0, alinanMesaj = 0;
  size_t enBuyukMesaj = 0;
  uint32_t rttSon = 0, rttEnCok = 0, pong = 0, kayipYoklama = 0;   // ms; yoklama yoksa 0
  // 2.9.34 (EES475): uygulama katmanındaki bayt sayaçları (TLS, RTP, UDP ve IP başlıkları hariç) ve giden sesin
  // kodlama süresi. WebSocket: gönderilen / alınan WebSocket çerçeveleri; kodlama = base64 (+ 24 kHz'e çevirme ya
  // da G.711 süzgeci). WebRTC: giden / gelen Opus paketleri + veri kanalı olayları; kodlama = Opus (20 ms çerçeve).
  uint32_t agGiden = 0, agGelen = 0;
  uint64_t kodUs = 0;                  // toplam kodlama süresi (µs)
  uint32_t kodMs = 0;                  // kodlanan sesin süresi (ms): kodUs / kodMs = 1 ms ses başına µs
};

class Tasima {
 public:
  enum { KAPANDI = -1, YOK = 0, OLAY = 1, SES = 2 };
  virtual ~Tasima() {}
  virtual const char *ad() const = 0;                      // kayıt için: "websocket" / "webrtc"

  // Bağlantıyı kurar. Olmazsa hata(), httpDurum(), httpGovde() dolar.
  // basliklar: isteğe eklenecek HTTP başlıkları, her biri "\r\n" ile biter (yoksa nullptr).
  virtual bool baglan(const char *host, uint16_t port, const char *yol, const char *basliklar, uint32_t sureMs) = 0;
  virtual bool acik() const = 0;
  virtual void kapat() = 0;

  // Olay gönderme: JSON metni txTampon()'a yazılır, olayGonder(uzunluk) ile gider.
  virtual char *txTampon() = 0;
  virtual size_t txKap() const = 0;
  virtual bool olayGonder(size_t uzunluk) = 0;
  // Mikrofon sesi (16 kHz mono int16). Gidemediyse false (bağlantı koptu sayılır).
  virtual bool sesGonder(const int16_t *pcm, size_t ornek) = 0;

  // Alma: OLAY = gelen() JSON metin; SES = gelen() 24 kHz mono int16 (çift sayıda bayt); YOK; KAPANDI.
  // Gelen birak() çağrılana kadar durur (çalma tamponunda yer yoksa sonra yeniden okunur).
  virtual int al() = 0;
  virtual const uint8_t *gelen() = 0;
  virtual size_t gelenUzunluk() const = 0;
  virtual bool gelenKesildi() const = 0;                   // tampona sığmadığı için kesildi
  virtual size_t gelenKap() const = 0;                     // kesilme uyarısında yazılır
  virtual void birak() = 0;

  // Gecikme yoklaması (WebSocket'te ping/pong). Yoksa false döner, yaşı 0.
  virtual bool yokla() = 0;
  virtual uint32_t yoklamaYasi() const = 0;                // cevapsız yoklamanın yaşı (ms)

  virtual TasimaSayac sayac() const = 0;
  virtual void rttSifirla() = 0;                           // yeni bağlantı: önceki ölçüm yenilemeyi tetiklemesin
  virtual void rttEnCokSifirla() = 0;                      // durum satırı en yükseği okudu

  virtual uint16_t kapanisKodu() const = 0;
  virtual const char *kapanisSebebi() const = 0;
  virtual const char *hata() const = 0;
  virtual int httpDurum() const = 0;
  virtual const char *httpGovde() const = 0;

  // Aşama 4 (2.9.20). Kurulum sırasındaki KAPANDI bağlantının kurulamamasından mı (true: yeniden denenir),
  // sunucunun ayarı reddetmesinden mi (false: ayar merdiveni karar verir). WebSocket'te hep false (davranış aynı).
  virtual bool baglantiHatasi() const { return false; }
  // Nova konuşurken sessizlik çerçeveleri seyreltilsin mi (2.8.3: TCP alım penceresi tıkanmasın diye).
  // WebRTC'de false: UDP, Opus sessizliği birkaç bayt; atlanan çerçeve sunucuda kayıp paket sayılır.
  virtual bool sessizlikSeyrelt() const { return true; }
  // Sağlayıcı için varsayılan başlangıç ön tamponu (ms; 0 = GPTLIVE_PREBUF_MS kullan).
  virtual int onTamponMs() const { return 0; }
  // Ön kayıt (2.9.37) hangi arayla gönderilsin: 80 ms'lik çerçeve başına ms. WebSocket'te gerçek zamanın 4 katı.
  // WebRTC'de gerçek zaman (Opus kodlaması çekirdeğin yarısını zaten alıyor, RTP saati gerçek zamanlı);
  // birikme, arada kalan uzun sessizlikler atlanarak erir.
  virtual int onKayitAralikMs() const { return 20; }
};

// WebSocket uygulaması: WsClient'ı sarar. Ses, sağlayıcının JSON ses mesajıyla gider (base64);
// gelen ses olayın içindedir, SES hiç dönmez.
class TasimaWs : public Tasima {
 public:
  typedef size_t (*SesYaz)(char *out, size_t cap, const int16_t *pcm16k, size_t samples);

  void basla(WsTransport *t, uint8_t *rx, size_t rxCap, uint8_t *tx, size_t txCap, uint32_t (*nowMs)(),
             uint32_t (*rnd)(), void (*idle)(), SesYaz sesYaz) {
    ws_.begin(t, rx, rxCap, tx, txCap, nowMs, rnd, idle);
    sesYaz_ = sesYaz;
    rxCap_ = rxCap;
  }

  const char *ad() const override { return "websocket"; }
  bool baglan(const char *host, uint16_t port, const char *yol, const char *basliklar, uint32_t sureMs) override {
    return ws_.connect(host, port, yol, basliklar, sureMs);
  }
  bool acik() const override { return ws_.isOpen(); }
  void kapat() override { ws_.close(); }

  char *txTampon() override { return (char *)ws_.txPayload(); }
  size_t txKap() const override { return ws_.txPayloadCap(); }
  bool olayGonder(size_t uzunluk) override { return ws_.send(WsClient::OP_TEXT, uzunluk); }
  bool sesGonder(const int16_t *pcm, size_t ornek) override {
    if (!sesYaz_) return false;
    uint64_t t0 = usSaat_ ? usSaat_() : 0;
    size_t n = sesYaz_((char *)ws_.txPayload(), ws_.txPayloadCap(), pcm, ornek);
    if (usSaat_) { kodUs_ += usSaat_() - t0; kodMs_ += (uint32_t)(ornek / 16); }
    return n && ws_.send(WsClient::OP_TEXT, n);
  }
  // 2.9.34: kodlama süresi ölçümü için mikro saniye saati (kartta esp_timer_get_time; nullptr: ölçülmez)
  void usSaatKur(uint64_t (*f)()) { usSaat_ = f; }

  int al() override {
    int r = ws_.poll();
    return r > 0 ? OLAY : (r < 0 ? KAPANDI : YOK);
  }
  const uint8_t *gelen() override { return ws_.msg(); }
  size_t gelenUzunluk() const override { return ws_.msgLen(); }
  bool gelenKesildi() const override { return ws_.msgTruncated(); }
  size_t gelenKap() const override { return rxCap_; }
  void birak() override { ws_.consume(); }

  bool yokla() override { return ws_.ping(); }
  uint32_t yoklamaYasi() const override { return ws_.pingAge(); }

  TasimaSayac sayac() const override {
    TasimaSayac s;
    s.alinanBayt = ws_.rxBytes;
    s.alinanMesaj = ws_.rxMsgs;
    s.enBuyukMesaj = ws_.maxMsg;
    s.rttSon = ws_.rttLast;
    s.rttEnCok = ws_.rttMax;
    s.pong = ws_.pongs;
    s.kayipYoklama = ws_.pingsLost;
    s.agGiden = ws_.txBytes;
    s.agGelen = ws_.rxBytes;
    s.kodUs = kodUs_;
    s.kodMs = kodMs_;
    return s;
  }
  void rttSifirla() override { ws_.rttLast = 0; }
  void rttEnCokSifirla() override { ws_.rttMax = 0; }

  uint16_t kapanisKodu() const override { return ws_.closeCode(); }
  const char *kapanisSebebi() const override { return ws_.closeReason(); }
  const char *hata() const override { return ws_.error(); }
  // 2.9.39: kapanış çerçevesi gelmeden kopan ya da sunucunun geçici koduyla kapanan bağlantı ayar reddi değildir
  bool baglantiHatasi() const override {
    uint16_t k = ws_.closeCode();
    return (k == 0 && !ws_.closeReason()[0]) || k == 1001 || k == 1006 || (k >= 1011 && k <= 1013);
  }
  int httpDurum() const override { return ws_.httpStatus(); }
  const char *httpGovde() const override { return ws_.httpBody(); }

 private:
  WsClient ws_;
  SesYaz sesYaz_ = nullptr;
  size_t rxCap_ = 0;
  uint64_t (*usSaat_)() = nullptr;
  uint64_t kodUs_ = 0;
  uint32_t kodMs_ = 0;
};
