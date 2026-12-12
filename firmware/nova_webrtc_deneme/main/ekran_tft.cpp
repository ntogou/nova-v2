// ST7735 (1,8", 160x128) sürücüsü ve çizim görevi. Pinler ve ayarlar nova_live/config.h'den (PIN_TFT_*,
// TFT_SPI_HZ). Açılış komutları Adafruit_ST7735 initR(INITR_BLACKTAB) + setRotation(1) ile aynı.
// Çizim nova_live/ekran.cpp: Nova'daki ekranın aynısı (durum, ses halkaları, altyazı).
#include "ekran_tft.h"

#include <math.h>
#include <string.h>

#include "../../nova_live/config.h"
#include "../../nova_live/ekran.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "kayit.h"
#include "rtc.h"
#include "ses.h"

namespace {

volatile bool wifiVar = false;
volatile int wifiRssiDbm = -100;

spi_device_handle_t spi = nullptr;
uint16_t *kare = nullptr, *onceki = nullptr;
uint8_t *satirTx = nullptr;          // DMA'lı iç RAM: bir satır (160 x 2 bayt)

const int NOVA_MAX = 640, KUL_MAX = 240, GECICI_MAX = 700;
char *novaBuf = nullptr, *kulBuf = nullptr, *gecici = nullptr;
char *aNova = nullptr, *aKul = nullptr;
int novaVurgu = -1;
bool sonKullanici = false;
portMUX_TYPE yaziKilit = portMUX_INITIALIZER_UNLOCKED;
volatile bool yaziDegisti = false;
volatile bool temizleIstek = false;

void komut(uint8_t c) {
  gpio_set_level((gpio_num_t)PIN_TFT_DC, 0);
  spi_transaction_t t = {};
  t.length = 8;
  t.tx_data[0] = c;
  t.flags = SPI_TRANS_USE_TXDATA;
  spi_device_polling_transmit(spi, &t);
}

void veri(const uint8_t *d, size_t n) {
  if (!n) return;
  gpio_set_level((gpio_num_t)PIN_TFT_DC, 1);
  spi_transaction_t t = {};
  t.length = n * 8;
  if (n <= 4) {
    memcpy(t.tx_data, d, n);
    t.flags = SPI_TRANS_USE_TXDATA;
  } else {
    t.tx_buffer = d;
  }
  spi_device_polling_transmit(spi, &t);
}

void komutVeri(uint8_t c, const uint8_t *d, size_t n) {
  komut(c);
  veri(d, n);
}

void bekle(int ms) { vTaskDelay(pdMS_TO_TICKS(ms)); }

void baslat() {
  gpio_set_level((gpio_num_t)PIN_TFT_RST, 1);
  bekle(5);
  gpio_set_level((gpio_num_t)PIN_TFT_RST, 0);
  bekle(20);
  gpio_set_level((gpio_num_t)PIN_TFT_RST, 1);
  bekle(150);
  // Rcmd1
  komut(0x01); bekle(150);                                   // SWRESET
  komut(0x11); bekle(500);                                   // SLPOUT
  { const uint8_t d[] = {0x01, 0x2C, 0x2D}; komutVeri(0xB1, d, 3); }
  { const uint8_t d[] = {0x01, 0x2C, 0x2D}; komutVeri(0xB2, d, 3); }
  { const uint8_t d[] = {0x01, 0x2C, 0x2D, 0x01, 0x2C, 0x2D}; komutVeri(0xB3, d, 6); }
  { const uint8_t d[] = {0x07}; komutVeri(0xB4, d, 1); }
  { const uint8_t d[] = {0xA2, 0x02, 0x84}; komutVeri(0xC0, d, 3); }
  { const uint8_t d[] = {0xC5}; komutVeri(0xC1, d, 1); }
  { const uint8_t d[] = {0x0A, 0x00}; komutVeri(0xC2, d, 2); }
  { const uint8_t d[] = {0x8A, 0x2A}; komutVeri(0xC3, d, 2); }
  { const uint8_t d[] = {0x8A, 0xEE}; komutVeri(0xC4, d, 2); }
  { const uint8_t d[] = {0x0E}; komutVeri(0xC5, d, 1); }
  komut(0x20);                                               // INVOFF
  { const uint8_t d[] = {0xC8}; komutVeri(0x36, d, 1); }
  { const uint8_t d[] = {0x05}; komutVeri(0x3A, d, 1); }     // 16 bit renk
  // Rcmd2red
  { const uint8_t d[] = {0x00, 0x00, 0x00, 0x7F}; komutVeri(0x2A, d, 4); }
  { const uint8_t d[] = {0x00, 0x00, 0x00, 0x9F}; komutVeri(0x2B, d, 4); }
  // Rcmd3
  { const uint8_t d[] = {0x02, 0x1c, 0x07, 0x12, 0x37, 0x32, 0x29, 0x2d, 0x29, 0x25, 0x2B, 0x39, 0x00, 0x01, 0x03, 0x10};
    komutVeri(0xE0, d, 16); }
  { const uint8_t d[] = {0x03, 0x1d, 0x07, 0x06, 0x2E, 0x2C, 0x29, 0x2D, 0x2E, 0x2E, 0x37, 0x3F, 0x00, 0x00, 0x02, 0x10};
    komutVeri(0xE1, d, 16); }
  komut(0x13); bekle(10);                                    // NORON
  komut(0x29); bekle(100);                                   // DISPON
  // BLACKTAB: MADCTL 0xC0; döndürme 1: MY | MV, RGB
  { const uint8_t d[] = {0xA0}; komutVeri(0x36, d, 1); }
}

void pencere(int x, int y, int w, int h) {
  uint8_t c[4] = {0, (uint8_t)x, 0, (uint8_t)(x + w - 1)};
  komutVeri(0x2A, c, 4);
  uint8_t r[4] = {0, (uint8_t)y, 0, (uint8_t)(y + h - 1)};
  komutVeri(0x2B, r, 4);
  komut(0x2C);
}

// Yalnızca değişen satır parçalarını yollar (Nova'daki gibi)
uint32_t gonder(bool hepsi) {
  uint32_t toplam = 0;
  const int W = ekran::GEN, H = ekran::YUK;
  for (int y = 0; y < H; y++) {
    const uint16_t *a = kare + y * W, *b = onceki + y * W;
    int bas = -1, son = -1;
    for (int x = 0; x < W; x++)
      if (hepsi || a[x] != b[x]) { if (bas < 0) bas = x; son = x; }
    if (bas < 0) continue;
    int w = son - bas + 1;
    for (int i = 0; i < w; i++) {                            // ekran büyük endian bekler
      uint16_t p = a[bas + i];
      satirTx[2 * i] = (uint8_t)(p >> 8);
      satirTx[2 * i + 1] = (uint8_t)p;
    }
    pencere(bas, y, w, 1);
    veri(satirTx, (size_t)w * 2);
    toplam += (uint32_t)w;
  }
  return toplam;
}

float seviye(uint32_t tepe) {
  float l = (log10f(1.0f + tepe) - 2.3f) / 2.0f;           // nova_live ui.cpp levelNorm
  return l < 0 ? 0 : (l > 1 ? 1 : l);
}

bool donanimKur() {
  gpio_config_t g = {};
  g.pin_bit_mask = (1ULL << PIN_TFT_DC) | (1ULL << PIN_TFT_RST) | (1ULL << PIN_TFT_BLK);
  g.mode = GPIO_MODE_OUTPUT;
  gpio_config(&g);
  gpio_set_level((gpio_num_t)PIN_TFT_BLK, 0);               // açılırken karışık görüntü görünmesin
  spi_bus_config_t b = {};
  b.mosi_io_num = PIN_TFT_MOSI;
  b.miso_io_num = -1;
  b.sclk_io_num = PIN_TFT_SCK;
  b.quadwp_io_num = -1;
  b.quadhd_io_num = -1;
  b.max_transfer_sz = ekran::GEN * 2 + 8;
  if (spi_bus_initialize(SPI2_HOST, &b, SPI_DMA_CH_AUTO) != ESP_OK) { kayitYaz("[ekran] HATA: SPI açılamadı"); return false; }
  spi_device_interface_config_t d = {};
  d.clock_speed_hz = TFT_SPI_HZ;
  d.mode = 0;
  d.spics_io_num = PIN_TFT_CS;
  d.queue_size = 2;
  if (spi_bus_add_device(SPI2_HOST, &d, &spi) != ESP_OK) { kayitYaz("[ekran] HATA: ekran SPI'a eklenemedi"); return false; }
  baslat();
  gpio_set_level((gpio_num_t)PIN_TFT_BLK, 1);
  kayitYaz("[ekran] ST7735 hazır (%u MHz SPI); Nova'nın ekran çizimi", (unsigned)(TFT_SPI_HZ / 1000000));
  return true;
}

// Ekranın kurulumu da bu görevde: SPI ya da ekran takılırsa programın geri kalanı (WiFi, WebRTC, ses) etkilenmez.
void ekranGorevi(void *) {
  if (!donanimKur()) { vTaskDeleteWithCaps(nullptr); return; }
  bool ilk = true;
  float mik = 0, hop = 0;
  int64_t bas = esp_timer_get_time();
  uint32_t kareN = 0, cizUs = 0, gonUs = 0;
  int64_t sonSatir = bas;
  for (;;) {
    int64_t simdi = esp_timer_get_time();
    RtcDurum r = rtcDurumu();
    bool konusuyor = r == RTC_ACIK && sesNovaKonusuyor();
    ekran::Veri v;
    if (!wifiVar) v.durum = ekran::WIFI;
    else if (r == RTC_BAGLANIYOR || r == RTC_KAPANIYOR) v.durum = ekran::BAGLANIYOR;
    else if (r == RTC_ACIK) v.durum = konusuyor ? ekran::KONUSUYOR : ekran::DINLIYOR;
    else v.durum = ekran::UYKU;
    v.t = ((simdi - bas) / 1000 % 3600000) / 1000.0f;
    float hm = v.durum == ekran::DINLIYOR ? seviye(sesMikTepeAl()) : 0;
    mik = hm > mik ? hm : mik * 0.82f;
    float hs = v.durum == ekran::KONUSUYOR ? seviye(sesHopTepeAl()) : 0;
    hop = hs > hop ? hs : hop * 0.85f;
    v.mik = mik;
    v.ses = hop;
    v.wifi = wifiVar;
    v.rssi = wifiRssiDbm;
    v.bootIpucu = v.durum == ekran::UYKU;     // uyandırma sözü yok: BOOT'a kısa basınca oturum açılır
    if (temizleIstek) {
      portENTER_CRITICAL(&yaziKilit);
      novaBuf[0] = kulBuf[0] = 0;
      novaVurgu = -1;
      sonKullanici = false;
      temizleIstek = false;
      portEXIT_CRITICAL(&yaziKilit);
    }
    portENTER_CRITICAL(&yaziKilit);
    strcpy(aNova, novaBuf);
    v.vurguBas = novaVurgu;
    strcpy(aKul, (v.durum == ekran::DINLIYOR && !sonKullanici) ? "" : kulBuf);
    portEXIT_CRITICAL(&yaziKilit);
    v.altyazi = aNova;
    v.kullanici = aKul;
    v.bildirim = v.durum == ekran::UYKU ? "WebRTC deneme" : "";
    v.etkinlik = "";
    int64_t t0 = esp_timer_get_time();
    ekran::ciz(kare, v);
    int64_t t1 = esp_timer_get_time();
    gonder(ilk);
    int64_t t2 = esp_timer_get_time();
    ilk = false;
    uint16_t *tak = onceki; onceki = kare; kare = tak;
    kareN++;
    cizUs += (uint32_t)(t1 - t0);
    gonUs += (uint32_t)(t2 - t1);
    if (simdi - sonSatir > 30000000) {                         // 30 sn'de bir
      kayitYaz("[ekran] çizim %.1f ms, gönderim %.1f ms, %.1f kare/sn", cizUs / 1000.0f / kareN, gonUs / 1000.0f / kareN,
               kareN * 1e6f / (float)(simdi - sonSatir));
      kareN = cizUs = gonUs = 0;
      sonSatir = simdi;
    }
    // Konuşurken/dinlerken ~12 kare/sn, boştayken ~4
    int bekleMs = (v.durum == ekran::DINLIYOR || v.durum == ekran::KONUSUYOR || v.durum == ekran::BAGLANIYOR) ? 80 : 250;
    vTaskDelay(pdMS_TO_TICKS(bekleMs));
  }
}

}  // namespace

