#!/usr/bin/env python3
"""Arka plan sesleri (16 kHz, 10 sn): uğultu (birkaç konuşmacı üst üste), televizyon gibi tek konuşmacı, gürültü
(pembe/kahverengi, vantilatör, şebeke uğultusu), müziğe benzer tonlar. Konuşmalar Piper negatiflerinden (veri/tts/en, tr).
Kullanım: arkaplan_uret.py <çıktı> <tts_kök>"""
import sys, glob, numpy as np, soundfile as sf, librosa
from pathlib import Path
out = Path(sys.argv[1]); out.mkdir(parents=True, exist_ok=True)
kok = Path(sys.argv[2]); rng = np.random.default_rng(5); HZ = 16000; N = 10 * HZ
konusma = sorted(glob.glob(str(kok / 'en/*.wav'))) + sorted(glob.glob(str(kok / 'tr/*.wav'))) + sorted(glob.glob(str(kok / 'yakin/*.wav')))[:800]
onbellek = {}
def oku(f):
    if f not in onbellek:
        d, sr = sf.read(f, dtype='float32'); onbellek[f] = librosa.resample(d, orig_sr=sr, target_sr=HZ)
    return onbellek[f]
def norm(x, db): x = x / (np.sqrt(np.mean(x**2)) + 1e-9); return x * 10 ** (db / 20)
def yaz(ad, x): x = np.clip(x, -0.99, 0.99); sf.write(out / ad, x.astype(np.float32), HZ, subtype='PCM_16')
def renkli(us):  # 1/f^us gürültü
    X = np.fft.rfft(rng.normal(size=N)); f = np.arange(len(X)); f[0] = 1
    return np.fft.irfft(X / f ** (us / 2), N)
def akis(n_kisi):
    x = np.zeros(N)
    for _ in range(n_kisi):
        t = int(rng.uniform(-1, 1) * HZ)
        while t < N:
            s = norm(oku(konusma[rng.integers(len(konusma))]), rng.uniform(-6, 0))
            a, b = max(t, 0), min(t + len(s), N)
            if b > a: x[a:b] += s[a - t:b - t]
            t += len(s) + int(rng.uniform(0.1, 0.8) * HZ)
    return x
for i in range(160): yaz(f'ugultu_{i:03d}.wav', norm(akis(int(rng.integers(3, 7))), -24))
for i in range(120): yaz(f'tv_{i:03d}.wav', norm(akis(1), -22) + norm(renkli(1), -50))
t = np.arange(N) / HZ
for i in range(60):
    tur = i % 4
    if tur == 0: x = renkli(1)                                   # pembe
    elif tur == 1: x = renkli(2)                                 # kahverengi
    elif tur == 2:                                               # vantilatör: bant gürültüsü + yavaş dalgalanma
        x = renkli(1.5) * (1 + 0.3 * np.sin(2 * np.pi * rng.uniform(0.5, 3) * t))
        x += 0.3 * np.sin(2 * np.pi * rng.uniform(80, 200) * t)
    else:                                                        # şebeke uğultusu + hafif gürültü
        x = sum(np.sin(2 * np.pi * 50 * k * t + rng.uniform(0, 6)) / k for k in range(1, 8)) + 0.2 * renkli(0)
    yaz(f'gurultu_{i:03d}.wav', norm(x, rng.uniform(-40, -20)))
for i in range(60):                                              # müziğe benzer: akorlar + vuruş
    x = np.zeros(N); bpm = rng.uniform(70, 140); vur = 60 / bpm
    for k in range(int(10 / vur)):
        a = int(k * vur * HZ); L = min(int(vur * HZ * 2), N - a)
        if L <= 0: break
        kok_f = 110 * 2 ** (rng.integers(0, 24) / 12); tt = np.arange(L) / HZ; zarf = np.exp(-tt * rng.uniform(1, 4))
        for oran in (1, 1.26, 1.5, 2):
            x[a:a + L] += zarf * np.sin(2 * np.pi * kok_f * oran * tt) * rng.uniform(0.2, 1)
        if rng.random() < 0.7:
            b = min(int(0.05 * HZ), N - a); x[a:a + b] += rng.normal(size=b) * np.exp(-np.arange(b) / 200) * 2
    yaz(f'muzik_{i:03d}.wav', norm(x, rng.uniform(-30, -18)))
print('bitti', len(list(out.glob('*.wav'))))
