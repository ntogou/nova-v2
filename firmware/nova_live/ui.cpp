// Nova V2 — ekran arayüzü (160x128 yatay, A · Bakır Çekirdek)
//
// Çizim ekran.cpp'de ve donanımdan bağımsız. Burası her karede veriyi toplar (durum, ses seviyeleri,
// yazılar, saat, pil), kareyi PSRAM'deki tampona çizdirir, bir önceki kareyle karşılaştırır ve
// yalnızca değişen piksel aralıklarını ekrana yollar. Uykuda kare hızı düşer.
#include "ui.h"
#include "audio.h"
#include "ekran.h"
#include "link.h"
#include "netlog.h"
#include "hafiza.h"
#include "psbuf.h"
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <time.h>
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#if UI_SPI_DMA
#include "driver/spi_master.h"
#include "soc/gpio_reg.h"
#endif

#define SCR_W ekran::GEN
#define SCR_H ekran::YUK
#define MSJ_N 8               // konuşma ekranında tutulan söz sayısı (2.9.15)
#define MSJ_MAX 320           // bir sözün en çok uzunluğu (bayt, UTF-8; dolunca baştan kırpılır)
#define KUL_EK_MS 2500        // kullanıcının sözüne bu süre içinde gelen parça aynı söze eklenir
#define NOT_MAX 120           // kısa not ("Mikrofon tamam.")
#define NOT_MS 8000           // not uykuda ve dinlerken bu kadar görünür
#define ETKINLIK_MS 3000      // araç etiketi bu kadar görünür
#define UYKU_FPS 5
#define BOSLUK 12             // satırdaki iki değişik parça arası bundan kısaysa tek parça yollanır

// Adafruit sürücüsü yalnızca açılışta (panelin kurulum komutları, döndürme). Kayma (_xstart/_ystart) DMA yolunda
// pencere adreslerine eklenir; o alanlar korumalı olduğu için alt sınıf.
class NovaTft : public Adafruit_ST7735 {
 public:
  using Adafruit_ST7735::Adafruit_ST7735;
  int16_t xKayma() const { return _xstart; }
  int16_t yKayma() const { return _ystart; }
};
static NovaTft tft(&SPI, PIN_TFT_CS, PIN_TFT_DC, PIN_TFT_RST);
static uint16_t *kare = nullptr, *onceki = nullptr;     // SCR_W*SCR_H, PSRAM
static SemaphoreHandle_t mux = nullptr;
static TaskHandle_t uiH = nullptr;

static volatile UiState state = UI_BOOT;
static volatile int brightness = DEFAULT_BRIGHTNESS;
static volatile int otaPct = 0;
static volatile bool wifiUp = false;
static volatile int wifiRssi = -100;
static volatile bool bootIpucu = true;     // uyandırma motoru kurulana kadar BOOT
static volatile uint32_t arkaBas = 0;

// mux ile korunan yazılar (büyükleri PSRAM'de: iç RAM şifreli bağlantıya kalsın)
// Konuşma (2.9.15): son MSJ_N söz, eskiden yeniye (halka). Nova'nın sözü sesle birlikte gelir (link.cpp
// altyazı kuyruğu), kullanıcınınki yazıya döküldükçe. Üst üste konuşmada sözler geliş sırasıyla dizilir.
struct UiMesaj { uint8_t kim; char s[MSJ_MAX + 1]; };
static UiMesaj *msj = nullptr;         // MSJ_N
static int msjBas = 0, msjAdet = 0;    // halkanın en eskisi ve doluluğu
static uint32_t sonKulMs = 0;          // kullanıcının son parçasının geldiği an
static UiMesaj *aMsj = nullptr;        // ekran görevinin kopyası (MSJ_N)
static char notBuf[NOT_MAX] = "";
static uint32_t notAt = 0;
static char havaBuf[40] = "";
static char etkinlikBuf[40] = "";
static uint32_t etkinlikAt = 0;
static char *gecici = nullptr;         // GECICI_MAX: temizlenen yazı (mux altında)
#define GECICI_MAX 1024

static volatile float batV = 0.0f;
static volatile bool batLow = false;

// kayıt için ölçümler (üstel ortalama)
static volatile float olcCiz = 0, olcGonder = 0, olcPiksel = 0, olcFps = 0;
// 2.9.29: çizimin bölümleri (üstel ortalama), pencere sayısı, son kayıt satırından beri en kötüler
static volatile float olcZemin = 0, olcSekil = 0, olcYazi = 0, olcPencere = 0, olcSerit = 0;
static volatile uint32_t donemAra = 0, donemCiz = 0, donemGonder = 0, donemTakilma = 0;   // ms, ms, ms, adet
#define TAKILMA_LOG_MS 300    // bundan uzun kare arası kayda hemen yazılır (en çok 2 sn'de bir)

