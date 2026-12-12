// GPT-Live WebRTC bağlantısı: POST /v1/live/sessions (SDP teklifi) -> SDP cevabı -> ICE + DTLS -> "oai-events" veri kanalı.
// Ses medya izinden (Opus) gider gelir; olaylar (yazılar, session.started/closed) veri kanalından JSON.
#pragma once
#include <stddef.h>
#include <stdint.h>

struct RtcAyar {
  const char *anahtar;         // OpenAI anahtarı (nova_live'ın NVS'e bıraktığı)
  const char *model;           // "gpt-live-1.1"
  const char *ses;             // "marin"
  const char *talimat;         // sistem talimatı
  const char *arkaModel;       // "gpt-6-luna" (web araması); boşsa devretme yok
  const char *arkaNot;         // arka modelin talimatı
  bool bekleme;                // bekleme kipi: session.wake_policy = speech, idle_timeout_s
  int beklemeSn;               // 5-60
};

enum RtcDurum { RTC_KAPALI, RTC_BAGLANIYOR, RTC_ACIK, RTC_KAPANIYOR };

bool rtcBaslat(const RtcAyar &a);      // bloklamaz; durum rtcDurumu() ile izlenir
void rtcKapat();                       // session.close -> session.closed (en çok 5 sn) -> bağlantı kapanır
RtcDurum rtcDurumu();
bool rtcBeklemede();                   // sunucu session.paused dedi
int rtcSesGonder(const uint8_t *opus, int n, uint32_t ptsMs);
