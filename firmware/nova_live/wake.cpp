#include "wake.h"
#include "config.h"
#include <Arduino.h>
#include "netlog.h"
#include <string.h>
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "uyanma_mww.h"
#if __has_include("heynova_mww.h")
#include "heynova_mww.h"
#define OZEL_MODEL 1
#else
#define OZEL_MODEL 0
#endif
extern "C" {
#include "model_path.h"
#include "esp_wn_iface.h"
#include "esp_wn_models.h"
extern const uint8_t heynova_model[];
extern const size_t heynova_model_len;
}

namespace {

// ---- Espressif (WakeNet10)
srmodel_list_t *models = nullptr;
char *modelName = nullptr;
const esp_wn_iface_t *wn = nullptr;
model_iface_data_t *wd = nullptr;
int chunk = 0;                     // motorun bir seferde istediği örnek sayısı
int16_t *stage = nullptr;          // mikrofon çerçevesi (80 ms) motorun parçasına (32 ms) bölünür
int staged = 0;

// ---- Özel (microWakeWord, 2.9.32)
mww::Motor ozel;
bool ozelHazir = false;            // model bu derlemede var ve kurulabiliyor
bool ozelKurulu = false;
uint32_t yakinBas = 0;             // yakın kaçış izleme: ortalama YAKIN'ı geçtiği an (0: geçmedi)
uint8_t yakinTepe = 0;
uint32_t sonYakinLog = 0;

volatile int mode = WAKE_SENSITIVE;
volatile int istenenMotor = WAKE_ENG_OZEL;
int kuruluMotor = -1;              // şu an kurulu motor (-1: yok)
bool firstArm = true;
#if OZEL_MODEL
bool firstArmOzel = true;
#endif

#if OZEL_MODEL
bool arenaIcte = false;            // son kurulumda tensör alanı iç RAM'de mi
uint32_t saatUs() { return (uint32_t)esp_timer_get_time(); }

// Tensör alanı: iç RAM'de yeterince yer varsa orada (model her 30 ms'de baştan sona okur), yoksa PSRAM
void *ozelAl(size_t n) {
  if (n >= 4096 && heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) > n + 40 * 1024) {
    void *p = heap_caps_malloc(n, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (p) { arenaIcte = true; return p; }
  }
  if (n >= 4096) arenaIcte = false;
  void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return p ? p : heap_caps_malloc(n, MALLOC_CAP_8BIT);
}
void ozelVer(void *p) { heap_caps_free(p); }

uint8_t ozelEsik(int m) {
  return m == WAKE_NORMAL ? heynova::ESIK_NORMAL : m == WAKE_VERY ? heynova::ESIK_COK : heynova::ESIK_HASSAS;
}
#endif

int kullanilacak() { return istenenMotor == WAKE_ENG_OZEL && ozelHazir ? WAKE_ENG_OZEL : WAKE_ENG_ESPRESSIF; }

void espressifKaldir() {
  if (wd) {
    wn->destroy(wd);
    wd = nullptr;
  }
  if (stage) {
    heap_caps_free(stage);
    stage = nullptr;
  }
}

bool espressifKur() {
  if (!wn) return false;
  size_t inBefore = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  size_t psBefore = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  uint32_t t0 = millis();
  // DET_MODE_90: normal (WakeNet10'da ağırlıklar flaştan okunur); DET_MODE_95: hassas (PSRAM'e kopyalanır)
  wd = wn->create(modelName, mode == WAKE_NORMAL ? DET_MODE_90 : DET_MODE_95);
  if (!wd) {
    Log.println("[uyan] HATA: motor kurulamadı (bellek?)");
    return false;
  }
  // Çok hassas: modelin karar eşiği düşürülür (ESP-SR'nin izin verdiği en düşük değer 0,4)
  float defThr = wn->get_det_threshold(wd, 1), thr = defThr;
  if (mode == WAKE_VERY) {
    thr = defThr - WAKE_VERY_DROP;
    if (thr < 0.4f) thr = 0.4f;
    wn->set_det_threshold(wd, thr, 1);
  }
  static int loggedMode = -1;
  if (loggedMode != mode) {
    loggedMode = mode;
    Log.printf("[uyan] Espressif modeli karar eşiği %.2f (modun varsayılanı %.2f; düşük = daha çok yakalar)\n", thr, defThr);
  }
  chunk = wn->get_samp_chunksize(wd);
  stage = (int16_t *)heap_caps_malloc((size_t)chunk * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!stage) stage = (int16_t *)heap_caps_malloc((size_t)chunk * sizeof(int16_t), MALLOC_CAP_8BIT);
  if (!stage) {
    espressifKaldir();
    Log.println("[uyan] HATA: tampon ayrılamadı");
    return false;
  }
  staged = 0;
  if (firstArm) {
    // İlk kurulumda maliyeti yaz: oturum sırasında iç RAM dar (61-68 KB boş), bu yüzden motor uykuda kurulur
    firstArm = false;
    long inUsed = (long)inBefore - (long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    long psUsed = (long)psBefore - (long)heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    Log.printf("[uyan] dinlemede (Espressif, %s): parça %d örnek @ %d Hz, kurulum %u ms, iç RAM %ld KB, PSRAM %ld KB\n",
               wakeModeName(mode), chunk, wn->get_samp_rate(wd), (unsigned)(millis() - t0), inUsed / 1024, psUsed / 1024);
  }
  return true;
}

bool ozelKur() {
#if OZEL_MODEL
  size_t inBefore = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  uint32_t t0 = millis();
  mww::Model m = heynova::model();
  m.esik = ozelEsik(mode);
  if (!ozel.kur(m, ozelAl, ozelVer, saatUs)) {
    Log.printf("[uyan] HATA: özel model kurulamadı (%s); Espressif modeline geçiliyor\n", ozel.hata());
    ozelHazir = false;
    return false;
  }
  yakinBas = 0;
  yakinTepe = 0;
  static int loggedMode = -1;
  if (firstArmOzel || loggedMode != mode) {
    loggedMode = mode;
    long inUsed = (long)inBefore - (long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    Log.printf("[uyan] dinlemede (özel model, %s): eşik %.2f, pencere %u x 30 ms | kurulum %u ms, tensör alanı %u B (%s), "
               "iç RAM %ld KB\n", wakeModeName(mode), m.esik / 255.0f, m.pencere, (unsigned)(millis() - t0),
               (unsigned)ozel.arenaKullanilan(), arenaIcte ? "iç RAM" : "PSRAM", inUsed / 1024);
    firstArmOzel = false;
  }
  ozel.olcumAl();
  return true;
#else
  return false;
#endif
}

// Yakın kaçış: ortalama olasılık eşiğin yarısını geçip söz duyulmadan geri düşerse tepesi kayda yazılır
// ("Hey Nova" dendi ama duyulmadıysa ne kadar yaklaştığı görünsün; en çok 3 sn'de bir).
void yakinIzle(bool duydu) {
  uint8_t o = ozel.sonOrtalama(), esik = ozel.esik();
  uint32_t simdi = millis();
  if (duydu) {
    yakinBas = 0;
    return;
  }
  if (o * 2 >= esik) {
    if (!yakinBas) { yakinBas = simdi | 1; yakinTepe = 0; }
    if (o > yakinTepe) yakinTepe = o;
  } else if (yakinBas && o * 5 < esik) {
    if (simdi - sonYakinLog > 3000) {
      sonYakinLog = simdi;
      Log.printf("[uyan] yakın kaçış: özel model en çok %.2f gördü (eşik %.2f), duyulmadı\n", yakinTepe / 255.0f, esik / 255.0f);
    }
    yakinBas = 0;
  }
}

}  // namespace

const char *wakeModeName(int m) {
  return m == WAKE_OFF ? "kapalı" : m == WAKE_NORMAL ? "normal" : m == WAKE_VERY ? "çok hassas" : "hassas";
}
const char *wakeEngineName(int e) { return e == WAKE_ENG_OZEL ? "özel model" : "Espressif modeli"; }
void wakeSetMode(int m) { mode = (m < WAKE_OFF || m > WAKE_VERY) ? WAKE_SENSITIVE : m; }
int wakeMode() { return mode; }
void wakeSetEngine(int e) { istenenMotor = e == WAKE_ENG_ESPRESSIF ? WAKE_ENG_ESPRESSIF : WAKE_ENG_OZEL; }
int wakeEngine() { return kullanilacak(); }
bool wakeOzelVar() { return ozelHazir; }

bool wakeBegin() {
  ozelHazir = OZEL_MODEL && mww::var();
#if OZEL_MODEL
  if (ozelHazir)
    Log.printf("[uyan] özel model: \"Hey Nova\" (microWakeWord), %u KB, eşikler normal %.2f / hassas %.2f / çok hassas %.2f\n",
               heynova_mww_boy / 1024, heynova::ESIK_NORMAL / 255.0f, heynova::ESIK_HASSAS / 255.0f, heynova::ESIK_COK / 255.0f);
#endif
#if NOVA_YEDEK_UYANMA
  models = srmodel_load(heynova_model);
#endif
  modelName = models ? esp_srmodel_filter(models, ESP_WN_PREFIX, NULL) : nullptr;
  if (modelName) wn = esp_wn_handle_from_name(modelName);
  if (!wn) {
    Log.println(NOVA_YEDEK_UYANMA ? "[uyan] HATA: Espressif uyandırma modeli okunamadı" : "[uyan] ölçüm sürümü: yedek Espressif modeli yok");
  } else {
    char *words = esp_srmodel_get_wake_words(models, modelName);
    Log.printf("[uyan] Espressif modeli: %s (%s), %u KB\n", modelName, words ? words : "?", (unsigned)(heynova_model_len / 1024));
  }
  if (!wn && !ozelHazir) {
    Log.println("[uyan] HATA: uyandırma modeli yok; uyandırma sözü kapalı (BOOT ile uyandır)");
    return false;
  }
  Log.printf("[uyan] kullanılan: %s\n", wakeEngineName(kullanilacak()));
  return true;
}

bool wakeArm(bool on) {
  if (!on) {
    espressifKaldir();
    if (ozelKurulu) ozel.kaldir();
    ozelKurulu = false;
    kuruluMotor = -1;
    return false;
  }
  if (kuruluMotor >= 0) return true;
  if (mode == WAKE_OFF) return false;
  if (kullanilacak() == WAKE_ENG_OZEL && ozelKur()) {
    ozelKurulu = true;
    kuruluMotor = WAKE_ENG_OZEL;
    return true;
  }
  if (espressifKur()) {
    kuruluMotor = WAKE_ENG_ESPRESSIF;
    return true;
  }
  return false;
}

bool wakeFeed(const int16_t *pcm, size_t n) {
  if (kuruluMotor == WAKE_ENG_OZEL) {
    bool duydu = ozel.besle(pcm, n);
    if (duydu) Log.printf("[uyan] özel model duydu (eşik %.2f)\n", ozel.esik() / 255.0f);
    yakinIzle(duydu);
    return duydu;
  }
  if (!wd || !stage) return false;
  while (n) {
    size_t take = (size_t)(chunk - staged);
    if (take > n) take = n;
    memcpy(stage + staged, pcm, take * sizeof(int16_t));
    staged += (int)take;
    pcm += take;
    n -= take;
    if (staged == chunk) {
      staged = 0;
      if (wn->detect(wd, stage) == WAKENET_DETECTED) {
        wn->clean(wd);              // aynı söz ikinci kez sayılmasın
        return true;
      }
    }
  }
  return false;
}

bool wakeOlcum(char *out, size_t cap) {
  if (kuruluMotor != WAKE_ENG_OZEL) return false;
  mww::Olcum o = ozel.olcumAl();
  if (!o.cikarim) return false;
  snprintf(out, cap, "özel model: %u çıkarım, ortalama %.1f ms, en uzun %.1f ms (her 30 ms'de bir); en yüksek olasılık %.2f (eşik %.2f)",
           (unsigned)o.cikarim, o.surUs / 1000.0f / o.cikarim, o.enUzunUs / 1000.0f, o.enYuksekOrt / 255.0f, ozel.esik() / 255.0f);
  return true;
}