// ---------- dışarıya açık ----------
static volatile bool ledOverride = false;
static float ledR = 0, ledG = 0, ledB = 0;
static int lastLedR = -1, lastLedG = -1, lastLedB = -1;
void uiSetState(UiState s) { state = s; }
// Durum LED'ini geçici olarak başka bir işe verir (mikrofon arıza bulma kipi).
void uiLedOverride(int r, int g, int b) {
#if PIN_RGB_LED >= 0
  ledOverride = true;
  rgbLedWrite(PIN_RGB_LED, r, g, b);
#endif
}
void uiLedRelease() {
  lastLedR = -1;
  ledOverride = false;
}
UiState uiGetState() { return state; }
void uiSetOta(int percent) { otaPct = percent; }
void uiSetBootHint(bool on) { bootIpucu = on; }
void uiSetLink(bool up, int rssi) { wifiUp = up; wifiRssi = rssi; }
void uiSetArkaModel(uint32_t basladiMs) { arkaBas = basladiMs; }

static void kopyala(char *dst, size_t cap, const char *src) {
  size_t n = src ? strlen(src) : 0;
  if (n >= cap) {
    n = cap - 1;
    while (n > 0 && ((uint8_t)src[n] & 0xC0) == 0x80) n--;   // UTF-8 harfi ortadan bölme
  }
  if (n) memcpy(dst, src, n);
  dst[n] = 0;
}

void uiSetHava(const char *kisa) {
  if (!mux) return;
  xSemaphoreTake(mux, portMAX_DELAY);
  kopyala(havaBuf, sizeof(havaBuf), kisa);
  xSemaphoreGive(mux);
}

void uiSetEtkinlik(const char *etiket) {
  if (!mux) return;
  xSemaphoreTake(mux, portMAX_DELAY);
  kopyala(etkinlikBuf, sizeof(etkinlikBuf), etiket);
  etkinlikAt = millis() | 1;
  xSemaphoreGive(mux);
}

static void applyBacklight(int percent) {
  percent = constrain(percent, 0, 100);
  // Göze doğrusal gelsin diye karesel eğri
  uint32_t duty = (uint32_t)percent * percent * 255 / 10000;
  if (percent > 0 && duty < 6) duty = 6;
  ledcWrite(PIN_TFT_BLK, duty);
}

void uiSetBrightness(int percent) {
  brightness = constrain(percent, 0, 100);
  applyBacklight(brightness);
}
int uiGetBrightness() { return brightness; }
void uiScreenOff() { applyBacklight(0); }

float batVolts() { return batV; }
bool batIsLow() { return batLow; }

int batPercent() {
  float v = batV;
  if (v < BAT_VALID_MIN_V) return -1;
  // Li-ion boşalma eğrisi (yaklaşık)
  static const float tv[] = {3.20f, 3.50f, 3.62f, 3.70f, 3.75f, 3.80f, 3.85f, 3.92f, 4.00f, 4.10f, 4.20f};
  static const int   tp[] = {0,     10,    20,    30,    40,    50,    60,    70,    80,    90,    100};
  if (v <= tv[0]) return 0;
  for (int i = 1; i < 11; i++) {
    if (v <= tv[i]) return tp[i - 1] + (int)((v - tv[i - 1]) / (tv[i] - tv[i - 1]) * (tp[i] - tp[i - 1]));
  }
  return 100;
}

// ---------- yazılar ----------
static UiMesaj &msjAt(int i) { return msj[(msjBas + i) % MSJ_N]; }   // i: 0 en eski
static UiMesaj &msjYeni(uint8_t kim) {
  if (msjAdet == MSJ_N) { msjBas = (msjBas + 1) % MSJ_N; msjAdet--; }   // en eskisi düşer
  UiMesaj &m = msjAt(msjAdet++);
  m.kim = kim;
  m.s[0] = 0;
  return m;
}

// who: "user" ya da "nova". fresh: yeni bir şey başlıyor (Nova için kısa sistem notu, kullanıcı için yazılı soru).
void uiText(const char *who, const char *text, bool fresh) {
  if (!mux || !text || !msj) return;
  xSemaphoreTake(mux, portMAX_DELAY);
  uint32_t simdi = millis();
  bool kullanici = who && strcmp(who, "user") == 0;
  if (!kullanici && fresh) {
    // Sistem notu ("Mikrofon tamam."): konuşmaya karışmaz, bir süre en alttaki gri satırda görünür
    ekran::temizle(text, notBuf, sizeof(notBuf), true);
    notAt = simdi | 1;
  } else if (kullanici) {
    // Nova konuşmaya başladıktan hemen sonra gelen gecikmeli hece ("Sel" + "am") aynı sözün devamıdır
    int son = -1;
    for (int i = msjAdet - 1; i >= 0; i--) if (msjAt(i).kim == 0) { son = i; break; }
    UiMesaj &m = (!fresh && son >= 0 && (uint32_t)(simdi - sonKulMs) < KUL_EK_MS) ? msjAt(son) : msjYeni(0);
    ekran::ekle(m.s, MSJ_MAX, text, nullptr, gecici, GECICI_MAX);
    sonKulMs = simdi;
  } else {
    UiMesaj &m = (msjAdet && msjAt(msjAdet - 1).kim == 1) ? msjAt(msjAdet - 1) : msjYeni(1);
    ekran::ekle(m.s, MSJ_MAX, text, nullptr, gecici, GECICI_MAX);
  }
  xSemaphoreGive(mux);
}

