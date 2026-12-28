// Gecikme ölçümü (2.9.38): panelin "Hız" sekmesi için son oturumların açılış adımları ve son cevapların kırılımı.
// Ağ görevi yazar, ana döngü (web sunucusu) okur. Kayıt bitince sayaç artar; okuyan yalnızca bitmiş kayıtları görür.
#pragma once
#include <stdint.h>

namespace gecikme {

enum Asama : uint8_t { UYKU, BAGLANTI, KURULUM, DINLIYOR, DUSUNUYOR, KONUSUYOR };

struct Acilis {
  uint32_t ms;                       // başladığı an (açılıştan beri)
  uint16_t adres, sifre, kapi, sunucu, toplam;   // DNS + TCP, TLS, WebSocket/WebRTC açılışı, kurulumdan "hazır"a, hepsi
  uint16_t onKayit;                  // bağlanırken söylenip modele yollanan ses (ms)
  uint8_t kisa, webrtc, deneme;      // TLS önceki oturumla mı; taşıma; kaçıncı denemede açıldı
};
struct Cevap {
  uint32_t ms;
  uint16_t yazi, ses, hoparlor;      // son sesten: ilk yazı (0: yok), ilk ses, hoparlöre
};

const int ACILIS_N = 8, CEVAP_N = 24;
struct Kayit {
  Acilis acilis[ACILIS_N];
  Cevap cevap[CEVAP_N];
  volatile uint32_t acilisSay = 0, cevapSay = 0;
  uint16_t tcp = 0, tls = 0;         // son TLS bağlantısı (taşıma yazar, link alır ve sıfırlar)
  uint8_t kisa = 0;
};
inline Kayit K;

inline uint16_t kisalt(uint32_t v) { return v > 65535 ? 65535 : (uint16_t)v; }
inline void tlsOldu(uint32_t tcp, uint32_t tls, bool kisa) { K.tcp = kisalt(tcp); K.tls = kisalt(tls); K.kisa = kisa; }

// baglanti: bağlanma isteğinden "bağlandı"ya; adres ve şifre bunun içindedir.
inline void acildi(uint32_t basladi, uint32_t baglanti, uint32_t sunucu, uint32_t toplam, uint32_t deneme, bool webrtc) {
  Acilis &a = K.acilis[K.acilisSay % ACILIS_N];
  uint32_t ic = (uint32_t)K.tcp + K.tls;
  if (webrtc || ic > baglanti) { K.tcp = K.tls = 0; K.kisa = 0; ic = 0; }
  a = {basladi, K.tcp, K.tls, kisalt(baglanti - ic), kisalt(sunucu), kisalt(toplam), 0, K.kisa, webrtc, (uint8_t)(deneme > 255 ? 255 : deneme)};
  K.tcp = K.tls = 0;
  K.kisa = 0;
  K.acilisSay = K.acilisSay + 1;
}
inline void onKayit(uint32_t ms) { if (K.acilisSay) K.acilis[(K.acilisSay - 1) % ACILIS_N].onKayit = kisalt(ms); }
inline void cevap(uint32_t an, uint32_t yazi, uint32_t ses, uint32_t hoparlor) {
  K.cevap[K.cevapSay % CEVAP_N] = {an, kisalt(yazi), kisalt(ses), kisalt(hoparlor)};
  K.cevapSay = K.cevapSay + 1;
}

}  // namespace gecikme
