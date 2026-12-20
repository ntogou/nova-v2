# Derleme ve deneme araçları (Linux)

Betikler temiz bir Linux ortamını kurar. Arduino ve Espressif sunucularına erişim gerekmez; her şey GitHub'dan alınır.

## arduino/ — nova_live'ı derlemek (2.9.9)

- `kur.sh [klasör]`: arduino-cli 1.3.1, esp32 çekirdeği 3.3.12 (yalnızca ESP32-S3 araçları), Adafruit ST7735/GFX/BusIO,
  Arduino'nun ctags'i. İndirme ~560 MB, birkaç dakika.
- `derle.sh <nova_live klasörü> [çıktı]`: kartın Arduino ayarlarıyla derler. Ayarlar: (QIO 80 MHz, 16 MB, OPI PSRAM, özel bölüm tablosu,
  USB hwcdc). `secrets.h` ve `kisisel.h` kopyalanmaz; yerlerine `.example.h` dosyaları konur.
- **Çıkan .bin karta yüklenmez:** içinde sahte anahtar var, lwIP de Arduino'nun hazır kütüphanesi (TCP penceresi
  5,7 KB; karttakinde 32 KB). Yalnızca "derleniyor mu, uyarı var mı" denetimi için.
- `heynova_model.c` (uyandırma modeli, 1,7 MB) nova_live klasöründe olmalı; yoksa bağlama hatası verir.

## idf/ — WebRTC deneme programı (`firmware/nova_webrtc_deneme`)

- `kur.sh [klasör]`: ESP-IDF v5.5.5, `esp_peer` 1.5.8 (esp-webrtc-solution), `esp_audio_codec` ve `esp_libsrtp`
  (esp-adf-libs), `mdns` (esp-protocols). Registry olmadığı için `esp_peer`'in CMake'ine `esp_libsrtp` bağımlılığı
  elle eklenir (`esp_peer_srtp.patch`). Betik baştan sona yeniden koşulmadı.
- Derleme: `cd firmware/nova_webrtc_deneme && bash -c '. <idf>/env.sh; export NOVA_RTC_BILESEN=<idf>/bilesen IDF_COMPONENT_MANAGER=0; idf.py build'`

## qemu/ — deneme programını emülatörde açmak

- `calistir.sh [süre sn]`: QEMU'ya özel derleme (DIO, donanım şifreleme kapalı: `sdkconfig.qemu`), sahte kimlikle
  NVS (`nvs_sahte.csv`), geçerli otadata, sonra Espressif QEMU 9.2.2 (esp32s3, 8 MB sekizli PSRAM).
- Gösterdiği: açılış, PSRAM, NVS'ten kimlik, Opus kodlayıcı, WiFi kurulumu. Ağ yok: POST, ICE, DTLS denenemez.
- Bilinen QEMU sorunları: Arduino önyükleyicisi ve QIO çöküyor; donanım AES/GDMA asılıyor; boş otadata'da QEMU
  çöküyor (betik geçerli bir kayıt yazıyor).

## panel_test/ — panel sayfasını tarayıcısız denemek

- `npm install` sonra `node panel_dene.js ../../nova_tools/panel.html` ve `node panel_teshis.js ../../nova_tools/panel.html`.
  jsdom ile sayfayı açar, düğmelerin doğru istekleri yolladığını denetler; `SONUC: GECTI` yazmalı.

## nova_idf derlemesi

- `idf_nova/kur.sh <hedef> <Adafruit kütüphaneleri> <esp32s3-libs>`: yerel kurulum yoksa Adafruit kütüphaneleri GitHub'dan
  (BusIO 1.17.4, GFX 2.0.0, ST7735 1.12.0) ve `esp_new_jpeg` 1.0.2 esp-adf-libs 7162d32'den (`esp_new_jpeg/lib/esp32s3`)
  alınıp aynı düzende verilebilir (2.9.34'te böyle yapıldı).
- `nova_idf/main/kimlik/secrets.h` depoda; içinde gerçek değer yok: `NOVA_KIMLIK_NVS` tanımlar ve
  `WIFI_SSID`, `WIFI_PASS`, `OPENAI_API_KEY`, `OTA_PASS`'ı `kimlik*()` çağrılarına bağlar (`kimlik.h`).

## Masaüstü testleri

`firmware/tests/nova_live_masaustu/build.sh` (g++ yeter), sonra `./t_wake`, `./t_arac`, `./t_echo`, `./t_ekran`.
Dördü de `SONUC: GECTI` yazmalı. 2.9.34'ten beri `./t_g711 <vektör klasörü>` da (G.711, başvuru
vektörleriyle bayt bayt) ve `NOVA_BILESEN` ayarlıysa `./t_mww`. Panelin EES475 kartı: `node panel_test/panel_ees.js ../nova_tools/panel.html`.