void uiClearText() {
  if (!mux || !msj) return;
  xSemaphoreTake(mux, portMAX_DELAY);
  msjBas = msjAdet = 0;
  sonKulMs = 0;
  notAt = 0;
  xSemaphoreGive(mux);
}

// ---------- çizim ----------
static float levelNorm(uint16_t peak) {
  // ~140 -> 0, ~1400 -> 0.5, ~12500 -> 1 (dış kabuğun akıcı ses tepkisi için)
  float l = (log10f(1.0f + peak) - 2.15f) / 1.95f;
  return l < 0 ? 0 : (l > 1 ? 1 : l);
}

static ekran::Durum ekranDurumu(UiState s) {
  switch (s) {
    case UI_BOOT:   return ekran::ACILIS;
    case UI_WIFI:   return ekran::WIFI;
    case UI_SERVER: return ekran::BAGLANIYOR;
    case UI_IDLE:   return ekran::UYKU;
    case UI_LISTEN: return ekran::DINLIYOR;
    case UI_THINK:  return ekran::DUSUNUYOR;
    case UI_SPEAK:  return ekran::KONUSUYOR;
    case UI_OTA:    return ekran::GUNCELLEME;
    case UI_LOWBAT: return ekran::PIL_BITTI;
  }
  return ekran::UYKU;
}

#if UI_SPI_DMA
// ---------- DMA ile gönderim (2.9.30) ----------
// 3 Aralık 16:42 kaydında gönderim kare başına 13-60 ms sürüyordu: Adafruit/Arduino SPI her 64 baytı (32 piksel)
// FIFO'ya koyup gitmesini işlemciyle bekliyor, ekran görevi çekirdek 0'da en düşük öncelikte olduğu için bu bekleme
// Opus ve ağ görevleriyle bölünüyor. Burada pikseller bayt sırası çevrilerek iç RAM'deki iki DMA tamponuna
// (sırayla) kopyalanır, SPI donanımı gönderirken görev uyur. Değişen satırlar bantlara toplanır, her bant tek
// pencere (CASET/RASET/RAMWR): pencere başına komut sayısı 3, eskiden değişen her satır parçası için 3'tü.
// CS ve DC elle (GPIO yazmaçları): CS kare boyunca düşük, DC her işlemden önce pre_cb'de.
static_assert(PIN_TFT_CS < 32 && PIN_TFT_DC < 32, "CS ve DC GPIO_OUT_W1TS/W1TC yazmaçlarıyla sürülüyor (0-31)");
#define DMA_PX 512           // DMA tamponu (piksel); iki tane, iç RAM'de: 2 x 1 KB (iç RAM boşta en az ~23 KB)
#define BANT_BOSLUK 4        // iki değişen satır arasında bundan az değişmeyen satır varsa aynı bant
static spi_device_handle_t dmaCihaz = nullptr;
static bool dmaIstek = false;                 // 2.9.32: panelden açılır (varsayılan kapalı; uiSetDma)
static uint16_t *dmaTampon[2] = {nullptr, nullptr};
static int16_t kaymaX = 0, kaymaY = 0;

static void IRAM_ATTR dcAyarla(spi_transaction_t *t) {
  if ((uint32_t)t->user) REG_WRITE(GPIO_OUT_W1TS_REG, 1u << PIN_TFT_DC);
  else REG_WRITE(GPIO_OUT_W1TC_REG, 1u << PIN_TFT_DC);
}

