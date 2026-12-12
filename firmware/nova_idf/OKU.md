# nova_idf — Nova'nın ESP-IDF derlemesi (Aşama 1)

Kaynaklar `../nova_live`'dakilerle aynı; bu klasörde yalnızca ESP-IDF proje dosyaları var. Arduino çekirdeği
(3.3.12) burada bir ESP-IDF bileşeni. Davranış Arduino IDE derlemesiyle aynı; WebRTC yalnızca `NOVA_RTC=1` derlemesinde.

- Ayarlar `sdkconfig.defaults`'ta: Arduino 3.3.12'nin ESP32-S3 sdkconfig'i, üstüne kartın çeşidi (QIO flaş, OPI PSRAM),
  büyütülmüş lwIP (TCP penceresi 32768; artık elle derlenmiş liblwip.a gerekmiyor), `../nova_live/partitions.csv`.
- secrets.h ve kisisel.h yok: WiFi, anahtar, panel şifresi ve kişisel profil açılışta kartın NVS'inden okunur
  (`../nova_live/kimlik.h`). Onları NVS'e Arduino IDE'den derlenen 2.9.17 ve sonrası yazıyor.
- Derleme (Linux/WSL, ESP-IDF v5.5.5): `../derleme_araclari/idf_nova/kur.sh` bileşenleri bir kez kurar, sonra
  `NOVA_BILESEN=... ./derle.sh` → `nova_<sürüm>_idf.bin`. Kart panelinden "Yazılım yükle" ile yüklenir.
- Kablosuz yüklenen yazılım WiFi'ye bağlanıp panel açılana kadar deneme kipinde; o ana kadar kart yeniden başlarsa
  önyükleyici eski yazılıma döner.

## Ölçüm derlemeleri (Aşama 1 Adım 8, 28 Kasım)

- `NOVA_RTC=1 ./derle.sh`: **WebRTC derlemesi** (Aşama 4, 2.9.20'den beri; `build_rtc/`, `nova_<sürüm>_idf_rtc.bin`).
  Konuşma WebRTC'den: `../nova_live/tasima_rtc.cpp` (POST /v1/live/sessions + SDP, ICE-lite, DTLS, `oai-events` veri
  kanalı, Opus 16 kHz giden / 24 kHz gelen). Yedeği yok: WebSocket için `nova_<sürüm>_idf.bin` yüklenir.
  Sabit iç RAM: WebSocket derlemesinden +8,4 KB. Kayıtta `[rtc]` satırları (bağlanmanın adımları ms ile,
  30 sn'de bir ve oturum sonunda paket, Opus süresi, taşma).
- `NOVA_PSRAMBSS=1 ./derle.sh`: aday ayar (`sdkconfig.defaults.psrambss`). WiFi ve lwIP'nin sabit değişkenleri
  PSRAM'e (Espressif'in desteklediği ayar): iç RAM (sabit) −15 KB. Kartta ağ hızı ve kararlılık ölçülmeden açılmaz.
- İkisi birlikte: iç RAM −14,4 KB (WebRTC'nin 5,6 KB'ı da PSRAM'e, `main/rtc_psram.lf`).
