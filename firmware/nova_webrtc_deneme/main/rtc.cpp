#include "ekran_tft.h"
#include "rtc.h"
#include <stdio.h>
#include <string.h>
#include "kayit.h"
#include "ses.h"
#include "cJSON.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_peer_default.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/idf_additions.h"

namespace {

const char *URL = "https://api.openai.com/v1/live/sessions";
const size_t TEKLIF_CAP = 6 * 1024, CEVAP_CAP = 16 * 1024;

esp_peer_handle_t peer = nullptr;
volatile RtcDurum durum = RTC_KAPALI;
volatile bool peerCalis = false, peerBitti = true, kapatIstek = false;
volatile bool teklifVar = false, kanalAcik = false, basladi = false, kapandi = false, beklemede = false;
uint16_t kanalId = 0;
char *teklif = nullptr;                // yerel SDP (PSRAM)
RtcAyar ayar;
int64_t t0 = 0;
char oturumId[48] = "";
// Yazılar: parçalar birleşip satır olarak basılır (bitiş işareti yok; nova_live'daki gibi)
char satir[2][600];
int satirN[2] = {0, 0};
int64_t satirAt[2] = {0, 0};
long kullaniciBitisMs = -1;
bool sonKullanici = false;
uint32_t pausedAt = 0;
char gorulen[24][40];                  // ilk kez görülen olay türleri (bilmediğimizi yazmak için)
int gorulenN = 0;

int ms() { return (int)((esp_timer_get_time() - t0) / 1000); }

// SDP'nin önemli satırları tek satırda: m=, rtpmap, setup, ice-lite, aday türleri (teşhis için)
void sdpOzet(const char *ad, const char *sdp) {
  char o[400];
  size_t n = 0;
  int aday = 0;
  for (const char *p = sdp; p && *p;) {
    const char *e = strpbrk(p, "\r\n");
    size_t L = e ? (size_t)(e - p) : strlen(p);
    bool al = !strncmp(p, "m=", 2) || !strncmp(p, "a=rtpmap", 8) || !strncmp(p, "a=setup", 7) || !strncmp(p, "a=ice-lite", 10) ||
              !strncmp(p, "a=group", 7) || !strncmp(p, "a=sctp-port", 11);
    if (!strncmp(p, "a=candidate", 11)) aday++;
    if (al && n + L + 3 < sizeof(o)) {
      if (n) { o[n++] = ' '; o[n++] = '|'; o[n++] = ' '; }
      memcpy(o + n, p, L);
      n += L;
    }
    if (!e) break;
    p = e;
    while (*p == '\r' || *p == '\n') p++;
  }
  o[n] = 0;
  kayitYaz("[rtc] %s SDP: %s | %d aday", ad, o, aday);
}

void satirBas(int k) {
  if (!satirN[k]) return;
  satir[k][satirN[k]] = 0;
  kayitYaz(k ? "[nova] %s" : "[sen]  %s", satir[k]);
  satirN[k] = 0;
}
void satirEkle(int k, const char *t) {
  ekranYazi(k, t);                                       // 0.5: altyazı
  if (satirN[1 - k]) satirBas(1 - k);
  size_t n = strlen(t);
  if (satirN[k] + (int)n >= (int)sizeof(satir[k]) - 1) satirBas(k);
  if (n >= sizeof(satir[k])) n = sizeof(satir[k]) - 1;
  memcpy(satir[k] + satirN[k], t, n);
  satirN[k] += (int)n;
  satirAt[k] = esp_timer_get_time();
}

int kanalaYaz(const char *json) {
  if (!peer || !kanalAcik) return -1;
  esp_peer_data_frame_t f = {};
  f.type = ESP_PEER_DATA_CHANNEL_STRING;
  f.stream_id = kanalId;
  f.data = (uint8_t *)json;
  f.size = (int)strlen(json);
  return esp_peer_send_data(peer, &f);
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

int onState(esp_peer_state_t s, void *) {
  const char *ad = durumAdi(s);
  if (ad) kayitYaz("[rtc] %5d ms: %s", ms(), ad);
  if (s == ESP_PEER_STATE_CONNECTED) bellekSatir("WebRTC bağlandı");
  if (s == ESP_PEER_STATE_DATA_CHANNEL_CONNECTED) {
    // Kart SCTP'de sunucu rolünde: kanal kendiliğinden açılmaz, elle açılır (Espressif'in OpenAI örneğindeki gibi)
    esp_peer_data_channel_cfg_t c = {};
    c.type = ESP_PEER_DATA_CHANNEL_RELIABLE;
    c.ordered = true;
    c.label = (char *)"oai-events";
    esp_peer_create_data_channel(peer, &c);
  }
  // Bağlanamadı: hemen bırak. Koptu: yalnızca oturum açıkken (kurulurken ara durum olarak gelebilir)
  if (s == ESP_PEER_STATE_CONNECT_FAILED && durum == RTC_BAGLANIYOR) kapatIstek = true;
  if ((s == ESP_PEER_STATE_DISCONNECTED || s == ESP_PEER_STATE_CONNECT_FAILED) && durum == RTC_ACIK) {
    kayitYaz("[rtc] bağlantı koptu: oturum kapatılıyor");
    kapatIstek = true;
  }
  return 0;
}

int onMsg(esp_peer_msg_t *m, void *) {
  if (m->type != ESP_PEER_MSG_TYPE_SDP || !teklif) return 0;
  size_t n = m->size > 0 ? (size_t)m->size : strlen((char *)m->data);
  if (n >= TEKLIF_CAP) n = TEKLIF_CAP - 1;
  memcpy(teklif, m->data, n);
  teklif[n] = 0;
  teklifVar = true;
  return 0;
}

int onAudioInfo(esp_peer_audio_stream_info_t *i, void *) {
  kayitYaz("[rtc] uzak ses: %s, %u Hz, %u kanal", i->codec == ESP_PEER_AUDIO_CODEC_OPUS ? "Opus" : "Opus değil",
           (unsigned)i->sample_rate, (unsigned)i->channel);
  return 0;
}

int onAudio(esp_peer_audio_frame_t *f, void *) {
  sesGelen(f->data, f->size);
  return 0;
}

int onVideoInfo(esp_peer_video_stream_info_t *, void *) { return 0; }
int onVideo(esp_peer_video_frame_t *, void *) { return 0; }

int onChannelOpen(esp_peer_data_channel_info_t *ch, void *) {
  if (!ch) return 0;
  // Kanalı kart açıyor; sunucu da açarsa iki kanal olur: ilk açılan kullanılır, ikisi de kayda yazılır
  bool ilk = !kanalAcik && ch->label && !strcmp(ch->label, "oai-events");
  kayitYaz("[rtc] %5d ms: veri kanalı \"%s\" açık (akış %u)%s", ms(), ch->label ? ch->label : "?", (unsigned)ch->stream_id,
           ilk ? "" : ", kullanılmıyor");
  if (ilk) {
    kanalId = ch->stream_id;
    kanalAcik = true;
  }
  return 0;
}
int onChannelClose(esp_peer_data_channel_info_t *, void *) { kanalAcik = false; return 0; }

void gorulduMu(const char *tur) {
  for (int i = 0; i < gorulenN; i++) if (!strcmp(gorulen[i], tur)) return;
  if (gorulenN < 24) {
    strncpy(gorulen[gorulenN], tur, sizeof(gorulen[0]) - 1);
    gorulen[gorulenN][sizeof(gorulen[0]) - 1] = 0;
    gorulenN++;
  }
  kayitYaz("[rtc] olay: %s (ilk kez)", tur);
}

int onData(esp_peer_data_frame_t *f, void *) {
  cJSON *d = cJSON_ParseWithLength((const char *)f->data, (size_t)f->size);
  if (!d) { kayitYaz("[rtc] JSON olmayan veri (%d B)", f->size); return 0; }
  const char *tur = cJSON_GetStringValue(cJSON_GetObjectItem(d, "type"));
  if (!tur) tur = "";
  if (!strcmp(tur, "session.started")) {
    cJSON *s = cJSON_GetObjectItem(d, "session");
    const char *id = s ? cJSON_GetStringValue(cJSON_GetObjectItem(s, "id")) : nullptr;
    if (id) { strncpy(oturumId, id, sizeof(oturumId) - 1); oturumId[sizeof(oturumId) - 1] = 0; }
    basladi = true;
    kayitYaz("[rtc] %5d ms: session.started (%s)", ms(), oturumId);
  } else if (!strcmp(tur, "session.input_transcript.delta")) {
    const char *t = cJSON_GetStringValue(cJSON_GetObjectItem(d, "delta"));
    cJSON *e = cJSON_GetObjectItem(d, "end_ms");
    if (cJSON_IsNumber(e)) kullaniciBitisMs = (long)e->valuedouble;
    sonKullanici = true;
    if (t && *t) satirEkle(0, t);
  } else if (!strcmp(tur, "session.output_transcript.delta")) {
    const char *t = cJSON_GetStringValue(cJSON_GetObjectItem(d, "delta"));
    cJSON *st = cJSON_GetObjectItem(d, "start_ms");
    if (sonKullanici && cJSON_IsNumber(st) && kullaniciBitisMs >= 0) {
      long fark = (long)st->valuedouble - kullaniciBitisMs;
      kayitYaz(fark >= 0 ? "[söz sırası] model, sözünün bitiminden %ld ms sonra konuşmaya başladı (sunucunun saati)"
                         : "[söz sırası] model, sözün bitmeden %ld ms önce konuşmaya başladı (sunucunun saati)",
               fark >= 0 ? fark : -fark);
    }
    sonKullanici = false;
    if (t && *t) satirEkle(1, t);
  } else if (!strcmp(tur, "session.closed")) {
    kapandi = true;
    kapatIstek = true;                    // sunucu kapattıysa (ya da kapatma isteğimize cevap) oturum biter
    cJSON *u = cJSON_GetObjectItem(d, "usage");
    char *us = u ? cJSON_PrintUnformatted(u) : nullptr;
    kayitYaz("[rtc] session.closed, kullanım: %s", us ? us : "(yok)");
    if (us) cJSON_free(us);
  } else if (!strcmp(tur, "session.paused")) {
    beklemede = true;
    pausedAt = (uint32_t)(esp_timer_get_time() / 1000);
    kayitYaz("[bekleme] model beklemeye geçti (session.paused): etkin fiyat durdu");
  } else if (!strcmp(tur, "session.resumed")) {
    if (beklemede) kayitYaz("[bekleme] model uyandı (session.resumed), %u sn beklemişti",
                            (unsigned)(((uint32_t)(esp_timer_get_time() / 1000) - pausedAt) / 1000));
    else kayitYaz("[bekleme] session.resumed");
    beklemede = false;
  } else if (!strcmp(tur, "session.delegation.created")) {
    kayitYaz("[nova] arka modele devretti");
  } else if (!strcmp(tur, "error")) {
    char *s = cJSON_PrintUnformatted(d);
    kayitYaz("[rtc] HATA olayı: %.400s", s ? s : "");
    if (s) cJSON_free(s);
  } else if (*tur) {
    gorulduMu(tur);
  }
  cJSON_Delete(d);
  return 0;
}

// ---- oturum isteği (POST /v1/live/sessions)
char *govdeYaz(int basamak) {
  cJSON *k = cJSON_CreateObject();
  cJSON *s = cJSON_AddObjectToObject(k, "session");
  cJSON_AddStringToObject(s, "model", ayar.model);
  if (ayar.talimat && *ayar.talimat) cJSON_AddStringToObject(s, "instructions", ayar.talimat);
  cJSON *a = cJSON_AddObjectToObject(s, "audio");
  if (basamak <= 2) cJSON_AddStringToObject(cJSON_AddObjectToObject(a, "output"), "voice", ayar.ses);
  else cJSON_DeleteItemFromObject(s, "audio");
  if (basamak <= 1 && ayar.arkaModel && *ayar.arkaModel) {
    cJSON *dg = cJSON_AddObjectToObject(s, "delegation");
    cJSON_AddStringToObject(dg, "type", "responses");
    cJSON *r = cJSON_AddObjectToObject(dg, "responses");
    cJSON_AddStringToObject(r, "model", ayar.arkaModel);
    if (ayar.arkaNot && *ayar.arkaNot) cJSON_AddStringToObject(r, "instructions", ayar.arkaNot);
    cJSON *tools = cJSON_AddArrayToObject(r, "tools");
    cJSON *ws = cJSON_CreateObject();
    cJSON_AddStringToObject(ws, "type", "web_search");
    cJSON_AddItemToArray(tools, ws);
    cJSON_AddStringToObject(r, "tool_choice", "auto");
    if (basamak == 0) {          // nova_live'daki hızlandırma; kabul edilmezse bir alt basamak bunlarsız dener
      cJSON_AddStringToObject(r, "service_tier", "priority");
      cJSON_AddStringToObject(cJSON_AddObjectToObject(r, "reasoning"), "effort", "low");
    }
  }
  if (ayar.bekleme) {
    cJSON_AddStringToObject(cJSON_AddObjectToObject(s, "wake_policy"), "type", "speech");
    cJSON_AddNumberToObject(s, "idle_timeout_s", ayar.beklemeSn);
  }
  cJSON *t = cJSON_AddObjectToObject(k, "transport");
  cJSON_AddStringToObject(t, "type", "webrtc");
  cJSON_AddStringToObject(t, "sdp", teklif);
  char *out = cJSON_PrintUnformatted(k);
  cJSON_Delete(k);
  return out;
}

int postAt(const char *govde, char *cevap, size_t cap, size_t *alinan) {
  esp_http_client_config_t c = {};
  c.url = URL;
  c.method = HTTP_METHOD_POST;
  c.timeout_ms = 15000;
  c.crt_bundle_attach = esp_crt_bundle_attach;
  c.buffer_size = 4096;
  c.buffer_size_tx = 2048;
  esp_http_client_handle_t h = esp_http_client_init(&c);
  if (!h) return -1;
  static char yetki[240];
  snprintf(yetki, sizeof(yetki), "Bearer %s", ayar.anahtar);
  esp_http_client_set_header(h, "Authorization", yetki);
  esp_http_client_set_header(h, "Content-Type", "application/json");
  int len = (int)strlen(govde), kod = -1;
  *alinan = 0;
  if (esp_http_client_open(h, len) == ESP_OK) {
    int w = 0;
    while (w < len) {
      int r = esp_http_client_write(h, govde + w, len - w);
      if (r <= 0) break;
      w += r;
    }
    if (w == len && esp_http_client_fetch_headers(h) >= 0) {
      kod = esp_http_client_get_status_code(h);
      for (;;) {
        int r = esp_http_client_read(h, cevap + *alinan, (int)(cap - 1 - *alinan));
        if (r <= 0) break;
        *alinan += (size_t)r;
        if (*alinan >= cap - 1) break;
      }
    }
  }
  cevap[*alinan] = 0;
  esp_http_client_close(h);
  esp_http_client_cleanup(h);
  return kod;
}

void peerGorevi(void *) {
  while (peerCalis) {
    esp_peer_main_loop(peer);
    vTaskDelay(pdMS_TO_TICKS(10));
    for (int k = 0; k < 2; k++)
      if (satirN[k] && esp_timer_get_time() - satirAt[k] > 1200000) satirBas(k);
  }
  peerBitti = true;
  vTaskDeleteWithCaps(nullptr);
}

void temizle() {
  if (peer) {
    peerCalis = false;
    for (int i = 0; i < 200 && !peerBitti; i++) vTaskDelay(pdMS_TO_TICKS(10));
    esp_peer_disconnect(peer);
    esp_peer_close(peer);
    peer = nullptr;
  }
  satirBas(0);
  satirBas(1);
  kanalAcik = false;
  sesAkis(false);
  durum = RTC_KAPALI;
  bellekSatir("oturum kapandıktan sonra");
}

void oturumGorevi(void *) {
  t0 = esp_timer_get_time();
  bellekSatir("oturumdan önce");
  esp_peer_default_cfg_t ek = {};
  ek.agent_recv_timeout = 500;
  ek.ice_use_lite_mode = true;           // Espressif'in OpenAI örneğindeki gibi
  esp_peer_cfg_t c = {};
  c.role = ESP_PEER_ROLE_CONTROLLING;
  c.audio_info.codec = ESP_PEER_AUDIO_CODEC_OPUS;
  c.audio_info.sample_rate = 16000;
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
  if (esp_peer_open(&c, esp_peer_get_default_impl(), &peer) != ESP_PEER_ERR_NONE || !peer) {
    kayitYaz("[rtc] HATA: esp_peer açılamadı");
    peer = nullptr;
    temizle();
    vTaskDeleteWithCaps(nullptr);
    return;
  }
  peerCalis = true;
  peerBitti = false;                      // görev başlamadan temizle() çağrılırsa beklesin
  if (xTaskCreatePinnedToCoreWithCaps(peerGorevi, "peer", 24 * 1024, nullptr, 18, nullptr, 0, MALLOC_CAP_SPIRAM) != pdPASS) {
    kayitYaz("[rtc] HATA: WebRTC görevi kurulamadı");
    peerBitti = true;
    temizle();
    vTaskDeleteWithCaps(nullptr);
    return;
  }
  esp_peer_new_connection(peer);
  for (int i = 0; i < 1000 && !teklifVar && !kapatIstek; i++) vTaskDelay(pdMS_TO_TICKS(10));
  if (!teklifVar) {
    kayitYaz("[rtc] HATA: SDP teklifi 10 sn'de hazırlanmadı");
    temizle();
    vTaskDeleteWithCaps(nullptr);
    return;
  }
  kayitYaz("[rtc] %5d ms: SDP teklifi hazır (%u B)", ms(), (unsigned)strlen(teklif));
  sdpOzet("teklif", teklif);
  char *cevap = (char *)heap_caps_malloc(CEVAP_CAP, MALLOC_CAP_SPIRAM);
  int kod = -1;
  size_t alinan = 0;
  for (int b = 0; b <= 3 && cevap; b++) {
    char *g = govdeYaz(b);
    if (!g) break;
    int a = ms();
    kod = postAt(g, cevap, CEVAP_CAP, &alinan);
    cJSON_free(g);
    kayitYaz("[rtc] %5d ms: POST /v1/live/sessions -> HTTP %d (%d ms, basamak %d)", ms(), kod, ms() - a, b);
    if (kod == 201 || kod == 200) break;
    kayitYaz("[rtc] sunucu: %.400s", cevap);
    if (kod != 400 && kod != 422) break;          // ayar kabul edilmedi: bir alt basamakla dene
  }
  const char *sdp = nullptr;
  cJSON *d = (kod == 201 || kod == 200) ? cJSON_ParseWithLength(cevap, alinan) : nullptr;
  if (d) {
    cJSON *t = cJSON_GetObjectItem(d, "transport");
    sdp = t ? cJSON_GetStringValue(cJSON_GetObjectItem(t, "sdp")) : nullptr;
    cJSON *s = cJSON_GetObjectItem(d, "session");
    const char *id = s ? cJSON_GetStringValue(cJSON_GetObjectItem(s, "id")) : nullptr;
    if (id) { strncpy(oturumId, id, sizeof(oturumId) - 1); oturumId[sizeof(oturumId) - 1] = 0; }
  }
  if (!sdp) {
    if (kod == 201 || kod == 200) kayitYaz("[rtc] HATA: cevapta transport.sdp yok: %.300s", cevap);
    cJSON_Delete(d);
    heap_caps_free(cevap);
    temizle();
    vTaskDeleteWithCaps(nullptr);
    return;
  }
  // Sunucu adayları SDP cevabının içinde (a=candidate); ICE-lite sunucuya doğrudan bağlanılır
  int aday = 0;
  for (const char *p = sdp; (p = strstr(p, "a=candidate")); p++) aday++;
  kayitYaz("[rtc] SDP cevabı %u B, %d sunucu adayı, oturum %s", (unsigned)strlen(sdp), aday, oturumId);
  sdpOzet("cevap", sdp);
  esp_peer_msg_t m = {};
  m.type = ESP_PEER_MSG_TYPE_SDP;
  m.data = (uint8_t *)sdp;
  m.size = (int)strlen(sdp);
  esp_peer_send_msg(peer, &m);
  cJSON_Delete(d);
  heap_caps_free(cevap);
  for (int i = 0; i < 1500 && !basladi && !kapatIstek; i++) vTaskDelay(pdMS_TO_TICKS(10));
  if (!basladi) {
    kayitYaz("[rtc] HATA: 15 sn'de session.started gelmedi");
    temizle();
    vTaskDeleteWithCaps(nullptr);
    return;
  }
  kayitYaz("[rtc] oturum hazır: düğmeye basıştan %d ms sonra. Konuşabilirsin.", ms());
  bellekSatir("oturum başladı");
  durum = RTC_ACIK;
  ekranTemizle();
  sesAkis(true);
  sesBip();                                              // 0.3: hazır sesi (0.2'de hazır olduğu anlaşılmıyordu)
  // 0.3: modelden ses geliyor mu, ilk anda sına. 0.2'de kullanıcının sözü yazıya döküldü ama model hiç konuşmadı;
  // selamlama gelirse sesin dönüş yolu çalışıyor demektir. Nova'daki yazılı soruyla aynı olay (gptlive buildText).
  if (!ayar.bekleme) {
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "type", "session.instructions.append");
    cJSON_AddStringToObject(o, "event_id", "selam");
    cJSON_AddNullToObject(o, "delegation_id");
    cJSON_AddStringToObject(o, "content", "Bağlantı yeni kuruldu. Kullanıcıya Türkçe, tek kısa cümleyle merhaba de; sonra dinle.");
    char *j = cJSON_PrintUnformatted(o);
    int r = j ? kanalaYaz(j) : -1;
    kayitYaz("[rtc] selamlama istendi (%s): modelin sesi gelirse dönüş yolu çalışıyor", r == 0 ? "gönderildi" : "GÖNDERİLEMEDİ");
    if (j) cJSON_free(j);
    cJSON_Delete(o);
  }
  while (!kapatIstek) vTaskDelay(pdMS_TO_TICKS(20));
  durum = RTC_KAPANIYOR;
  sesAkis(false);
  if (kanalAcik && !kapandi) {
    kanalaYaz("{\"type\":\"session.close\"}");
    for (int i = 0; i < 500 && !kapandi; i++) vTaskDelay(pdMS_TO_TICKS(10));
    if (!kapandi) kayitYaz("[rtc] 5 sn'de session.closed gelmedi; son kullanım doğrulanamadı");
  }
  temizle();
  vTaskDeleteWithCaps(nullptr);
}

}  // namespace