// Açılışta, Adafruit paneli kurduktan sonra. Kurulamazsa Arduino SPI geri açılır, eski yol sürer.
static bool dmaKur(char *neden, size_t cap) {
  kaymaX = tft.xKayma();
  kaymaY = tft.yKayma();
  for (int i = 0; i < 2; i++) {
    dmaTampon[i] = (uint16_t *)heap_caps_malloc(DMA_PX * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!dmaTampon[i]) { snprintf(neden, cap, "DMA tamponu ayrılamadı"); goto geri; }
  }
  {
    SPI.end();
    spi_bus_config_t bus = {};
    bus.mosi_io_num = PIN_TFT_MOSI;
    bus.miso_io_num = -1;
    bus.sclk_io_num = PIN_TFT_SCK;
    bus.quadwp_io_num = -1;
    bus.quadhd_io_num = -1;
    bus.max_transfer_sz = DMA_PX * 2;
    esp_err_t e = spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO);
    if (e != ESP_OK) { snprintf(neden, cap, "spi_bus_initialize: %s", esp_err_to_name(e)); goto spiGeri; }
    spi_device_interface_config_t cihaz = {};
    cihaz.clock_speed_hz = TFT_SPI_HZ;
    cihaz.mode = 0;
    cihaz.spics_io_num = -1;                  // CS elle
    cihaz.queue_size = 1;                     // kuyruk kullanılmıyor (yalnızca yoklamalı işlem, 2.9.32)
    cihaz.pre_cb = dcAyarla;
    e = spi_bus_add_device(SPI2_HOST, &cihaz, &dmaCihaz);
    if (e != ESP_OK) {
      snprintf(neden, cap, "spi_bus_add_device: %s", esp_err_to_name(e));
      spi_bus_free(SPI2_HOST);
      dmaCihaz = nullptr;
      goto spiGeri;
    }
    REG_WRITE(GPIO_OUT_W1TS_REG, 1u << PIN_TFT_CS);
    return true;
  }
spiGeri:
  SPI.begin(PIN_TFT_SCK, -1, PIN_TFT_MOSI, PIN_TFT_CS);
geri:
  for (int i = 0; i < 2; i++) { heap_caps_free(dmaTampon[i]); dmaTampon[i] = nullptr; }
  return false;
}

static void dmaKomut(uint8_t komut, const uint8_t *veri, int n) {
  spi_transaction_t t = {};
  t.length = 8;
  t.flags = SPI_TRANS_USE_TXDATA;
  t.tx_data[0] = komut;
  t.user = (void *)0;
  spi_device_polling_transmit(dmaCihaz, &t);
  if (n > 0) {
    spi_transaction_t d = {};
    d.length = 8 * n;
    d.flags = SPI_TRANS_USE_TXDATA;
    memcpy(d.tx_data, veri, n);
    d.user = (void *)1;
    spi_device_polling_transmit(dmaCihaz, &d);
  }
}

// 2.9.32: yalnızca yoklamalı (polling) işlemler. 2.9.30-31'de pikseller kesmeli kuyruğa (queue_trans) gidiyordu; kartta
// SPI kesmesinin içinde (spi_bus_lock bg_exit_core, acquiring_dev boş) çöktü: büyük olasılıkla ekran görevi (çekirdek 0)
// veriyolunu bırakırken kesme (çekirdek 1) aynı kilidi okuyordu. Yoklamalı işlemde kesme hiç çalışmaz; polling_start
// döner dönmez sıradaki tampon doldurulur, polling_end ile beklenir (DMA ile işlemci yine üst üste çalışır).
static uint32_t gonderDma(const uint16_t *yeni, const uint16_t *eski, bool hepsi, uint32_t *pencere) {
  // 1) değişen satırlar ve her birinin değişen sütun aralığı
  int16_t sx0[SCR_H], sx1[SCR_H];
  for (int y = 0; y < SCR_H; y++) {
    const uint16_t *a = yeni + y * SCR_W, *b = eski + y * SCR_W;
    if (hepsi) { sx0[y] = 0; sx1[y] = SCR_W - 1; continue; }
    if (memcmp(a, b, SCR_W * sizeof(uint16_t)) == 0) { sx0[y] = -1; continue; }
    int x0 = 0, x1 = SCR_W - 1;
    while (a[x0] == b[x0]) x0++;
    while (a[x1] == b[x1]) x1--;
    sx0[y] = (int16_t)x0;
    sx1[y] = (int16_t)x1;
  }
  uint32_t toplam = 0, pen = 0;
  spi_transaction_t veri[2];
  bool ucusta = false;                           // başlatılmış, bitmesi beklenmemiş yoklamalı işlem
  int sira = 0;                                  // doldurulacak tampon (ötekisi gidiyor olabilir)
  auto bitir = [&]() {
    if (ucusta) { spi_device_polling_end(dmaCihaz, portMAX_DELAY); ucusta = false; }
  };
  bool acik = false;
  int y = 0;
  while (y < SCR_H) {
    if (sx0[y] < 0) { y++; continue; }
    // 2) bant: ardışık değişen satırlar (araya en çok BANT_BOSLUK değişmeyen satır girebilir)
    int y0 = y, y1 = y, x0 = sx0[y], x1 = sx1[y];
    for (int k = y + 1; k < SCR_H && k - y1 <= BANT_BOSLUK; k++) {
      if (sx0[k] < 0) continue;
      y1 = k;
      if (sx0[k] < x0) x0 = sx0[k];
      if (sx1[k] > x1) x1 = sx1[k];
    }
    y = y1 + 1;
    if (!acik) {
      spi_device_acquire_bus(dmaCihaz, portMAX_DELAY);
      REG_WRITE(GPIO_OUT_W1TC_REG, 1u << PIN_TFT_CS);
      acik = true;
    }
    // 3) pencere komutları (önceki bandın pikselleri gitmiş olmalı)
    bitir();
    int ax0 = x0 + kaymaX, ax1 = x1 + kaymaX, ay0 = y0 + kaymaY, ay1 = y1 + kaymaY;
    uint8_t ca[4] = {(uint8_t)(ax0 >> 8), (uint8_t)ax0, (uint8_t)(ax1 >> 8), (uint8_t)ax1};
    uint8_t ra[4] = {(uint8_t)(ay0 >> 8), (uint8_t)ay0, (uint8_t)(ay1 >> 8), (uint8_t)ay1};
    dmaKomut(0x2A, ca, 4);                        // CASET
    dmaKomut(0x2B, ra, 4);                        // RASET
    dmaKomut(0x2C, nullptr, 0);                   // RAMWR
    pen++;
    // 4) satırlar: bayt sırası çevrilerek DMA tamponuna; dolan tampon giderken ötekisi doldurulur
    int w = x1 - x0 + 1, satirTampon = DMA_PX / w, dolu = 0;
    uint16_t *hedef = nullptr;
    for (int yy = y0; yy <= y1; yy++) {
      if (!hedef) {
        hedef = dmaTampon[sira];                  // giden işlem öteki tamponda
        dolu = 0;
      }
      const uint16_t *src = yeni + yy * SCR_W + x0;
      uint16_t *d = hedef + dolu * w;
      for (int i = 0; i < w; i++) d[i] = __builtin_bswap16(src[i]);
      dolu++;
      if (dolu == satirTampon || yy == y1) {
        bitir();                                  // öncekinin bitmesi (aynı anda tek yoklamalı işlem)
        spi_transaction_t &t = veri[sira];
        t = {};
        t.length = (size_t)dolu * w * 16;
        t.tx_buffer = hedef;
        t.user = (void *)1;
        spi_device_polling_start(dmaCihaz, &t, portMAX_DELAY);
        ucusta = true;
        sira ^= 1;
        hedef = nullptr;
      }
    }
    toplam += (uint32_t)w * (y1 - y0 + 1);
  }
  if (acik) {
    bitir();
    REG_WRITE(GPIO_OUT_W1TS_REG, 1u << PIN_TFT_CS);
    spi_device_release_bus(dmaCihaz);
  }
  *pencere = pen;
  return toplam;
}
#endif

