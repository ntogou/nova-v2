// Özel uyandırma sözü motoru (2.9.32): microWakeWord (github.com/kahrendt/microWakeWord; ESPHome'un
// micro_wake_word bileşeniyle aynı yol). Nova'nın kendi eğitilmiş "Hey Nova" modeli (heynova_mww.h).
//
//   16 kHz ses -> ses özellikleri (TFLite Micro "microfrontend": 30 ms pencere, 10 ms adım, 40 mel kanalı,
//   gürültü azaltma, PCAN kazanç denetimi; eğitimdeki pymicro-features ile aynı C kodu) -> int8
//   -> akışlı model (TFLite Micro; her 3 özellikte bir çalışır, iç durumunu kendisi tutar) -> olasılık (0-255)
//   -> son N olasılığın ortalaması eşiği aşarsa söz duyuldu.
//
// Donanımdan bağımsız (kartta ESP-NN hızlandırmalı TFLite Micro, masaüstünde başvuru çekirdekleri):
// masaüstü testi tests/nova_live_masaustu/mww_test.cpp.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace mww {

static const int OZELLIK = 40;            // özellik başına mel kanalı
static const int ADIM_ORNEK = 160;        // 10 ms @ 16 kHz
static const int ISINMA = 100;            // kurulumdan / duyulduktan sonra karar verilmeyen özellik sayısı (1 sn)

struct Model {
  const uint8_t *veri = nullptr;          // .tflite (flaşta)
  size_t boy = 0;
  uint8_t esik = 0;                       // olasılık eşiği (0-255; modelin varsayılanı)
  uint8_t pencere = 5;                    // ortalaması alınan son olasılık sayısı
  size_t arena = 32768;                   // tensör alanı (bayt; kurulumda gerçek ihtiyaç ölçülür)
};

struct Olcum {                            // son okumadan beri (okuyunca sıfırlanır)
  uint32_t cikarim = 0;                   // model çalıştırma sayısı
  uint32_t surUs = 0;                     // toplam model süresi (µs; saat verilmişse)
  uint32_t enUzunUs = 0;
  uint8_t enYuksekOrt = 0;                // pencere ortalamasının en yükseği (yakın kaçırmalar için)
};

class Motor {
 public:
  // al: tensör alanı için bellek (ör. iç RAM, olmazsa PSRAM); ver: bırakma. saatUs: süre ölçümü (nullptr: yok).
  bool kur(const Model &m, void *(*al)(size_t), void (*ver)(void *), uint32_t (*saatUs)() = nullptr);
  void kaldir();
  bool kurulu() const { return yorumlayici_ != nullptr; }
  void esikAyarla(uint8_t e) { esik_ = e; }
  uint8_t esik() const { return esik_; }
  // 16 kHz mono ses; söz duyulunca true (sonra ISINMA kadar yeniden karar verilmez)
  bool besle(const int16_t *pcm, size_t n);
  uint8_t sonOrtalama() const { return sonOrt_; }
  size_t arenaKullanilan() const { return arenaBoy_; }
  Olcum olcumAl();
  const char *hata() const { return hata_; }

  // Masaüstü testi için: ses özelliği (int8, modele giden) ve her çıkarımın olasılığı
  void (*ozellikIzle)(const int8_t *f) = nullptr;
  void (*olasilikIzle)(uint8_t p) = nullptr;

 private:
  bool ozellikIsle(const int8_t *f);
  void sifirla(bool tam);

  void *on_ = nullptr;                    // FrontendState (frontend.h içerilmesin diye gizli)
  void *yorumlayici_ = nullptr;           // tflite::MicroInterpreter
  void *cozucu_ = nullptr;                // tflite::MicroMutableOpResolver
  void *degiskenler_ = nullptr;           // tflite::MicroResourceVariables
  uint8_t *arena_ = nullptr, *degArena_ = nullptr;
  size_t arenaBoy_ = 0;
  void (*ver_)(void *) = nullptr;
  uint32_t (*saatUs_)() = nullptr;
  int adim_ = 3, adimSay_ = 0;
  uint8_t esik_ = 0, pencere_ = 5, son_[16] = {0}, sonOrt_ = 0;
  int sonI_ = 0, isinma_ = ISINMA;
  Olcum olc_;
  const char *hata_ = "";
};

bool var();                               // bu derlemede motor var mı (TFLite Micro ve özellik kütüphanesi)

}  // namespace mww
