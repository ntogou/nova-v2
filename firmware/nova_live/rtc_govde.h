// WebRTC kurulumunun metin işleri (Aşama 4, 2.9.20). Donanıma bağlı değil: masaüstü testleri bunu sınar,
// kartta tasima_rtc.cpp kullanır.
//
// WebSocket'te kurulum bir olaydır (session.start). WebRTC'de aynı "session" nesnesi SDP teklifiyle birlikte
// POST /v1/live/sessions gövdesinde gider: {"session": {...}, "transport": {"type": "webrtc", "sdp": "..."}}.
// Farkı: session.audio.format yazılmaz (biçim SDP'de pazarlıkla belirlenir; belge, 22 Kasım).
#pragma once
#include "psjson.h"
#include <stdio.h>
#include <string.h>

namespace rtcgovde {

// session.start olayından POST gövdesi. Olmazsa (olay session.start değil, JSON bozuk, yer yetmiyor) 0.
inline size_t govdeYaz(const char *kurulum, size_t len, const char *sdp, char *out, size_t cap) {
  JsonDocument d(psJsonAlloc());
  if (deserializeJson(d, kurulum, len, DeserializationOption::NestingLimit(32))) return 0;
  if (strcmp(d["type"] | "", "session.start") || !d["session"].is<JsonObject>() || !sdp || !*sdp) return 0;
  JsonObject s = d["session"];
  if (s["audio"].is<JsonObject>()) {
    JsonObject a = s["audio"];
    a.remove("format");
    if (a.size() == 0) s.remove("audio");
  }
  d.remove("type");
  d.remove("event_id");
  JsonObject t = d["transport"].to<JsonObject>();
  t["type"] = "webrtc";
  t["sdp"] = sdp;
  if (measureJson(d) + 1 > cap) return 0;
  return serializeJson(d, out, cap);
}

// POST reddedildiyse (HTTP 4xx) link'in WebSocket'teki gibi işleyeceği bir "error" olayı yazar: kurulum
// sırasında gelen hata ayar merdivenine gider, ölümcül sebepler (anahtar, kota, model) oturumu durdurur.
// 401/403/404/429'da mesajın başına link'in ölümcül listesindeki sözcük konur (WebSocket'te bunlar zaten
// bağlanırken ölümcül sayılıyor).
inline size_t hataOlayi(int http, const char *govde, char *out, size_t cap) {
  JsonDocument g(psJsonAlloc());
  bool json = govde && *govde && !deserializeJson(g, govde) && g["error"].is<JsonObject>();
  const char *m = json ? (g["error"]["message"] | "") : (govde ? govde : "");
  const char *kod = json ? (g["error"]["code"] | "") : "";
  const char *param = json ? (g["error"]["param"] | "") : "";
  const char *on = (http == 401 || http == 403) ? " api key reddedildi" :
                   http == 404 ? " model_not_found" : http == 429 ? " quota / hız sınırı" : "";
  char b[360];
  snprintf(b, sizeof(b), "HTTP %d%s: %.300s", http, on, *m ? m : "(sunucu mesaj yazmadı)");
  JsonDocument d(psJsonAlloc());
  d["type"] = "error";
  JsonObject e = d["error"].to<JsonObject>();
  char k[32];
  if (!*kod) { snprintf(k, sizeof(k), "http_%d", http); kod = k; }
  e["code"] = kod;
  e["message"] = b;
  if (*param) e["param"] = param;
  if (measureJson(d) + 1 > cap) return 0;
  return serializeJson(d, out, cap);
}

// link'in eklediği başlıklardan "Authorization" değeri ("Bearer ..."). Yoksa false.
inline bool yetkiAl(const char *basliklar, char *out, size_t cap) {
  static const char A[] = "Authorization:";
  const char *p = basliklar ? strstr(basliklar, A) : nullptr;
  if (!p || !cap) return false;
  p += sizeof(A) - 1;
  while (*p == ' ') p++;
  const char *e = strpbrk(p, "\r\n");
  size_t n = e ? (size_t)(e - p) : strlen(p);
  if (!n || n >= cap) return false;
  memcpy(out, p, n);
  out[n] = 0;
  return true;
}

// Olayın türü bu mu. "type" alanı mesajın neresinde olursa olsun bulunur (session.started oturum ayarını da
// taşıyabilir; alanların sırası belgede yazmıyor). Yalnızca kurulum sırasında çağrılır, ağaç kurulmaz (süzgeç).
inline bool turMu(const char *msg, size_t len, const char *tur) {
  JsonDocument f(psJsonAlloc());
  f["type"] = true;
  JsonDocument d(psJsonAlloc());
  if (deserializeJson(d, msg, len, DeserializationOption::Filter(f), DeserializationOption::NestingLimit(32))) return false;
  const char *t = d["type"] | "";
  return !strcmp(t, tur);
}

// SDP teklifine Opus tercihleri (2.9.21): tek kanal ve en çok 24 kHz çalma (Nova zaten 24 kHz mono çalıyor),
// kartın mikrofonu 16 kHz. Sunucu bunlara uyarsa gelen ses daha dar bantlı ve tek kanallı kodlanır: çözmek
// ucuzlar (02:11 kaydında paket başına 4,9 ms). Uymazsa bir şey değişmez. Var olan a=fmtp satırına eksik
// anahtarlar eklenir, satır yoksa rtpmap'in altına yazılır. Opus yoksa ya da sığmazsa 0 (çağıran asıl teklifi kullanır).
inline size_t teklifDuzelt(const char *sdp, char *out, size_t cap) {
  static const char *const ANAH[] = {"stereo=0", "sprop-stereo=0", "maxplaybackrate=24000", "sprop-maxcapturerate=16000"};
  const char *r = sdp ? strstr(sdp, "opus/48000") : nullptr;
  if (!r) return 0;
  const char *rs = r;                                  // rtpmap satırının başı
  while (rs > sdp && rs[-1] != '\n') rs--;
  int pt = -1;
  if (sscanf(rs, "a=rtpmap:%d", &pt) != 1 || pt < 0) return 0;
  const char *rEnd = strstr(r, "\r\n");
  if (!rEnd) return 0;
  rEnd += 2;
  char fbas[24];
  snprintf(fbas, sizeof(fbas), "a=fmtp:%d ", pt);
  const char *f = strstr(sdp, fbas);
  size_t n = 0;
  auto ekle = [&](const char *p, size_t L) { if (n + L < cap) { memcpy(out + n, p, L); n += L; return true; } return false; };
  if (f) {                                             // var olan satırın sonuna eksik anahtarlar
    const char *fEnd = strstr(f, "\r\n");
    if (!fEnd) return 0;
    if (!ekle(sdp, (size_t)(fEnd - sdp))) return 0;
    for (const char *k : ANAH) {
      const char *esit = strchr(k, '=');
      char ad[32];
      snprintf(ad, sizeof(ad), "%.*s=", (int)(esit - k), k);
      bool var = false;
      for (const char *q = f; q < fEnd; q++)
        if (!strncmp(q, ad, strlen(ad)) && (q[-1] == ' ' || q[-1] == ';')) { var = true; break; }
      if (var) continue;
      if (!ekle(";", 1) || !ekle(k, strlen(k))) return 0;
    }
    if (!ekle(fEnd, strlen(fEnd))) return 0;
  } else {                                             // rtpmap'in altına yeni satır
    if (!ekle(sdp, (size_t)(rEnd - sdp)) || !ekle(fbas, strlen(fbas))) return 0;
    for (size_t i = 0; i < sizeof(ANAH) / sizeof(ANAH[0]); i++)
      if ((i && !ekle(";", 1)) || !ekle(ANAH[i], strlen(ANAH[i]))) return 0;
    if (!ekle("\r\n", 2) || !ekle(rEnd, strlen(rEnd))) return 0;
  }
  out[n] = 0;
  return n;
}

// SDP'nin teşhis için önemli satırları tek satırda: m=, rtpmap, fmtp, setup, ice-lite, group, sctp-port; aday sayısı.
// Deneme programındaki (nova_webrtc_deneme/main/rtc.cpp) satırın aynısı.
inline int sdpOzet(const char *sdp, char *o, size_t cap) {
  size_t n = 0;
  int aday = 0;
  if (!cap) return 0;
  for (const char *p = sdp; p && *p;) {
    const char *e = strpbrk(p, "\r\n");
    size_t L = e ? (size_t)(e - p) : strlen(p);
    bool al = !strncmp(p, "m=", 2) || !strncmp(p, "a=rtpmap", 8) || !strncmp(p, "a=fmtp", 6) || !strncmp(p, "a=setup", 7) ||
              !strncmp(p, "a=ice-lite", 10) || !strncmp(p, "a=group", 7) || !strncmp(p, "a=sctp-port", 11);
    if (!strncmp(p, "a=candidate", 11)) aday++;
    if (al && n + L + 4 < cap) {
      if (n) { o[n++] = ' '; o[n++] = '|'; o[n++] = ' '; }
      memcpy(o + n, p, L);
      n += L;
    }
    if (!e) break;
    p = e;
    while (*p == '\r' || *p == '\n') p++;
  }
  o[n] = 0;
  return aday;
}

}  // namespace rtcgovde