// Yeni kareyi bir öncekiyle karşılaştırır, değişen aralıkları yollar. Gönderilen piksel sayısını döner.
// pencere: açılan ekran penceresi (setAddrWindow) sayısı. 2.9.29: değişmeyen satır memcmp ile tek seferde geçilir
// (konuşma ekranında 128 satırın ~60'ı değişiyor; eskiden her piksel tek tek karşılaştırılıyordu, iki kare PSRAM'de).
static uint32_t gonder(const uint16_t *yeni, const uint16_t *eski, bool hepsi, uint32_t *pencere) {
#if UI_SPI_DMA
  if (dmaCihaz) return gonderDma(yeni, eski, hepsi, pencere);
#endif
  uint32_t toplam = 0, pen = 0;
  bool acik = false;
  for (int y = 0; y < SCR_H; y++) {
    const uint16_t *a = yeni + y * SCR_W, *b = eski + y * SCR_W;
    if (!hepsi && memcmp(a, b, SCR_W * sizeof(uint16_t)) == 0) continue;
    int x = 0;
    while (x < SCR_W) {
      if (!hepsi && a[x] == b[x]) { x++; continue; }
      int bas = x, son = x;
      for (int i = x + 1; i < SCR_W && i - son <= BOSLUK; i++)
        if (hepsi || a[i] != b[i]) son = i;
      int w = son - bas + 1;
      if (!acik) { tft.startWrite(); acik = true; }
      tft.setAddrWindow(bas, y, w, 1);
      tft.writePixels((uint16_t *)a + bas, w, true, false);
      toplam += w;
      pen++;
      x = son + 1;
    }
  }
  if (acik) tft.endWrite();
  *pencere = pen;
  return toplam;
}

