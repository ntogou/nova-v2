// Nova'nın özel "Hey Nova" modeli (microWakeWord; uyanma_mww.h). Otomatik üretildi (model_gom.py), elle değiştirme.
// Model: 62280 bayt, md5 f69dd5926cbf436f5b2a47572d063169.
// v4 (27 Aralık 2026): yapay sesler ve cihazda kaydedilmiş gerçek "Hey Nova"lar. Önceki sürümün eğitim
// kesimlerinin başında ses ön işleyicisinin açılış izi kalmıştı; model izi öğrenmişti, kesintisiz akışta sözü
// duymuyordu. Kesimler artık ısınmış ön işleyiciden geçer (ozellik_hazirla.py). Kesintisiz akış sınavı, eğitime
// girmeyen 20 söz: 20 duyma (önceki sürüm 1); 15 saatlik yabancı konuşmada yanlış uyanma eşik 0,97 / 0,95 /
// 0,90'da saatte 0,2 / 0,3 / 1,7. Tek kişi, tek oda; kartta denenmedi.
#pragma once
#include <stdint.h>
#include "uyanma_mww.h"

extern "C" const uint8_t heynova_mww_tflite[];
extern "C" const unsigned heynova_mww_boy;

namespace heynova {
// Olasılık eşikleri (0-255): normal / hassas / çok hassas (panelde "Uyandırma hassasiyeti")
static const uint8_t ESIK_NORMAL = 247, ESIK_HASSAS = 242, ESIK_COK = 230;
static const uint8_t PENCERE = 5;          // ortalaması alınan son olasılık sayısı (her biri 30 ms)
static const unsigned ARENA = 28000;          // kartta tensör alanı (bayt)

inline mww::Model model() {
  mww::Model m;
  m.veri = heynova_mww_tflite;
  m.boy = heynova_mww_boy;
  m.esik = ESIK_NORMAL;
  m.pencere = PENCERE;
  m.arena = ARENA;
  return m;
}
}  // namespace heynova
