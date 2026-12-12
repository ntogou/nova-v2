// Nova'nın özel "Hey Nova" modeli (microWakeWord; uyanma_mww.h). Otomatik üretildi (model_gom.py), elle değiştirme.
// Model: 62280 bayt, md5 39206c5d8694b7e883c7b8ac39f9fdc0.
// v3 (4 Aralık 2026): yalnızca yapay sesle eğitildi. Pozitif: Piper LibriTTS-R 904 konuşmacı, 10.000 "Hey Nova"
// (İngilizce ve Türkçe söyleyişe yakın fonem dizileri). Negatif: benzer sözler (nova, hey nora, hey now...),
// Türkçe ve İngilizce cümleler, arka plan (uğultu, TV, gürültü, müzik), oda yankısı (pyroomacoustics). Mixednet,
// 14.500 adım. Masaüstü TFLite Micro ile yeni yapay seslerde eşik 0,90'da %85 duyma; kullanıcının kayıtlarıyla
// yeniden eğitilecek.
#pragma once
#include <stdint.h>
#include "uyanma_mww.h"

extern "C" const uint8_t heynova_mww_tflite[];
extern "C" const unsigned heynova_mww_boy;

namespace heynova {
// Olasılık eşikleri (0-255): normal / hassas / çok hassas (panelde "Uyandırma hassasiyeti")
static const uint8_t ESIK_NORMAL = 247, ESIK_HASSAS = 230, ESIK_COK = 178;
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
