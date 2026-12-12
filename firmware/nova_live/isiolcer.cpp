#include "isiolcer.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

// ---------------------------------------------------------------- yayın paketini çözme (masaüstünde sınanır)
static int16_t le16s(const uint8_t *p) { return (int16_t)(p[0] | (p[1] << 8)); }
static uint16_t le16u(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static int16_t be16s(const uint8_t *p) { return (int16_t)((p[0] << 8) | p[1]); }
static uint16_t be16u(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }

// BTHome v2 nesnelerinin veri boyu (bthome.io biçim tablosu). Bilinmeyen nesnede -1: paketin geri kalanı
// okunamaz (boyu bilinmiyor), o ana kadar okunanlar kullanılır.
static int bthomeBoy(uint8_t id) {
  if (id <= 0x01) return 1;
  if (id == 0x02 || id == 0x03) return 2;
  if (id == 0x04 || id == 0x05) return 3;
  if (id >= 0x06 && id <= 0x08) return 2;
  if (id == 0x09) return 1;
  if (id == 0x0A || id == 0x0B) return 3;
  if (id >= 0x0C && id <= 0x0E) return 2;
  if (id >= 0x0F && id <= 0x11) return 1;
  if (id >= 0x12 && id <= 0x14) return 2;
  if (id >= 0x15 && id <= 0x2F) return 1;
  if (id == 0x3A) return 1;
  if (id == 0x3C || id == 0x3D) return 2;
  if (id == 0x3E) return 4;
  if (id >= 0x3F && id <= 0x41) return 2;
  if (id == 0x42) return 3;
  if (id >= 0x43 && id <= 0x45) return 2;
  if (id == 0x46) return 1;
  if (id >= 0x47 && id <= 0x4A) return 2;
  if (id == 0x4B) return 3;
  if (id >= 0x4C && id <= 0x50) return 4;
  if (id == 0x51 || id == 0x52) return 2;
  return -1;
}

static bool bthomeCoz(const uint8_t *p, size_t n, IsiOkuma &o, const char **durum) {
  if (n < 1) return false;
  uint8_t bilgi = p[0];
  if ((bilgi >> 5) != 2) return false;            // yalnızca BTHome v2
  if (bilgi & 0x01) {                             // şifreli: anahtarsız okunamaz
    if (durum) *durum = "şifreli";
    return false;
  }
  bool okundu = false;
  size_t i = 1;
  while (i < n) {
    uint8_t id = p[i++];
    int boy = bthomeBoy(id);
    if (boy < 0 || i + (size_t)boy > n) break;
    const uint8_t *v = p + i;
    switch (id) {
      case 0x01: o.pil = v[0]; okundu = true; break;
      case 0x02: o.sicaklik = le16s(v) / 100.0f; okundu = true; break;
      case 0x03: o.nem = le16u(v) / 100.0f; okundu = true; break;
      case 0x0C: o.pilMv = le16u(v); okundu = true; break;
      case 0x2E: o.nem = v[0]; okundu = true; break;
      case 0x45: o.sicaklik = le16s(v) / 10.0f; okundu = true; break;
    }
    i += (size_t)boy;
  }
  if (okundu) o.bicim = "BTHome v2";
  return okundu;
}

bool isiolcerCoz(const uint8_t *adv, size_t len, const uint8_t macLe[6], int rssi, IsiOkuma &out, const char **durum) {
  bool okundu = false;
  for (size_t i = 0; i + 1 < len;) {
    uint8_t boy = adv[i];
    if (boy == 0 || i + 1 + boy > len) break;
    uint8_t tur = adv[i + 1];
    const uint8_t *d = adv + i + 2;
    size_t n = (size_t)boy - 1;
    if (tur == 0x16 && n >= 2) {                  // 16 bitlik UUID'li servis verisi
      uint16_t uuid = le16u(d);
      const uint8_t *p = d + 2;
      size_t m = n - 2;
      if (uuid == 0xFCD2) {
        okundu |= bthomeCoz(p, m, out, durum);
      } else if (uuid == 0x181A && m == 15) {     // pvvx custom: MAC(6, ters) sıc(0,01) nem(0,01) mV pil% sayaç bayrak
        out.sicaklik = le16s(p + 6) / 100.0f;
        out.nem = le16u(p + 8) / 100.0f;
        out.pilMv = le16u(p + 10);
        out.pil = p[12];
        out.bicim = "pvvx";
        okundu = true;
      } else if (uuid == 0x181A && m == 13) {     // ATC1441: MAC(6) sıc(0,1, büyük uçlu) nem% pil% mV(büyük uçlu) sayaç
        out.sicaklik = be16s(p + 6) / 10.0f;
        out.nem = p[8];
        out.pil = p[9];
        out.pilMv = be16u(p + 10);
        out.bicim = "ATC1441";
        okundu = true;
      } else if (uuid == 0xFE95 && m >= 4) {      // Xiaomi MiBeacon; ürün 0x055B = LYWSD03MMC
        if (le16u(p + 2) == 0x055B && durum) *durum = "stok";
      }
    }
    i += 1 + boy;
  }
  if (okundu) {
    for (int k = 0; k < 6; k++) out.mac[k] = macLe[5 - k];
    out.rssi = rssi;
    out.var = !isnan(out.sicaklik) && !isnan(out.nem);
  }
  return okundu;
}

size_t isiolcerYazi(const IsiOkuma &o, char *out, size_t cap) {
  if (!cap) return 0;
  out[0] = 0;
  if (!o.var) return 0;
  int n = snprintf(out, cap, "%.1f°C, nem %%%.0f", o.sicaklik, o.nem);
  if (n > 0 && (size_t)n < cap && o.pil >= 0) n += snprintf(out + n, cap - n, ", ölçer pili %%%d", o.pil);
  if (n > 0 && (size_t)n < cap && o.pilMv > 0) n += snprintf(out + n, cap - n, " (%.2f V)", o.pilMv / 1000.0f);
  return n > 0 ? ((size_t)n < cap ? (size_t)n : cap - 1) : 0;
}

#if !defined(NOVA_HOST_TEST)
#include "config.h"
#endif
#if !defined(NOVA_HOST_TEST) && ISIOLCER_ACIK
// ---------------------------------------------------------------- Bluetooth ile tarama (kartta)
#include <Arduino.h>
#include "freertos/semphr.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"

// Arduino çekirdeği açılışta Bluetooth'un belleğini, kullanılmıyorsa sisteme geri verir; geri verilen
// bellekle Bluetooth bir daha kurulamaz. Bu işlev "kullanılıyor" der, bellek ayrılmış kalır.
bool bleInUse() { return true; }

namespace {
const int YUVA = 4;                               // aynı taramada en çok bu kadar farklı ölçer
IsiOkuma yuva[YUVA];
uint8_t yuvaMac[YUVA][6];
int yuvaN = 0;
const char *durumBilgi = nullptr;                 // okunamayan ölçer görüldüyse sebebi
SemaphoreHandle_t bitti = nullptr;
uint32_t sure = 0;
volatile int hata = 0;

int gapOlay(struct ble_gap_event *e, void *) {
  if (e->type == BLE_GAP_EVENT_DISC) {
    IsiOkuma o;
    const char *d = nullptr;
    const uint8_t *mac = e->disc.addr.val;
    int k = 0;
    for (; k < yuvaN; k++) if (!memcmp(yuvaMac[k], mac, 6)) break;
    if (k < yuvaN) o = yuva[k];                   // aynı ölçerin önceki paketiyle birleştir (BTHome parça parça gelebilir)
    if (isiolcerCoz(e->disc.data, e->disc.length_data, mac, e->disc.rssi, o, &d)) {
      if (k == yuvaN && yuvaN < YUVA) { memcpy(yuvaMac[yuvaN], mac, 6); yuvaN++; }
      if (k < yuvaN) yuva[k] = o;
    } else if (d) {
      durumBilgi = d;
    }
  } else if (e->type == BLE_GAP_EVENT_DISC_COMPLETE) {
    if (bitti) xSemaphoreGive(bitti);
  }
  return 0;
}

void senkron() {
  struct ble_gap_disc_params p;
  memset(&p, 0, sizeof(p));
  p.passive = 1;                                  // yalnızca dinle, ölçere soru sorma
  p.filter_duplicates = 0;                        // aynı ölçerin her paketi gelsin (değerler değişir)
  p.itvl = 160;                                   // 100 ms (0,625 ms birimi)
  p.window = 96;                                  // 60 ms: WiFi'ye de zaman kalsın
  int rc = ble_gap_disc(BLE_OWN_ADDR_PUBLIC, (int32_t)sure, &p, gapOlay, nullptr);
  if (rc) {
    hata = rc;
    if (bitti) xSemaphoreGive(bitti);
  }
}

void sifirlandi(int sebep) { hata = 1000 + sebep; }

void hostGorevi(void *) {
  nimble_port_run();                              // nimble_port_stop() çağrılınca döner
  nimble_port_freertos_deinit();
}
}  // namespace

bool isiolcerTara(uint32_t sureMs, IsiOkuma &out, char *rapor, size_t cap) {
  yuvaN = 0;
  durumBilgi = nullptr;
  hata = 0;
  sure = sureMs;
  if (!bitti) bitti = xSemaphoreCreateBinary();
  if (!bitti) { snprintf(rapor, cap, "bellek yok (semafor)"); return false; }
  xSemaphoreTake(bitti, 0);
  esp_err_t e = nimble_port_init();
  if (e != ESP_OK) {
    snprintf(rapor, cap, "Bluetooth kurulamadı (hata %d)", (int)e);
    return false;
  }
  ble_hs_cfg.sync_cb = senkron;
  ble_hs_cfg.reset_cb = sifirlandi;
  nimble_port_freertos_init(hostGorevi);
  bool zamaninda = xSemaphoreTake(bitti, pdMS_TO_TICKS(sureMs + 3000)) == pdTRUE;
  if (!zamaninda) ble_gap_disc_cancel();
  nimble_port_stop();
  nimble_port_deinit();

  int en = -1;
  for (int k = 0; k < yuvaN; k++)
    if (yuva[k].var && (en < 0 || yuva[k].rssi > yuva[en].rssi)) en = k;
  if (en >= 0) {
    out = yuva[en];
    char y[96];
    isiolcerYazi(out, y, sizeof(y));
    snprintf(rapor, cap, "%s | %02X:%02X:%02X:%02X:%02X:%02X, %s, sinyal %d dBm%s", y, out.mac[0], out.mac[1], out.mac[2],
             out.mac[3], out.mac[4], out.mac[5], out.bicim, out.rssi, yuvaN > 1 ? " (birden çok ölçer var, en güçlüsü)" : "");
    return true;
  }
  if (hata)
    snprintf(rapor, cap, "tarama başlatılamadı (hata %d)", hata);
  else if (durumBilgi && !strcmp(durumBilgi, "stok"))
    snprintf(rapor, cap, "ölçer görüldü ama Xiaomi'nin kendi yazılımında: değerler şifreli, okunamıyor (pvvx yazılımı yüklenmeli)");
  else if (durumBilgi)
    snprintf(rapor, cap, "ölçer görüldü ama yayını şifreli: pvvx ayarlarında şifrelemeyi kapat");
  else
    snprintf(rapor, cap, "ölçer bulunamadı (%u sn dinlendi)", (unsigned)(sureMs / 1000));
  return false;
}
#endif
