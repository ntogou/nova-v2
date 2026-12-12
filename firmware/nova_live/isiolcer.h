// Oda ısı ölçeri (2.9.4): Xiaomi LYWSD03MMC'nin Bluetooth (BLE) yayınlarını dinler.
//
// Ölçer bağlantı kurulmadan, birkaç saniyede bir havaya küçük bir paket yayar; Nova bağlanmaz, yalnızca
// dinler (pasif tarama). Okunan biçimler:
//   - BTHome v2 (UUID 0xFCD2): pvvx yazılımının 4.5'ten beri varsayılanı, 6.0'dan sonra tek biçimi.
//   - pvvx "custom" (UUID 0x181A, 15 bayt) ve ATC1441 (UUID 0x181A, 13 bayt): eski pvvx/ATC biçimleri.
//   - Xiaomi'nin kendi yazılımı (MiBeacon, UUID 0xFE95): değerler şifreli; okunamaz, yalnızca "stok yazılım" denir.
// Şifreli BTHome da okunmaz (pvvx ayarında şifreleme kapalı olmalı).
//
// İç RAM: Bluetooth yığını (NimBLE) yalnızca tarama sırasında kurulur, sonra tamamen kaldırılır. Tarama
// ağ görevinde, uyandırma motoru kalkmışken yapılır (nova_live.ino, isiolcerAdimi).
#pragma once
#include <math.h>
#include <stdint.h>
#include <stddef.h>

struct IsiOkuma {
  bool var = false;          // sıcaklık ve nem okundu
  float sicaklik = NAN;      // °C (okunmadıysa NAN)
  float nem = NAN;           // % (okunmadıysa NAN)
  int pil = -1;              // %, bilinmiyorsa -1
  int pilMv = -1;            // mV, bilinmiyorsa -1
  int rssi = 0;              // dBm
  uint8_t mac[6] = {0};      // yazıldığı sırayla (ilk bayt en anlamlı): A4:C1:38:...
  const char *bicim = "";    // "BTHome v2", "pvvx", "ATC1441"
};

// Bir yayın paketini çözer (masaüstünde sınanır). mac: NimBLE'ın verdiği sırada (ilk bayt en az anlamlı).
// Değer okunduysa true. Okunamayan ama tanınan bir ölçer görüldüyse *durum'a sebebi yazılır
// ("stok", "şifreli"); tanınmayan paketlerde *durum'a dokunulmaz.
bool isiolcerCoz(const uint8_t *adv, size_t len, const uint8_t macLe[6], int rssi, IsiOkuma &out, const char **durum);

// Okumanın tek satırlık hali: "22.4°C, nem %55, ölçer pili %87 (3.02 V)"
size_t isiolcerYazi(const IsiOkuma &o, char *out, size_t cap);

#ifndef NOVA_HOST_TEST
// Bluetooth'u kurar, sureMs boyunca dinler, kaldırır (sureMs + ~0,5 sn sürer). En güçlü sinyalli ölçerin
// okuması out'a yazılır. rapor: tek satırlık sonuç ya da hata. false: Bluetooth kurulamadı ya da ölçer yok.
bool isiolcerTara(uint32_t sureMs, IsiOkuma &out, char *rapor, size_t cap);
#endif
