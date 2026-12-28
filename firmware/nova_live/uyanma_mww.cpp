// Özel uyandırma sözü motoru (2.9.32): microWakeWord. Açıklama uyanma_mww.h'de.
// TFLite Micro ve özellik kütüphanesi (mikro_ozellik bileşeni) yoksa (ör. Arduino IDE derlemesi) motor derlenmez,
// mww::var() false döner ve Nova hazır Espressif modeliyle (WakeNet) çalışır.
#include "uyanma_mww.h"

#if __has_include("tensorflow/lite/micro/micro_interpreter.h") && \
    __has_include("tensorflow/lite/experimental/microfrontend/lib/frontend.h")
#define NOVA_MWW 1
#include <new>
#include <string.h>
#include "tensorflow/lite/experimental/microfrontend/lib/frontend.h"
#include "tensorflow/lite/experimental/microfrontend/lib/frontend_util.h"
#include "tensorflow/lite/micro/micro_allocator.h"
#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/micro/micro_resource_variable.h"
#include "tensorflow/lite/schema/schema_generated.h"
#else
#define NOVA_MWW 0
#endif

namespace mww {

#if NOVA_MWW

namespace {
typedef tflite::MicroMutableOpResolver<20> Cozucu;
// Akışlı modelin iç durum değişkenleri: kartta 1 KB (ESPHome ile aynı); 64 bitlik masaüstünde işaretçiler iki kat
const size_t DEG_ARENA = 256 * sizeof(void *);

// microWakeWord akışlı modellerinin kullandığı işlemler (ESPHome streaming_model.cpp ile aynı liste)
bool islemler(Cozucu &c) {
  return c.AddCallOnce() == kTfLiteOk && c.AddVarHandle() == kTfLiteOk && c.AddReshape() == kTfLiteOk &&
         c.AddReadVariable() == kTfLiteOk && c.AddStridedSlice() == kTfLiteOk &&
         c.AddConcatenation() == kTfLiteOk && c.AddAssignVariable() == kTfLiteOk && c.AddConv2D() == kTfLiteOk &&
         c.AddMul() == kTfLiteOk && c.AddAdd() == kTfLiteOk && c.AddMean() == kTfLiteOk &&
         c.AddFullyConnected() == kTfLiteOk && c.AddLogistic() == kTfLiteOk && c.AddQuantize() == kTfLiteOk &&
         c.AddDepthwiseConv2D() == kTfLiteOk && c.AddAveragePool2D() == kTfLiteOk &&
         c.AddMaxPool2D() == kTfLiteOk && c.AddPad() == kTfLiteOk && c.AddPack() == kTfLiteOk &&
         c.AddSplitV() == kTfLiteOk;
}

// Eğitimdeki ayarlar (microWakeWord / pymicro-features / ESPHome preprocessor_settings.h)
void onAyar(FrontendConfig *c) {
  c->window.size_ms = 30;
  c->window.step_size_ms = 10;
  c->filterbank.num_channels = OZELLIK;
  c->filterbank.lower_band_limit = 125.0f;
  c->filterbank.upper_band_limit = 7500.0f;
  c->noise_reduction.smoothing_bits = 10;
  c->noise_reduction.even_smoothing = 0.025f;
  c->noise_reduction.odd_smoothing = 0.06f;
  c->noise_reduction.min_signal_remaining = 0.05f;
  c->pcan_gain_control.enable_pcan = 1;
  c->pcan_gain_control.strength = 0.95f;
  c->pcan_gain_control.offset = 80.0f;
  c->pcan_gain_control.gain_bits = 21;
  c->log_scale.enable_log = 1;
  c->log_scale.scale_shift = 6;
}
}  // namespace

bool var() { return true; }

bool Motor::kur(const Model &m, void *(*al)(size_t), void (*ver)(void *), uint32_t (*saatUs)()) {
  kaldir();
  ver_ = ver;
  saatUs_ = saatUs;
  hata_ = "";
  const tflite::Model *tm = tflite::GetModel(m.veri);
  if (!m.veri || tm->version() != TFLITE_SCHEMA_VERSION) {
    hata_ = "model biçimi desteklenmiyor";
    return false;
  }
  FrontendConfig fc;
  onAyar(&fc);
  FrontendState *on = new (std::nothrow) FrontendState;
  if (!on || !FrontendPopulateState(&fc, on, 16000)) {
    delete on;
    hata_ = "ses özellikleri kurulamadı (bellek)";
    return false;
  }
  on_ = on;
  Cozucu *c = new (std::nothrow) Cozucu;
  if (!c || !islemler(*c)) {
    ::delete c;
    hata_ = "TFLite işlemleri eklenemedi";
    kaldir();
    return false;
  }
  cozucu_ = c;
  degArena_ = (uint8_t *)al(DEG_ARENA);
  if (!degArena_) {
    hata_ = "bellek yok (değişkenler)";
    kaldir();
    return false;
  }
  // Tensör alanı: modelin bildirdiği boy; yetmezse 1,5 ve 2 katı. Ayrılınca gerçek kullanım kaydedilir.
  const size_t denenen[3] = {(m.arena + 15) & ~(size_t)15, (m.arena * 3 / 2 + 15) & ~(size_t)15,
                             (m.arena * 2 + 15) & ~(size_t)15};
  for (size_t boy : denenen) {
    arena_ = (uint8_t *)al(boy);
    if (!arena_) continue;
    tflite::MicroAllocator *ma = tflite::MicroAllocator::Create(degArena_, DEG_ARENA);
    tflite::MicroResourceVariables *rv = ma ? tflite::MicroResourceVariables::Create(ma, 20) : nullptr;
    tflite::MicroInterpreter *y = rv ? new (std::nothrow) tflite::MicroInterpreter(tm, *c, arena_, boy, rv) : nullptr;
    if (y && y->AllocateTensors() == kTfLiteOk) {
      yorumlayici_ = y;
      degiskenler_ = rv;
      arenaBoy_ = y->arena_used_bytes();
      break;
    }
    delete y;
    ver(arena_);
    arena_ = nullptr;
  }
  if (!yorumlayici_) {
    hata_ = "tensör alanı ayrılamadı";
    kaldir();
    return false;
  }
  tflite::MicroInterpreter *y = (tflite::MicroInterpreter *)yorumlayici_;
  TfLiteTensor *gir = y->input(0), *cik = y->output(0);
  if (gir->dims->size != 3 || gir->dims->data[0] != 1 || gir->dims->data[2] != OZELLIK || gir->type != kTfLiteInt8 ||
      cik->dims->size != 2 || cik->dims->data[1] != 1 || cik->type != kTfLiteUInt8 || gir->dims->data[1] < 1) {
    hata_ = "modelin giriş/çıkışı microWakeWord biçiminde değil";
    kaldir();
    return false;
  }
  adim_ = gir->dims->data[1];
  esik_ = m.esik;
  pencere_ = m.pencere < 1 ? 1 : (m.pencere > sizeof(son_) ? (uint8_t)sizeof(son_) : m.pencere);
  sifirla(true);
  olc_ = Olcum();
  return true;
}

void Motor::kaldir() {
  delete (tflite::MicroInterpreter *)yorumlayici_;
  yorumlayici_ = nullptr;
  degiskenler_ = nullptr;                 // değişken alanının içinde; ayrıca bırakılmaz
  ::delete (Cozucu *)cozucu_;             // sınıfın kendi silmesi TFLM'de boş (TF_LITE_STATIC_MEMORY): 732 B iç RAM sızıyordu (2.9.40)
  cozucu_ = nullptr;
  if (on_) {
    FrontendFreeStateContents((FrontendState *)on_);
    delete (FrontendState *)on_;
    on_ = nullptr;
  }
  if (arena_ && ver_) ver_(arena_);
  if (degArena_ && ver_) ver_(degArena_);
  arena_ = degArena_ = nullptr;
  arenaBoy_ = 0;
}

// tam: kurulumda (adım sayacı da). Duyulunca yalnızca olasılıklar sıfırlanır (ESPHome reset_probabilities gibi).
void Motor::sifirla(bool tam) {
  memset(son_, 0, sizeof(son_));
  sonI_ = 0;
  sonOrt_ = 0;
  if (tam) adimSay_ = 0;
  isinma_ = ISINMA;
}

bool Motor::besle(const int16_t *pcm, size_t n) {
  if (!yorumlayici_ || !on_) return false;
  bool duydu = false;
  while (n) {
    size_t okunan = 0;
    FrontendOutput o = FrontendProcessSamples((FrontendState *)on_, pcm, n, &okunan);
    if (!okunan) okunan = n;              // olmamalı; sonsuz döngüye girmesin
    pcm += okunan;
    n -= okunan;
    if (o.size != (size_t)OZELLIK) continue;
    // Ön ucun 16 bitlik çıkışı (0-~670) eğitimde /25,6 ile 0-26'ya, nicemlenmiş modelde -128..127'ye ölçeklenir:
    // giriş = çıkış * 256 / (25,6 * 26) - 128 (ESPHome micro_wake_word.cpp ile aynı tamsayı işlemi)
    int8_t f[OZELLIK];
    for (int i = 0; i < OZELLIK; i++) {
      int32_t v = ((int32_t)o.values[i] * 256 + 333) / 666 - 128;
      f[i] = (int8_t)(v < -128 ? -128 : (v > 127 ? 127 : v));
    }
    if (ozellikIzle) ozellikIzle(f);
    if (ozellikIsle(f)) duydu = true;
  }
  return duydu;
}

bool Motor::ozellikIsle(const int8_t *f) {
  tflite::MicroInterpreter *y = (tflite::MicroInterpreter *)yorumlayici_;
  TfLiteTensor *gir = y->input(0);
  memcpy(gir->data.int8 + OZELLIK * adimSay_, f, OZELLIK);
  if (++adimSay_ >= adim_) {
    adimSay_ = 0;
    uint32_t t0 = saatUs_ ? saatUs_() : 0;
    if (y->Invoke() != kTfLiteOk) {
      hata_ = "model çalıştırılamadı";
      return false;
    }
    if (saatUs_) {
      uint32_t d = saatUs_() - t0;
      olc_.surUs += d;
      if (d > olc_.enUzunUs) olc_.enUzunUs = d;
    }
    olc_.cikarim++;
    uint8_t p = y->output(0)->data.uint8[0];
    if (olasilikIzle) olasilikIzle(p);
    sonI_ = (sonI_ + 1) % pencere_;
    son_[sonI_] = p;
    uint32_t top = 0;
    for (int i = 0; i < pencere_; i++) top += son_[i];
    sonOrt_ = (uint8_t)(top / pencere_);
    if (sonOrt_ > olc_.enYuksekOrt) olc_.enYuksekOrt = sonOrt_;
    if (isinma_ == 0 && top > (uint32_t)esik_ * pencere_) {
      sifirla(false);
      return true;
    }
  }
  // Isınma: kurulumdan ya da duyulduktan sonra son olasılık eşiğin altında kaldığı ISINMA özellik boyunca karar yok
  if (isinma_ > 0 && son_[sonI_] < esik_) isinma_--;
  return false;
}

Olcum Motor::olcumAl() {
  Olcum o = olc_;
  olc_ = Olcum();
  return o;
}

#else  // NOVA_MWW

bool var() { return false; }
bool Motor::kur(const Model &, void *(*)(size_t), void (*)(void *), uint32_t (*)()) {
  hata_ = "bu derlemede yok (TFLite Micro)";
  return false;
}
void Motor::kaldir() {}
bool Motor::besle(const int16_t *, size_t) { return false; }
bool Motor::ozellikIsle(const int8_t *) { return false; }
void Motor::sifirla(bool) {}
Olcum Motor::olcumAl() { return Olcum(); }

#endif  // NOVA_MWW

}  // namespace mww