// yumusa: bu karede hedefe yaklaşma oranı (2.9.29: kare süresine göre; 20 kare/sn'de 0,22)
static void updateAuroraLed(UiState s, float t, float mik, float ses, int ota, float yumusa) {
#if PIN_RGB_LED >= 0
  if (ledOverride) return;
  float tr = 0, tg = 0, tb = 0;
  switch (s) {
    case UI_IDLE:
      break;
    case UI_BOOT:
    case UI_WIFI:
    case UI_SERVER: {
      float b = 0.5f + 0.5f * sinf(t * 2.5f);
      tr = 14.0f + 12.0f * b;
      tg = 6.0f + 6.0f * b;
      tb = 28.0f + 18.0f * b;
      break;
    }
    case UI_OTA: {
      float frac = constrain(ota, 0, 100) / 100.0f;
      tr = 28.0f + 20.0f * frac;
      tg = 11.0f + 7.0f * frac;
      tb = 46.0f - 43.0f * frac;
      break;
    }
    case UI_LOWBAT: {
      float pul = 0.35f + 0.65f * fabsf(sinf(t * 2.2f));
      tr = 36.0f * pul;
      break;
    }
    case UI_THINK: {
      float k = 0.5f + 0.5f * sinf(t * 3.2f);
      tr = 28.0f + 20.0f * k;
      tg = 11.0f + 7.0f * k;
      tb = 46.0f - 43.0f * k;
      break;
    }
    case UI_LISTEN:
    case UI_SPEAK: {
      if (mik > 0.08f && ses > 0.06f) {
        float lum = 0.62f + 0.38f * (mik > ses ? mik : ses);
        tr = 44.0f * lum;
        tg = (12.0f + ses * 8.0f) * lum;
        tb = (28.0f + mik * 12.0f) * lum;
      } else if (mik > 0.08f) {
        float lum = 0.62f + 0.38f * mik;
        tr = 30.0f * lum;
        tg = 12.0f * lum;
        tb = 48.0f * lum;
      } else if (ses > 0.06f) {
        float lum = 0.62f + 0.38f * ses;
        tr = 48.0f * lum;
        tg = 18.0f * lum;
        tb = 3.0f * lum;
      } else {
        float b = 0.5f + 0.5f * sinf(t * 1.9f);
        tr = 8.0f + 5.0f * b;
        tg = 4.0f + 3.0f * b;
        tb = 14.0f + 8.0f * b;
      }
      break;
    }
  }
  ledR += (tr - ledR) * yumusa;
  ledG += (tg - ledG) * yumusa;
  ledB += (tb - ledB) * yumusa;
  if (tr == 0 && ledR < 0.5f) ledR = 0;
  if (tg == 0 && ledG < 0.5f) ledG = 0;
  if (tb == 0 && ledB < 0.5f) ledB = 0;
  int r = (int)(ledR + 0.5f), g = (int)(ledG + 0.5f), b = (int)(ledB + 0.5f);
  if (r != lastLedR || g != lastLedG || b != lastLedB) {
    lastLedR = r; lastLedG = g; lastLedB = b;
    rgbLedWrite(PIN_RGB_LED, r, g, b);
  }
#else
  (void)s; (void)t; (void)mik; (void)ses; (void)ota; (void)yumusa;
#endif
}

static void readBattery() {
  static bool first = true;
  static uint32_t lowSince = 0;
  uint32_t mv = 0;
  for (int i = 0; i < 8; i++) mv += analogReadMilliVolts(PIN_BAT_ADC);
  float v = (mv / 8) / 1000.0f * BAT_DIVIDER * BAT_CAL;
  if (first) { batV = v; first = false; }
  else batV = batV * 0.8f + v * 0.2f;

  float f = batV;
  if (f >= BAT_VALID_MIN_V && f < BAT_LOW_V) {
    if (lowSince == 0) lowSince = millis();
    if (millis() - lowSince > 20000) batLow = true;
  } else {
    lowSince = 0;
  }
}

size_t uiStatsText(char *out, size_t cap, bool donemBitti) {
  int n = snprintf(out, cap, "çizim %.1f ms, gönderim %.1f ms, %u piksel/kare, %.1f kare/sn",
                   olcCiz, olcGonder, (unsigned)olcPiksel, olcFps);
  if (n <= 0 || (size_t)n >= cap) return 0;
  // 2.9.29: ayrıntı sığarsa (kayıt satırı); sığmazsa (panelin 120 baytlık alanı) yalnızca yukarısı
  int e = snprintf(out + n, cap - n,
                   " | çizim: zemin %.1f, şekil %.1f, yazı %.1f ms (şerit önbellekten %%%.0f) | %u pencere/kare | son dönemde "
                   "en uzun kare arası %u ms, takılma %u, çizim en çok %u ms, gönderim en çok %u ms",
                   olcZemin, olcSekil, olcYazi, olcSerit * 100.0f, (unsigned)olcPencere, (unsigned)donemAra,
                   (unsigned)donemTakilma, (unsigned)donemCiz, (unsigned)donemGonder);
  if (e > 0 && (size_t)(n + e) < cap) n += e;
  else out[n] = 0;
  if (donemBitti) {
    donemAra = 0;
    donemCiz = 0;
    donemGonder = 0;
    donemTakilma = 0;
  }
  return (size_t)n;
}

static uint32_t mikroSaat() { return (uint32_t)micros(); }

