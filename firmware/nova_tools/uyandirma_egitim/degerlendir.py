#!/usr/bin/env python3
"""Modeli Nova'nın kartta çalışan C++ koduyla (t_mww, TFLite Micro) WAV'lar üzerinde dener; eşik taraması yapar.
Her dosya için olasılık dizisi alınır, kartın karar mantığı (son N olasılığın ortalaması > eşik; kurulumdan ve
duyulduktan sonra 100 özellik ısınma) Python'da tekrarlanır.
Kullanım:
  degerlendir.py <model.tflite> poz <wav dizini|dosyalar...>    -> her eşikte kaç dosyada en az bir kez duyuldu
  degerlendir.py <model.tflite> neg <wav...>                    -> her eşikte toplam yanlış uyanma, saat başına
  degerlendir.py <model.tflite> say <wav...>                    -> uzun kayıtta kaç kez duyuldu (eşik başına)
"""
import sys, os, glob, subprocess, tempfile
import numpy as np
T_MWW = os.environ.get('T_MWW', '/tmp/t_mww')
ESIKLER = [0.5, 0.6, 0.7, 0.8, 0.85, 0.9, 0.93, 0.95, 0.97, 0.98, 0.99]


def olasiliklar(model, wavlar):
    with tempfile.NamedTemporaryFile(suffix='.bin', delete=False) as f:
        dok = f.name
    sonuc = []
    for i in range(0, len(wavlar), 200):
        parca = wavlar[i:i + 200]
        subprocess.run([T_MWW, model, '255', '5', '--dok', dok] + parca, check=True, stdout=subprocess.DEVNULL)
        b = open(dok, 'rb').read(); j = 0; P = []
        while j < len(b):
            t = b[j:j + 1]; j += 1
            if t == b'F': j += 40
            elif t == b'P': P.append(b[j]); j += 1
            elif t == b'E': sonuc.append(np.array(P, np.int32)); P = []
    os.unlink(dok)
    return sonuc


def say(P, esik, pencere=5):
    """Kartın mantığı (uyanma_mww.cpp): her çıkarım (3 özellik) sonrası pencere ortalaması; ısınma 100 özellik."""
    e = int(round(esik * 255)); son = [0] * pencere; si = 0; isinma = 100; n = 0
    for p in P:
        si = (si + 1) % pencere; son[si] = p
        if isinma == 0 and sum(son) > e * pencere:
            n += 1; son = [0] * pencere; si = 0; isinma = 100
            continue
        # ısınma her özellikte (3 özellik = 1 çıkarım) son olasılık eşiğin altındaysa azalır
        for _ in range(3):
            if isinma > 0 and son[si] < e: isinma -= 1
    return n


def dosyalar(arglar):
    out = []
    for a in arglar:
        out += sorted(glob.glob(os.path.join(a, '*.wav'))) if os.path.isdir(a) else [a]
    return out


if __name__ == '__main__':
    model, kip, w = sys.argv[1], sys.argv[2], dosyalar(sys.argv[3:])
    Ps = olasiliklar(model, w)
    if kip == 'poz':
        print(f'{len(w)} pozitif dosya')
        for e in ESIKLER:
            yak = sum(1 for P in Ps if say(P, e) > 0)
            print(f'  eşik {e:.2f}: duyuldu {yak}/{len(w)} = %{100 * yak / len(w):.1f}')
    elif kip == 'neg':
        sure = sum(len(P) * 0.03 for P in Ps) / 3600
        print(f'{len(w)} negatif dosya, {sure * 60:.1f} dk')
        for e in ESIKLER:
            n = sum(say(P, e) for P in Ps)
            print(f'  eşik {e:.2f}: yanlış uyanma {n} (saatte {n / max(sure, 1e-9):.2f})')
    else:
        for f, P in zip(w, Ps):
            print(os.path.basename(f), ' '.join(f'{e:.2f}:{say(P, e)}' for e in ESIKLER),
                  f'| en yüksek ortalama {max(np.convolve(P, np.ones(5) / 5, "valid")) / 255 if len(P) >= 5 else 0:.2f}')