bool rtcBaslat(const RtcAyar &a) {
  if (durum != RTC_KAPALI) return false;
  ayar = a;
  if (!teklif) teklif = (char *)heap_caps_malloc(TEKLIF_CAP, MALLOC_CAP_SPIRAM);
  if (!teklif) return false;
  teklifVar = false;
  kanalAcik = false;
  basladi = false;
  kapandi = false;
  beklemede = false;
  kapatIstek = false;
  oturumId[0] = 0;
  satirN[0] = satirN[1] = 0;
  kullaniciBitisMs = -1;
  durum = RTC_BAGLANIYOR;
  kayitYaz("[rtc] oturum açılıyor: model %s, ses %s%s", a.model, a.ses, a.bekleme ? ", bekleme kipi" : "");
  if (xTaskCreatePinnedToCoreWithCaps(oturumGorevi, "oturum", 16 * 1024, nullptr, 8, nullptr, 0, MALLOC_CAP_SPIRAM) != pdPASS) {
    durum = RTC_KAPALI;
    return false;
  }
  return true;
}

void rtcKapat() { if (durum == RTC_ACIK || durum == RTC_BAGLANIYOR) kapatIstek = true; }
RtcDurum rtcDurumu() { return durum; }
bool rtcBeklemede() { return beklemede; }

int rtcSesGonder(const uint8_t *opus, int n, uint32_t ptsMs) {
  if (durum != RTC_ACIK || !peer) return -1;
  esp_peer_audio_frame_t f = {};
  f.pts = ptsMs;
  f.data = (uint8_t *)opus;
  f.size = n;
  return esp_peer_send_audio(peer, &f);
}