static void uiTask(void *) {
  char aNot[NOT_MAX], aHava[40], aEtkinlik[40];
  uint32_t sonPil = 0, sonKare = 0, oncekiPeriyot = 1000 / UYKU_FPS, sonTakilmaLog = 0;
  UiState lastState = (UiState)255;
  float mik = 0, ses = 0;
  bool ilk = true;
  ekran::saat = mikroSaat;

  for (;;) {
    uint32_t now = millis();
    if (sonPil == 0 || now - sonPil > 2000) { sonPil = now; readBattery(); }

    UiState s = state;
    if (s != lastState) {
      // Kayıt (2.9.15): konuşma sırasında ekranın neyi gösterdiği, zaman damgasıyla
      if (s == UI_LISTEN || s == UI_THINK || s == UI_SPEAK || (s == UI_IDLE && lastState != (UiState)255))
        Log.printf("[ekran] %s\n", s == UI_LISTEN ? "dinliyor" : s == UI_THINK ? "düşünüyor" : s == UI_SPEAK ? "konuşuyor" : "uyku");
      lastState = s;
    }

    // Ses seviyeleri: yumuşak yükseliş ve sakin sönümleme. Konuşma ekranında dış kabuk ve LED bu zarfa uyar.
    bool sohbet = s == UI_LISTEN || s == UI_THINK || s == UI_SPEAK;
    // 2.9.29: konuşma ekranında zarf ve LED kare sayısına değil geçen süreye göre yumuşar (kare gecikince
    // tepki de gecikmesin). 20 kare/sn'de eskisiyle aynı (yükseliş 0,42, sönüm 0,85, LED 0,22); diğer
    // ekranlarda eskisi gibi kare başına.
    float adim = (sohbet && sonKare) ? (float)(now - sonKare) / 50.0f : 1.0f;
    if (adim < 0.05f) adim = 0.05f;
    if (adim > 10.0f) adim = 10.0f;
    float yukselis = 1.0f - powf(1.0f - 0.42f, adim), sonum = powf(0.85f, adim);
    float hm = sohbet ? levelNorm(linkModeleGiden()) : 0;
    mik = hm > mik ? mik + (hm - mik) * yukselis : mik * sonum;
    float hs = sohbet ? levelNorm(spkLevel()) : 0;
    ses = hs > ses ? ses + (hs - ses) * yukselis : ses * sonum;

    float aniT = (now % 3600000u) / 1000.0f;
    updateAuroraLed(s, aniT, mik, ses, (int)otaPct, 1.0f - powf(1.0f - 0.22f, adim));

    ekran::Veri v;
    v.durum = ekranDurumu(s);
    v.t = aniT;                                    // saatte bir başa döner (float hassasiyeti)
    v.mik = mik;
    v.ses = ses;
    v.pil = batPercent();
    v.wifi = wifiUp;
    v.rssi = wifiRssi;
    v.ota = constrain((int)otaPct, 0, 100);
    v.bootIpucu = bootIpucu;

    int64_t t = (int64_t)time(nullptr);
    if (t > 1700000000) {
      int y, a, g, sa, d, hg;
      hafiza::yerelTakvim(t, &y, &a, &g, &sa, &d, &hg);
      v.saat = sa; v.dakika = d; v.gun = g; v.ay = a; v.haftaGunu = hg;
    }

    ekran::Mesaj ekMsj[MSJ_N];
    int ekN = 0;
    xSemaphoreTake(mux, portMAX_DELAY);
    for (int i = 0; i < msjAdet; i++) {
      aMsj[i] = msjAt(i);
      ekMsj[ekN].kim = aMsj[i].kim;
      ekMsj[ekN].s = aMsj[i].s;
      ekN++;
    }
    bool notVar = notAt && (s == UI_BOOT || now - notAt < NOT_MS);
    strcpy(aNot, notVar ? notBuf : "");
    strcpy(aHava, havaBuf);
    strcpy(aEtkinlik, (etkinlikAt && now - etkinlikAt < ETKINLIK_MS) ? etkinlikBuf : "");
    xSemaphoreGive(mux);

    uint32_t arka = arkaBas;
    if (arka) {
      v.etkinlikSn = (int)((now - arka) / 1000);
      if (!aEtkinlik[0]) strcpy(aEtkinlik, UI_TR("araştırıyor…", "searching…"));
    }
    v.sohbet = ekMsj;
    v.sohbetN = ekN;
    v.bildirim = aNot;
    v.hava = aHava;
    v.etkinlik = aEtkinlik;

    // Kare arası (2.9.29): bir önceki karenin başından bu karenin başına; göz bunu görür. Beklenen sürenin
    // 2,5 katını aşarsa takılma sayılır, TAKILMA_LOG_MS'yi aşarsa hemen kayda yazılır (ne zaman takıldığı
    // diğer satırlarla eşleşsin).
    uint32_t dt = now - sonKare;
    if (sonKare && dt) {
      olcFps = olcFps * 0.95f + (1000.0f / dt) * 0.05f;
      if (dt > donemAra) donemAra = dt;
      bool takildi = dt * 2 > oncekiPeriyot * 5;
      if (takildi) donemTakilma = donemTakilma + 1;
      if (takildi && dt > TAKILMA_LOG_MS && s != UI_OTA && (!sonTakilmaLog || now - sonTakilmaLog > 2000)) {
        sonTakilmaLog = now;
        Log.printf("[ekran] takıldı: %u ms kare gelmedi (beklenen %u ms; son çizim %.1f ms, gönderim %.1f ms)\n",
                   (unsigned)dt, (unsigned)oncekiPeriyot, olcCiz, olcGonder);
      }
    }
    sonKare = now;

    uint32_t t0 = micros();
    ekran::ciz(kare, v);
    uint32_t t1 = micros();
    uint32_t pencere = 0;
    uint32_t px = gonder(kare, onceki, ilk, &pencere);
    uint32_t t2 = micros();
    ilk = false;
    uint16_t *tak = onceki; onceki = kare; kare = tak;   // gönderilen kare artık "önceki"

    olcCiz = olcCiz * 0.95f + (t1 - t0) / 1000.0f * 0.05f;
    olcGonder = olcGonder * 0.95f + (t2 - t1) / 1000.0f * 0.05f;
    olcPiksel = olcPiksel * 0.95f + px * 0.05f;
    olcPencere = olcPencere * 0.95f + pencere * 0.05f;
    olcZemin = olcZemin * 0.95f + ekran::olcum.zemin / 1000.0f * 0.05f;
    olcSekil = olcSekil * 0.95f + ekran::olcum.sekil / 1000.0f * 0.05f;
    olcYazi = olcYazi * 0.95f + ekran::olcum.yazi / 1000.0f * 0.05f;
    olcSerit = olcSerit * 0.95f + (ekran::olcum.serit ? 0.05f : 0.0f);
    if ((t1 - t0) / 1000 > donemCiz) donemCiz = (t1 - t0) / 1000;
    if ((t2 - t1) / 1000 > donemGonder) donemGonder = (t2 - t1) / 1000;

    int fps = (s == UI_IDLE) ? UYKU_FPS : (s == UI_LOWBAT ? 2 : UI_FPS);
    uint32_t periyot = 1000 / fps, gecen = millis() - now;
    oncekiPeriyot = periyot;
    vTaskDelay(pdMS_TO_TICKS(gecen + 2 < periyot ? periyot - gecen : 2));   // boşta görev de çalışsın
  }
}

