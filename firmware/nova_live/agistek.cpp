#include "agistek.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>

#ifndef NOVA_HOST_TEST
#include <Arduino.h>
#include "tls_oturum.h"
#include "esp_heap_caps.h"
#include "mbedtls/platform.h"
#include "config.h"
#endif

size_t chunkCoz(char *p, size_t len) {
  size_t r = 0, w = 0;
  while (r < len) {
    char *e = nullptr;
    unsigned long n = strtoul(p + r, &e, 16);
    if (e == p + r) break;
    const char *satirSonu = (const char *)memchr(p + r, '\n', len - r);
    if (!satirSonu) break;
    r = (size_t)(satirSonu - p) + 1;
    if (n == 0) break;
    if (r + n > len) n = len - r;                // eksik gelen son parça: olanı al
    memmove(p + w, p + r, n);
    w += n;
    r += n;
    if (r < len && p[r] == '\r') r++;
    if (r < len && p[r] == '\n') r++;
  }
  p[w] = 0;
  return w;
}

static bool basliktaVar(const char *bas, size_t basLen, const char *aranan) {
  size_t n = strlen(aranan);
  for (size_t i = 0; i + n <= basLen; i++) {
    size_t k = 0;
    while (k < n && tolower((unsigned char)bas[i + k]) == aranan[k]) k++;
    if (k == n) return true;
  }
  return false;
}

int httpAyir(char *ham, size_t len, char **govde, size_t *govdeLen) {
  *govde = ham + len;
  *govdeLen = 0;
  int kod = -1;
  if (len < 12 || strncmp(ham, "HTTP/", 5) != 0) return -1;
  const char *bosluk = (const char *)memchr(ham, ' ', len);
  if (!bosluk) return -1;
  kod = atoi(bosluk + 1);
  char *ayrac = strstr(ham, "\r\n\r\n");
  if (!ayrac) return kod;
  size_t basLen = (size_t)(ayrac - ham);
  char *g = ayrac + 4;
  size_t gl = len - (size_t)(g - ham);
  if (basliktaVar(ham, basLen, "transfer-encoding: chunked")) gl = chunkCoz(g, gl);
  *govde = g;
  *govdeLen = gl;
  return kod;
}

#ifndef NOVA_HOST_TEST
// ---------------------------------------------------------------- TLS yedeği (2.9.1)
// 22 Ekim 22:25: kart açılır açılmaz her bağlantı "SSL - Memory allocation failed" ile düştü (iç RAM boş
// 119 KB, en büyük blok 30 KB). Sabah aynı rakamlarla bağlanıyordu: sorun toplam yer değil, ikinci 16,7 KB'lık
// tampona yetecek ikinci bir bloğun olmaması.
namespace {
const size_t TLS_YEDEK_BAYT = 17 * 1024;
void *tlsYedek[2] = {nullptr, nullptr};
volatile bool tlsOturumda = false;
portMUX_TYPE tlsKilit = portMUX_INITIALIZER_UNLOCKED;
}

