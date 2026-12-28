#!/usr/bin/env python3
"""Kullanıcının Nova'dan indirdiği 60 sn'lik örnek kayıtlarını hazırlar.
  nova_heynova_*.wav -> her "Hey Nova" ayrı dosya (enerjiye göre; önüne 0,25, arkasına 0,1 sn), veri/gercek_poz/
  nova_sozsuz_*.wav  -> 10 sn'lik parçalar, veri/gercek_arka/ (arka plan ve negatif)
Ayrıca her kaydın söz zamanlarını yazar (cihaz kaydındaki "örnek kaydında X sn: duydu" satırlarıyla eşlemek için).
Kullanım: bolutle.py <kayıt klasörü> [--test <dosya adı parçası>...]  (test: eğitime girmez, veri/gercek_test/)"""
import sys, glob, os
import numpy as np, soundfile as sf
from pathlib import Path
K = Path(os.environ.get('NOVA_UYANMA', Path.home() / 'nova_uyanma')) / 'veri'; HZ = 16000


def sozler(x):
    c = 320                                       # 20 ms
    n = len(x) // c
    db = 10 * np.log10(np.mean(x[:n * c].reshape(n, c).astype(np.float64) ** 2, axis=1) + 1e-3)
    taban = np.percentile(db, 20)
    ses = db > taban + 12
    # 300 ms'den kısa boşlukları kapat
    i = 0; seg = []
    while i < n:
        if not ses[i]: i += 1; continue
        j = i
        while j < n and (ses[j] or (j + 15 < n and ses[j:j + 15].any())): j += 1
        seg.append((i, j)); i = j
    return [(a * c, b * c) for a, b in seg if 0.3 <= (b - a) * c / HZ <= 2.2], taban


def main():
    src = Path(sys.argv[1]); test = sys.argv[sys.argv.index('--test') + 1:] if '--test' in sys.argv else []
    for d in ('gercek_poz', 'gercek_test', 'gercek_arka'):
        (K / d).mkdir(parents=True, exist_ok=True)
    for f in sorted(src.glob('nova_heynova_*.wav')):
        x, sr = sf.read(f, dtype='int16'); assert sr == HZ
        seg, taban = sozler(x)
        hedef = K / ('gercek_test' if any(t in f.name for t in test) else 'gercek_poz')
        for k, (a, b) in enumerate(seg):
            a2, b2 = max(0, a - HZ // 4), min(len(x), b + HZ // 10)
            sf.write(hedef / f'{f.stem}_{k:02d}.wav', x[a2:b2], HZ, subtype='PCM_16')
        print(f'{f.name}: {len(seg)} söz, taban {taban:.0f} dB, tepe {np.abs(x).max()} -> {hedef.name}; zamanlar',
              ' '.join(f'{(a + b) / 2 / HZ:.1f}' for a, b in seg))
    for f in sorted(src.glob('nova_sozsuz_*.wav')):
        x, sr = sf.read(f, dtype='int16')
        for k in range(0, len(x) - HZ * 5, HZ * 10):
            sf.write(K / 'gercek_arka' / f'{f.stem}_{k // (HZ * 10):02d}.wav', x[k:k + HZ * 10], HZ, subtype='PCM_16')
        print(f'{f.name}: {len(x) / HZ:.0f} sn sözsüz -> gercek_arka')


if __name__ == '__main__':
    main()