void uiSetDma(bool on) { dmaIstek = on; }
bool uiDma() { return dmaCihaz != nullptr; }

void uiBegin() {
  msj = (UiMesaj *)psAlloc(sizeof(UiMesaj) * MSJ_N);
  aMsj = (UiMesaj *)psAlloc(sizeof(UiMesaj) * MSJ_N);
  gecici = (char *)psAlloc(GECICI_MAX);
  bool yaziVar = msj && aMsj && gecici;
  if (!yaziVar) { free(msj); msj = nullptr; }           // uiText bunu görünce hiçbir şey yapmaz
  mux = xSemaphoreCreateMutex();
  ledcAttach(PIN_TFT_BLK, 5000, 8);
  applyBacklight(0);

  SPI.begin(PIN_TFT_SCK, -1, PIN_TFT_MOSI, PIN_TFT_CS);
  tft.initR(TFT_TAB);
  tft.setSPISpeed(TFT_SPI_HZ);
  tft.setRotation(TFT_ROTATION);
  tft.fillScreen(ekran::rgb(0x03, 0x03, 0x07));
  analogSetPinAttenuation(PIN_BAT_ADC, ADC_11db);

  size_t boy = (size_t)SCR_W * SCR_H * sizeof(uint16_t);
  kare = (uint16_t *)heap_caps_malloc(boy, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  onceki = (uint16_t *)heap_caps_malloc(boy, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!kare || !onceki) {                       // PSRAM yoksa iç bellekten dene
    if (!kare) kare = (uint16_t *)malloc(boy);
    if (!onceki) onceki = (uint16_t *)malloc(boy);
  }
  if (!kare || !onceki || !yaziVar) {
    tft.setTextColor(0xF800);
    tft.setCursor(4, 60);
    tft.print("ekran bellegi yok");
    applyBacklight(brightness);
    return;
  }

  applyBacklight(brightness);
#if UI_SPI_DMA
  if (dmaIstek) {
    char neden[64] = "";
    if (dmaKur(neden, sizeof(neden)))
      Log.printf("[ekran] gönderim DMA ile (%u MHz, 2 x %u B iç RAM)\n", (unsigned)(TFT_SPI_HZ / 1000000), (unsigned)(DMA_PX * 2));
    else
      Log.printf("[ekran] DMA kurulamadı (%s), eski yolla gönderiliyor\n", neden);
  }
#endif
  xTaskCreatePinnedToCore(uiTask, "nova_ui", 8192, nullptr, 1, &uiH, 0);
}

uint32_t uiStackFree() {
  return uiH ? (uint32_t)uxTaskGetStackHighWaterMark(uiH) : 0;
}
