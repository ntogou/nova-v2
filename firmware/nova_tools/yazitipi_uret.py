#!/usr/bin/env python3
"""Nova ekranı için kenar yumuşatmalı (4 bit) bitmap yazı tipleri üretir.

Çıktı: nova_live/yazitipleri.h. Biçim Adafruit GFXfont'a benzer ama her piksel 4 bit örtü (0-15) taşır;
ekran.cpp bunu arka plan rengiyle karıştırarak çizer. Türkçe harfler 0x80 sonrasına eşlenir (ekran.cpp'deki
harfKodu() aynı tabloyu kullanır). Yazı tipi: Instrument Sans (SIL Open Font License 1.1, nova_live/YAZITIPI_OFL.txt).

2.9.38: küçük yazı FreeType'ın tam ızgarasıyla çizilir (harfin dik ve yatay çizgileri piksele oturur, bulanmaz) ve
harf arası göze göre verilir: görünen iki harfin arasında hep 1 piksel. Saat yalnız dikeyde ızgaraya oturur.
Gerekli: pip install freetype-py
Kullanım: python3 yazitipi_uret.py <InstrumentSans[wdth,wght].ttf> <çıkış .h>
"""
import sys
import freetype as ft

# 0x80'den sonraki özel harfler (sıra ekran.cpp'deki harfKodu() OZEL tablosuyla aynı olmalı)
OZEL = ['ğ', 'Ğ', 'ı', 'İ', 'ş', 'Ş', '…', '·', '°', 'ç', 'Ç', 'ö', 'Ö', 'ü', 'Ü', 'â', 'î', 'û', '–', '’']


def uret(ad, ttf, agirlik, boyut, ilk, son, kucuk):
    f = ft.Face(ttf)
    f.set_var_design_coords([min(max(agirlik, a.minimum), a.maximum) if a.tag == 'wght' else a.default
                             for a in f.get_variation_info().axes])
    f.set_char_size(boyut * 64)
    hedef = ft.FT_LOAD_TARGET_NORMAL if kucuk else ft.FT_LOAD_TARGET_LIGHT
    bits, glifler = bytearray(), []
    for k in range(ilk, son + 1):
        ch = chr(k) if k < 0x80 else OZEL[k - 0x80]
        f.load_char(ch, ft.FT_LOAD_NO_HINTING)
        adv = round(f.glyph.linearHoriAdvance / 65536)
        f.load_char(ch, ft.FT_LOAD_RENDER | hedef | ft.FT_LOAD_FORCE_AUTOHINT)
        g, m = f.glyph, f.glyph.bitmap
        w, h, xo, yo = m.width, m.rows, g.bitmap_left, -g.bitmap_top
        nib = [min(15, round(15 * (m.buffer[y * m.pitch + x] / 255) ** .85)) for y in range(h) for x in range(w)]
        if kucuk:                                  # soluk kenar sayılmaz; mürekkebin başı kaleme oturur, ardından 1 piksel boşluk
            dolu = [x for x in range(w) if max(nib[y * w + x] for y in range(h)) >= 6]
            xo, adv = (-dolu[0], dolu[-1] - dolu[0] + 2) if dolu else (0, 3)
        glifler.append((len(bits), w, h, adv * 8, xo, yo))
        if len(nib) % 2: nib.append(0)
        bits += bytes(nib[i] << 4 | nib[i + 1] for i in range(0, len(nib), 2))
    return ad, bits, glifler, ilk, son, f.size.height >> 6, f.size.ascender >> 6


def yaz(sonuclar, cikis):
    L = ['// Otomatik üretildi: nova_tools/yazitipi_uret.py (Instrument Sans, SIL Open Font License 1.1)',
         '// 4 bit kenar yumuşatmalı bitmap yazı tipleri. Elle düzenleme; betiği yeniden çalıştır.',
         '#pragma once', '#include <stdint.h>', '',
         'struct NGlif { uint16_t ofs; uint8_t w, h, adv8; int8_t xo, yo; };   // adv8: ilerleme, 1/8 piksel (hep tam piksel)',
         'struct NFont { const uint8_t *bmp; const NGlif *g; uint16_t ilk, son; uint8_t satir, ust; };', '']
    for ad, bits, glifler, ilk, son, satir, ust in sonuclar:
        L.append('static const uint8_t %s_bmp[] = {' % ad)
        L += ['  ' + ','.join('0x%02X' % b for b in bits[i:i + 24]) + ',' for i in range(0, len(bits), 24)]
        L += ['};', 'static const NGlif %s_g[] = {' % ad]
        L += ['  {%d,%d,%d,%d,%d,%d},' % g for g in glifler]
        L += ['};', 'static const NFont %s = {%s_bmp, %s_g, 0x%02X, 0x%02X, %d, %d};' % (ad, ad, ad, ilk, son, satir, ust), '']
    open(cikis, 'w', encoding='utf-8').write('\n'.join(L))


if __name__ == '__main__':
    ttf, cikis = sys.argv[1], sys.argv[2]
    s = [uret('F_SAAT', ttf, 600, 36, 0x2D, 0x3A, False),
         uret('F_YAZI', ttf, 500, 11, 0x20, 0x80 + len(OZEL) - 1, True)]
    yaz(s, cikis)
    for ad, bits, g, *_ in s:
        print(ad, 'glif', len(g), 'bayt', len(bits) + len(g) * 8)