void ekranYazi(int kim, const char *metin) {
  if (!novaBuf || !metin || !*metin) return;
  // ekran::ekle uzun sürebilir (kelime sınırında kırpma); kilit içinde kısa tutmak için önce geçiciye kopya yok:
  // yazılar en çok birkaç yüz bayt, kritik bölge birkaç on mikrosaniye.
  portENTER_CRITICAL(&yaziKilit);
  if (kim == 0) {
    if (!sonKullanici) kulBuf[0] = 0;
    ekran::ekle(kulBuf, KUL_MAX, metin, nullptr, gecici, GECICI_MAX);
    sonKullanici = true;
  } else {
    if (sonKullanici) { novaBuf[0] = 0; novaVurgu = -1; }    // yeni cevap
    ekran::ekle(novaBuf, NOVA_MAX, metin, &novaVurgu, gecici, GECICI_MAX);
    sonKullanici = false;
  }
  portEXIT_CRITICAL(&yaziKilit);
}

void ekranTemizle() { temizleIstek = true; }
void ekranAg(bool wifi, int rssi) { wifiVar = wifi; wifiRssiDbm = rssi; }

bool ekranBasla() {
  size_t boy = (size_t)ekran::GEN * ekran::YUK * 2;
  kare = (uint16_t *)heap_caps_calloc(1, boy, MALLOC_CAP_SPIRAM);
  onceki = (uint16_t *)heap_caps_calloc(1, boy, MALLOC_CAP_SPIRAM);
  satirTx = (uint8_t *)heap_caps_malloc(ekran::GEN * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
  novaBuf = (char *)heap_caps_calloc(1, NOVA_MAX + 1, MALLOC_CAP_SPIRAM);
  kulBuf = (char *)heap_caps_calloc(1, KUL_MAX + 1, MALLOC_CAP_SPIRAM);
  aNova = (char *)heap_caps_calloc(1, NOVA_MAX + 1, MALLOC_CAP_SPIRAM);
  aKul = (char *)heap_caps_calloc(1, KUL_MAX + 1, MALLOC_CAP_SPIRAM);
  gecici = (char *)heap_caps_calloc(1, GECICI_MAX, MALLOC_CAP_SPIRAM);
  if (!kare || !onceki || !satirTx || !novaBuf || !kulBuf || !aNova || !aKul || !gecici) {
    kayitYaz("[ekran] HATA: bellek ayrılamadı");
    return false;
  }
  if (xTaskCreatePinnedToCoreWithCaps(ekranGorevi, "ekran", 8 * 1024, nullptr, 2, nullptr, 0, MALLOC_CAP_SPIRAM) != pdPASS) {
    kayitYaz("[ekran] HATA: görev açılamadı");
    return false;
  }
  return true;
}
