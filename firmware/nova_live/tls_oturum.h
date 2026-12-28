// TLS oturumunu yeniden kullanan istemci (2.9.37): konuşma sunucusuna ikinci ve sonraki bağlantılar kısa el
// sıkışmayla açılır. İlk bağlantıda sunucunun verdiği bilet (TLS 1.2 session ticket) RAM'de saklanır; sonrakinde
// sunulur: sertifika zinciri doğrulaması ve anahtar değişimi (ESP32'de işin çoğu) ile bir gidiş dönüş atlanır.
// Bilet kabul edilmezse sunucu kendiliğinden tam el sıkışmaya döner. Biletle hata olursa bilet silinir, bir kez
// tam el sıkışmayla yeniden denenir. Güvenlik aynı: bileti yalnızca ilk bağlantıda doğrulanan sunucu açabilir.
//
// 2.9.39: bilet bütün istemciler için ortaktır (konuşma, not çıkarma, gündem hep aynı sunucu); yalnızca ağ görevinden
// kullanılır. TCP ya da DNS hatasında bilet silinmez. Yazma beklerken gelen ses PSRAM'deki depoya çekilir: okunmayan
// veri alım penceresini doldurunca sunucunun onayları da gelemiyor, bağlantı 15 sn sonra kopuyordu (22 Aralık ölçümü).
//
// Arduino'nun NetworkClientSecure'ü oturum vermeye izin vermiyor; "önce düz bağlan, sonra TLS" kipi (setPlainStart)
// TCP ile el sıkışmanın arasına girmeyi sağlıyor.
#pragma once
#include <NetworkClientSecure.h>
#include <string.h>
#include "psbuf.h"

class OturumluTls : public NetworkClientSecure {
 public:
  uint32_t tcpMs = 0, elMs = 0;       // son bağlantı: DNS + TCP, el sıkışma
  bool yenidenKullanildi = false;

  // biletSakla false: bu sunucunun bileti ortak bileti ezmez (hava durumu)
  bool baglan(const char *host, uint16_t port, uint32_t timeoutMs, bool biletSakla = true) {
    depoBas = depoN = 0;
    sakla = biletSakla;
    bool biletle = biletVar && !strcmp(host, biletHost);
    if (dene(host, port, timeoutMs, biletle)) return true;
    if (!biletle || !tcpOldu) return false;          // ağ hatası: bilet geçerli kalır
    biletSil();
    return dene(host, port, timeoutMs, false);
  }
  bool tcpKuruldu() const { return tcpOldu; }      // son denemede TCP açıldı mı (açılmadıysa hata ağdandır)
  // Elde bu kadar yeni bir bilet var mı
  static bool biletTaze(uint32_t enCokMs) { return biletVar && millis() - biletAt < enCokMs; }

  // Hepsini gönderir; limitMs boyunca hiç ilerleme olmazsa false (bağlantı kapatılır). Kütüphanenin yazması bağlantı
  // zaman aşımı (15 sn) kadar bekliyor ve bu sırada okumuyordu.
  bool yaz(const uint8_t *d, size_t n, uint32_t limitMs) {
    size_t off = 0;
    uint32_t t0 = millis();
    while (off < n) {
      if (!_connected) return false;
      size_t k = n - off > 4096 ? 4096 : n - off;
      int r = mbedtls_ssl_write(&sslclient->ssl_ctx, d + off, k);     // beklerse aynı veriyle yeniden çağrılır
      if (r > 0) { off += (size_t)r; t0 = millis(); continue; }
      if ((r < 0 && r != MBEDTLS_ERR_SSL_WANT_READ && r != MBEDTLS_ERR_SSL_WANT_WRITE) || millis() - t0 > limitMs) {
        sslclient->last_error = r;
        stop();
        return false;
      }
      depola();
      delay(2);
    }
    return true;
  }
  // Önce depodaki, sonra bağlantıdaki veri
  int gelen() { return depoN ? (int)depoN : available(); }
  int oku(uint8_t *b, size_t n) {
    if (!depoN) return read(b, n);
    if (n > depoN) n = depoN;
    memcpy(b, depo + depoBas, n);
    depoBas += n;
    depoN -= n;
    if (!depoN) depoBas = 0;
    return (int)n;
  }
  bool bagli() { return depoN || connected(); }
  void kapat() { stop(); depoBas = depoN = 0; }

 private:
  static const size_t DEPO_CAP = 256 * 1024;
  uint8_t *depo = nullptr;                  // yalnızca ilk takılmada ayrılır
  size_t depoBas = 0, depoN = 0;
  bool sakla = true, tcpOldu = false;
  static inline mbedtls_ssl_session bilet;
  static inline bool biletVar = false;
  static inline uint32_t biletAt = 0;
  static inline char biletHost[64] = "";

  void depola() {
    int k;
    while (_connected && (k = available()) > 0) {
      if (!psLazy(depo, DEPO_CAP)) return;
      if (depoBas && depoBas + depoN + (size_t)k > DEPO_CAP) { memmove(depo, depo + depoBas, depoN); depoBas = 0; }
      size_t yer = DEPO_CAP - depoBas - depoN;
      if (!yer) return;
      k = read(depo + depoBas + depoN, yer < (size_t)k ? yer : (size_t)k);
      if (k <= 0) return;
      depoN += (size_t)k;
    }
  }
  static void biletSil() {
    if (biletVar) mbedtls_ssl_session_free(&bilet);
    biletVar = false;
  }
  bool dene(const char *host, uint16_t port, uint32_t timeoutMs, bool biletle) {
    uint32_t t0 = millis();
    yenidenKullanildi = false;
    setPlainStart();
    bool ok = connect(host, port, (int32_t)timeoutMs);          // yalnızca TCP ve TLS ayarları
    _stillinPlainStart = false;
    tcpMs = millis() - t0;
    elMs = 0;
    tcpOldu = ok;
    if (!ok) return false;
    mbedtls_ssl_context *ssl = &sslclient->ssl_ctx;
    if (biletle) biletle = mbedtls_ssl_set_session(ssl, &bilet) == 0;
    t0 = millis();
    int ret = ssl_starttls_handshake(sslclient.get());
    elMs = millis() - t0;
    sslclient->last_error = ret;
    if (ret < 0) { stop(); return false; }
    // Yeni bilet (sunucu her seferinde yenisini verebilir). Ana anahtar aynıysa oturum yeniden kullanılmıştır.
    mbedtls_ssl_session yeni;
    mbedtls_ssl_session_init(&yeni);
    if (sakla && strlen(host) < sizeof(biletHost) && mbedtls_ssl_get_session(ssl, &yeni) == 0) {
      yenidenKullanildi = biletle && !memcmp(yeni.MBEDTLS_PRIVATE(master), bilet.MBEDTLS_PRIVATE(master),
                                             sizeof(yeni.MBEDTLS_PRIVATE(master)));
      biletSil();
      bilet = yeni;                   // sahiplik geçer (içindeki göstericiler)
      biletVar = true;
      biletAt = millis();
      strcpy(biletHost, host);
    } else {
      mbedtls_ssl_session_free(&yeni);
    }
    return true;
  }
};
