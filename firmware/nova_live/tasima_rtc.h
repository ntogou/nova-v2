// WebRTC taşıması (Aşama 4, 2.9.20): Tasima'nın ikinci uygulaması. Yalnızca ESP-IDF'in WebRTC derlemesinde
// (firmware/nova_idf: NOVA_RTC=1 ./derle.sh -> nova_<sürüm>_idf_rtc.bin). Arduino IDE derlemesi ve masaüstü testleri
// bu sınıfı görmez; metin işleri (POST gövdesi, hata olayı) rtc_govde.h'de, orada sınanır.
//
// link.cpp değişmeden çalışır:
//   baglan()     esp_peer açılır, SDP teklifi hazırlanır. Adres ve anahtar link'in verdiği yol ve başlıklardan.
//   olayGonder() İlk olay session.start: içindeki "session" teklifle birlikte POST /v1/live/sessions'a gider
//                (audio.format çıkarılır). Cevaptaki SDP esp_peer'e verilir: ICE-lite + DTLS + SCTP, kart
//                "oai-events" kanalını açar. Sonraki olaylar veri kanalından gider.
//   al()         Veri kanalından gelen olay (OLAY; session.started dahil) ya da ses izinden çözülmüş
//                24 kHz PCM (SES, 20 ms'lik parçalar). Gelen ses için TCP'deki gibi geri basınç yok: sunucu
//                gerçek zamanlı yollar, tampon taşarsa sayılır.
//   sesGonder()  16 kHz PCM kuyruğa girer; Opus görevi 20 ms'lik çerçeveleri kodlayıp ses izinden yollar.
//   yokla()      Yok (false): gecikmeyle bağlantı yenileme (2.9.2) WebRTC'de kapalı. Kopma ICE'den anlaşılır.
//
// Yedek yok: WebRTC kurulamazsa link her zamanki gibi yeniden dener, olmazsa durur. WebSocket ayrı derlemede
// (nova_<sürüm>_idf.bin) duruyor; kullanıcının kararı (28 Kasım).
#pragma once
#include "tasima.h"

class TasimaRtc : public Tasima {
 public:
  // ws: link'in WebSocket taşıması (linkTasimaKullan(&bu)'nun döndürdüğü); yalnızca boştaki gönderme tamponu
  // ödünç alınır (kurulum metni 48 KB'a kadar). Opus kodlayıcı ve çözücüsünü açar, DTLS sertifikasını önceden üretir
  // (açılışta bir kez, ayrı görevde). Kodlayan / çözen görev 2.9.22'den beri oturumla kurulur ve kapanır.
  // Bellek yetmezse false: çağıran WebSocket'i geri takar.
  bool basla(Tasima *ws);

  const char *ad() const override { return "webrtc"; }
  bool baglan(const char *host, uint16_t port, const char *yol, const char *basliklar, uint32_t sureMs) override;
  bool acik() const override;
  void kapat() override;

  char *txTampon() override { return ws_->txTampon(); }   // kurulum metni WebSocket'in boştaki tamponuna yazılır
  size_t txKap() const override { return ws_->txKap(); }
  bool olayGonder(size_t uzunluk) override;
  bool sesGonder(const int16_t *pcm, size_t ornek) override;

  int al() override;
  const uint8_t *gelen() override;
  size_t gelenUzunluk() const override;
  bool gelenKesildi() const override { return false; }
  size_t gelenKap() const override;
  void birak() override;

  bool yokla() override { return false; }
  uint32_t yoklamaYasi() const override { return 0; }

  TasimaSayac sayac() const override;
  void rttSifirla() override {}
  void rttEnCokSifirla() override {}

  uint16_t kapanisKodu() const override { return 0; }
  const char *kapanisSebebi() const override;
  const char *hata() const override;
  int httpDurum() const override;
  const char *httpGovde() const override;

  bool baglantiHatasi() const override;
  bool sessizlikSeyrelt() const override { return false; }
  int onKayitAralikMs() const override { return 80; }
  int onTamponMs() const override;

 private:
  Tasima *ws_ = nullptr;   // yalnızca gönderme tamponu için
};

// 2.9.34 (EES475): Opus bit hızı (6000-64000 b/sn) ve karmaşıklık (0-10); sonraki oturumun başında uygulanır.
// Varsayılan config.h'deki RTC_OPUS_BIT_HIZI / RTC_OPUS_KARMASIKLIK. Karmaşıklık > 1'de kodlama görevinin yığını
// PSRAM'de 64 KB (iç RAM'deki 26 KB'ın yetip yetmediği ölçülmedi); oturum sonunda "[rtc] ... yığında en az N B boş".
void rtcOpusAyarla(int bitHizi, int karmasiklik);
int rtcOpusBit();
int rtcOpusKar();
