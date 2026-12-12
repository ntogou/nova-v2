#!/usr/bin/env python3
"""Sentetik oda yankısı (RIR): pyroomacoustics ile ev odaları (2,5-7 m, yansıtıcı/emici duvarlar), kaynak-mikrofon
uzaklığı 0,3-5 m. 16 kHz WAV. Kullanım: rir_uret.py <çıktı> <adet>"""
import sys, numpy as np, soundfile as sf, pyroomacoustics as pra
from pathlib import Path
out = Path(sys.argv[1]); out.mkdir(parents=True, exist_ok=True); N = int(sys.argv[2])
rng = np.random.default_rng(7); n = 0
while n < N:
    L = np.array([rng.uniform(2.5, 7), rng.uniform(2.5, 6), rng.uniform(2.4, 3.2)])
    rt60 = rng.uniform(0.15, 0.8)
    try:
        e_abs, maks = pra.inverse_sabine(rt60, L)
    except ValueError:
        continue
    oda = pra.ShoeBox(L, fs=16000, materials=pra.Material(e_abs), max_order=min(maks, 25))
    mik = np.array([rng.uniform(0.3, L[0]-0.3), rng.uniform(0.3, L[1]-0.3), rng.uniform(0.6, 1.4)])
    for _ in range(50):
        d = rng.uniform(0.3, 5.0); yon = rng.normal(size=3); yon[2] *= 0.3; yon /= np.linalg.norm(yon)
        kay = mik + d * yon; kay[2] = rng.uniform(1.0, 1.8)
        if np.all(kay > 0.2) and np.all(kay < L - 0.2): break
    else:
        continue
    oda.add_source(kay); oda.add_microphone(mik); oda.compute_rir()
    h = np.array(oda.rir[0][0], dtype=np.float32)
    h = h[: int(16000 * min(1.2, rt60 * 1.5 + 0.1))]
    h /= np.max(np.abs(h)) + 1e-9
    sf.write(out / f"rir_{n:04d}.wav", h, 16000, subtype='FLOAT'); n += 1
print('bitti', n)
