#!/usr/bin/env python3
"""Piper LibriTTS-R üretecinden (904 konuşmacı) rastgele konuşmacı karışımlarıyla ses üretir.

Satır biçimi (metin dosyası, satır başına bir söz):
  düz metin        -> en-us espeak ile fonemlere çevrilir
  tr:<metin>       -> tr espeak ile fonemlere çevrilir (Türkçe söyleyiş, İngilizce sesler)
  ph:<fonemler>    -> doğrudan fonem girişi (IPA, espeak simgeleri)

Her topluda konuşmacı çiftleri, karışım ağırlığı, hız ve gürültü ayarları rastgele seçilir.
Çıktı: <cikti>/<onek>_<n>.wav (22050 Hz, 16 bit mono).
"""
import argparse
import random
import sys
import unicodedata
import wave
from pathlib import Path

import numpy as np
import torch

PSG = Path(__file__).resolve().parents[1] / "araclar" / "piper-sample-generator"
sys.path.insert(0, str(PSG))
from piper_sample_generator.__main__ import generate_audio, audio_float_to_int16  # noqa: E402
from piper.phonemize_espeak import EspeakPhonemizer  # noqa: E402

import json  # noqa: E402

FON = EspeakPhonemizer()


def fonemler(satir: str):
    if satir.startswith("ph:"):
        return list(unicodedata.normalize("NFD", satir[3:].strip()))
    ses, metin = ("en-us", satir)
    if len(satir) > 3 and satir[2] == ":" and satir[:2] in ("tr", "de", "fr", "nl", "es", "it"):
        ses, metin = satir[:2], satir[3:]
    return [p for cumle in FON.phonemize(ses, metin.strip()) for p in cumle]


def idler(fon, harita):
    ids = list(harita["^"]) + list(harita["_"])
    for p in fon:
        v = harita.get(p)
        if v is not None:
            ids += list(v) + list(harita["_"])
    return ids + list(harita["$"])


def main():
    a = argparse.ArgumentParser()
    a.add_argument("--model", required=True)
    a.add_argument("--metin", required=True)
    a.add_argument("--adet", type=int, required=True)
    a.add_argument("--cikti", required=True)
    a.add_argument("--onek", default="s")
    a.add_argument("--toplu", type=int, default=24)
    a.add_argument("--tohum", type=int, default=1)
    a.add_argument("--hiz", type=float, nargs=2, default=(0.75, 1.35), help="length_scale aralığı")
    a.add_argument("--gurultu", type=float, nargs=2, default=(0.4, 0.9), help="noise_scale aralığı")
    a.add_argument("--sure", type=float, nargs=2, default=(0.5, 1.0), help="noise_scale_w aralığı")
    k = a.parse_args()

    random.seed(k.tohum)
    torch.manual_seed(k.tohum)
    torch.set_num_threads(2)
    model = torch.load(k.model, weights_only=False)
    model.eval()
    if torch.cuda.is_available():          # generate_audio girdileri kendiliğinden ekran kartına taşır
        model.cuda()
    cfg = json.load(open(k.model + ".json", encoding="utf-8"))
    harita, hz, nsp = cfg["phoneme_id_map"], cfg["audio"]["sample_rate"], cfg["num_speakers"]
    satirlar = [s.strip() for s in open(k.metin, encoding="utf-8") if s.strip() and not s.startswith("#")]
    ids_hepsi = [idler(fonemler(s), harita) for s in satirlar]
    out = Path(k.cikti)
    out.mkdir(parents=True, exist_ok=True)
    n = 0
    while n < k.adet:
        b = min(k.toplu, k.adet - n)
        sec = [random.randrange(len(ids_hepsi)) for _ in range(b)]
        ids = [ids_hepsi[i] for i in sec]
        L = max(len(x) for x in ids)
        ids = [x + [1] * (L - len(x)) for x in ids]
        s1 = torch.LongTensor([random.randrange(nsp) for _ in range(b)])
        s2 = torch.LongTensor([random.randrange(nsp) for _ in range(b)])
        with torch.no_grad():
            ses, fs = generate_audio(model, s1, s2, ids, random.random(), random.uniform(*k.gurultu),
                                     random.uniform(*k.sure), random.uniform(*k.hiz), None)
        for i in range(b):
            son = int(fs[i].cpu().flatten().sum().item())
            ses[i, 0, son + 1:] = 0
        a16 = audio_float_to_int16(ses.cpu().numpy())
        for i in range(b):
            d = np.trim_zeros(a16[i].flatten())
            if len(d) < hz * 0.2:
                continue
            with wave.open(str(out / f"{k.onek}_{n:05d}.wav"), "wb") as w:
                w.setframerate(hz)
                w.setsampwidth(2)
                w.setnchannels(1)
                w.writeframes(d.tobytes())
            n += 1
        if n % (k.toplu * 20) < b:
            print(f"{n}/{k.adet}", flush=True)
    print("bitti", n)


if __name__ == "__main__":
    main()