namespace {
volatile bool tlsPs = false;
void *tlsCalloc(size_t n, size_t boy) {
  void *p = heap_caps_calloc(n, boy, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return p ? p : heap_caps_calloc(n, boy, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}
void tlsFree(void *p) { heap_caps_free(p); }      // önceden iç RAM'den ayrılanı da bırakır
}

bool tlsPsramKur() {
  if (!heap_caps_get_free_size(MALLOC_CAP_SPIRAM)) return false;
  tlsPs = mbedtls_platform_set_calloc_free(tlsCalloc, tlsFree) == 0;
  if (tlsPs) tlsYedekBirak();
  return tlsPs;
}
bool tlsPsramda() { return tlsPs; }

namespace {
int tlsHataArt = 0;
void *icCalloc(size_t n, size_t boy) { return heap_caps_calloc(n, boy, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }
}
bool tlsSonuc(bool basarili) {
  if (!tlsPs) return false;
  if (basarili) { tlsHataArt = 0; return false; }
  if (++tlsHataArt < TLS_PSRAM_HATA_SINIRI) return false;
  mbedtls_platform_set_calloc_free(icCalloc, tlsFree);   // PSRAM'den ayrılanlar tlsFree ile yine bırakılır
  tlsPs = false;
  return true;
}

bool tlsYedekAl() {
  if (tlsPs) return true;                          // TLS PSRAM'de: yedek gerekmez
  if (tlsOturumda) return false;
  bool tamam = true;
  for (int i = 0; i < 2; i++) {
    portENTER_CRITICAL(&tlsKilit);
    bool bos = tlsYedek[i] == nullptr;
    portEXIT_CRITICAL(&tlsKilit);
    if (!bos) continue;
    void *p = heap_caps_malloc(TLS_YEDEK_BAYT, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!p) { tamam = false; continue; }
    portENTER_CRITICAL(&tlsKilit);
    if (!tlsYedek[i]) { tlsYedek[i] = p; p = nullptr; }
    portEXIT_CRITICAL(&tlsKilit);
    if (p) heap_caps_free(p);
  }
  return tamam;
}

void tlsYedekBirak() {
  void *p[2];
  portENTER_CRITICAL(&tlsKilit);
  p[0] = tlsYedek[0]; p[1] = tlsYedek[1];
  tlsYedek[0] = tlsYedek[1] = nullptr;
  portEXIT_CRITICAL(&tlsKilit);
  for (int i = 0; i < 2; i++) if (p[i]) heap_caps_free(p[i]);
}

void tlsYedekOturum(bool acik) { tlsOturumda = acik; }

int tlsBlokSay() {
  void *p[3] = {nullptr, nullptr, nullptr};
  int n = 0;
  for (; n < 3; n++) {
    p[n] = heap_caps_malloc(TLS_YEDEK_BAYT, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!p[n]) break;
  }
  for (int i = 0; i < 3; i++) if (p[i]) heap_caps_free(p[i]);
  return n;
}

bool (*httpsBekleme)() = nullptr;
static bool kesildi = false;
bool httpsKesildi() { return kesildi; }
static bool birak() { return kesildi = httpsBekleme && httpsBekleme(); }

static int httpsIstekIc(const char *host, const char *yontem, const char *yol, const char *ekBasliklar, const char *govde,
                        size_t govdeLen, char *buf, size_t cap, char **cevap, size_t *cevapLen, uint32_t zamanAsimiMs,
                        char *hata, size_t hcap) {
  OturumluTls c;
  kesildi = false;
  c.useBuiltinCACertBundle();
  c.setHandshakeTimeout(10);
  if (!c.baglan(host, 443, 10000, !strcmp(host, OPENAI_HOST))) {
    char e[100] = "";
    int kod = c.lastError(e, sizeof(e));
    snprintf(hata, hcap, "bağlanılamadı%s%s", e[0] ? ": " : "", e);
    if (!tlsAgHatasi(c.tcpKuruldu(), kod) && tlsSonuc(false)) {
      size_t o = strlen(hata);
      snprintf(hata + o, hcap - o, " (TLS PSRAM'de art arda kurulamadı: bu açılışta iç RAM düzenine dönüldü)");
    }
    return -1;
  }
  tlsSonuc(true);
  c.printf("%s %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: nova\r\nConnection: close\r\n", yontem, yol, host);
  if (ekBasliklar) c.print(ekBasliklar);
  if (govde) c.printf("Content-Length: %u\r\n", (unsigned)govdeLen);
  c.print("\r\n");
  for (size_t o = 0; govde && o < govdeLen;) {
    size_t w = c.write((const uint8_t *)govde + o, govdeLen - o > 1024 ? 1024 : govdeLen - o);
    if (!w) { c.stop(); snprintf(hata, hcap, "istek gönderilemedi"); return -1; }
    o += w;
  }
  size_t n = 0;
  uint32_t t0 = millis();
  while ((c.connected() || c.available()) && millis() - t0 < zamanAsimiMs) {
    if (!n && birak()) { c.stop(); snprintf(hata, hcap, "bırakıldı: Nova uyandırıldı"); return -1; }   // cevap başladıysa biter
    if (n >= cap - 1) { uint8_t at[256]; if (c.read(at, sizeof(at)) <= 0) delay(5); continue; }
    int k = c.read((uint8_t *)buf + n, cap - 1 - n);
    if (k > 0) n += (size_t)k;
    else delay(5);
  }
  c.stop();
  buf[n] = 0;
  int kod = httpAyir(buf, n, cevap, cevapLen);
  if (kod < 0) snprintf(hata, hcap, "cevap gelmedi (%u bayt)", (unsigned)n);
  return kod;
}

int httpsIstek(const char *host, const char *yontem, const char *yol, const char *ekBasliklar, const char *govde,
               size_t govdeLen, char *buf, size_t cap, char **cevap, size_t *cevapLen, uint32_t zamanAsimiMs,
               char *hata, size_t hcap) {
  tlsYedekBirak();                               // şifreli bağlantının iki tamponuna yer
  int kod = httpsIstekIc(host, yontem, yol, ekBasliklar, govde, govdeLen, buf, cap, cevap, cevapLen, zamanAsimiMs,
                         hata, hcap);
  tlsYedekAl();                                  // bağlantı kapandı (istemci yok edildi): yedeği geri al
  return kod;
}
#endif
