#!/usr/bin/env python3
"""Eğitilmiş microWakeWord modelini (akışlı, nicemlenmiş .tflite) Nova'nın firmware'ine gömer:
nova_live/heynova_mww.c (veri) ve heynova_mww.h (eşikler, tensör alanı).
Kullanım: model_gom.py <model.tflite> <nova_live> --esik N H C --pencere 5 --arena B --not "..."
"""
import argparse, hashlib, textwrap
from pathlib import Path

a = argparse.ArgumentParser()
a.add_argument('model'); a.add_argument('hedef')
a.add_argument('--esik', type=float, nargs=3, required=True, help='normal, hassas, çok hassas (0-1)')
a.add_argument('--pencere', type=int, default=5)
a.add_argument('--arena', type=int, required=True, help='kartta gereken tensör alanı (bayt, payıyla)')
a.add_argument('--not', dest='aciklama', default='')
k = a.parse_args()
veri = Path(k.model).read_bytes()
md5 = hashlib.md5(veri).hexdigest()
e = [max(1, min(254, round(x * 255))) for x in k.esik]
satirlar = [','.join(str(b) for b in veri[i:i + 40]) for i in range(0, len(veri), 40)]
h = Path(k.hedef)
(h / 'heynova_mww.c').write_text(
    '// Otomatik üretildi (model_gom.py): Nova\'nın özel "Hey Nova" modeli, microWakeWord akışlı ve nicemlenmiş .tflite.\n'
    f'// {len(veri)} bayt, md5 {md5}. Ayarlar ve açıklama heynova_mww.h\'de.\n'
    '#include <stdint.h>\n\n'
    f'__attribute__((aligned(16))) const uint8_t heynova_mww_tflite[{len(veri)}] = {{\n' + ',\n'.join(satirlar) + '\n};\n'
    f'const unsigned heynova_mww_boy = {len(veri)};\n', encoding='utf-8')
aciklama = '\n'.join('// ' + s for s in textwrap.wrap(k.aciklama, 110)) if k.aciklama else ''
(h / 'heynova_mww.h').write_text(f'''// Nova'nın özel "Hey Nova" modeli (microWakeWord; uyanma_mww.h). Otomatik üretildi (model_gom.py), elle değiştirme.
// Model: {len(veri)} bayt, md5 {md5}.
{aciklama}
#pragma once
#include <stdint.h>
#include "uyanma_mww.h"

extern "C" const uint8_t heynova_mww_tflite[];
extern "C" const unsigned heynova_mww_boy;

namespace heynova {{
// Olasılık eşikleri (0-255): normal / hassas / çok hassas (panelde "Uyandırma hassasiyeti")
static const uint8_t ESIK_NORMAL = {e[0]}, ESIK_HASSAS = {e[1]}, ESIK_COK = {e[2]};
static const uint8_t PENCERE = {k.pencere};          // ortalaması alınan son olasılık sayısı (her biri 30 ms)
static const unsigned ARENA = {k.arena};          // kartta tensör alanı (bayt)

inline mww::Model model() {{
  mww::Model m;
  m.veri = heynova_mww_tflite;
  m.boy = heynova_mww_boy;
  m.esik = ESIK_NORMAL;
  m.pencere = PENCERE;
  m.arena = ARENA;
  return m;
}}
}}  // namespace heynova
''', encoding='utf-8')
print('yazıldı', len(veri), md5, 'eşikler', e)
