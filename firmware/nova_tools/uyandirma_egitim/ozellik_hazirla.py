#!/usr/bin/env python3
"""microWakeWord eğitim özellikleri (RaggedMmap):
  ozellik/poz_tts     : Piper "Hey Nova" (yankı + arka plan + kazanç), eğitim/doğrulama/test
  ozellik/poz_gercek  : kullanıcının Nova mikrofonundan kesilmiş "Hey Nova"ları (varsa; çok tekrarla)
  ozellik/neg_konusma : benzer sözler + Türkçe/İngilizce cümleler (yankı + arka plan)
  ozellik/neg_ortam   : arka plan sesleri (konuşma yok ya da uğultu), ve kullanıcının sözsüz kayıtları
  ozellik/ortam_test  : uzun karışık akış (doğrulama/test "ambient": saatte yanlış uyanma)
Kullanım: ozellik_hazirla.py <kume...>   (kume: poz_tts poz_gercek neg_konusma neg_ortam ortam_test)"""
import os, sys, glob, random
import numpy as np, soundfile as sf
from pathlib import Path
from mmap_ninja.ragged import RaggedMmap
from microwakeword.audio.augmentation import Augmentation
from microwakeword.audio.clips import Clips
from microwakeword.audio.spectrograms import SpectrogramGeneration

K = Path(os.environ.get('NOVA_UYANMA', Path.home() / 'nova_uyanma')); V = K / 'veri'; O = K / os.environ.get('NOVA_OZELLIK', 'ozellik')
RIR = [str(V / 'rir')]
ARKA = [str(V / 'arkaplan')] + ([str(V / 'gercek_arka')] if (V / 'gercek_arka').exists() else [])


# Ön işleyici (gürültü kestirimi sıfırdan başlar) ilk ~1 sn'de büyük değerler üretir. Bu açılış izi eğitim penceresine
# girerse model sözü değil izi öğrenir: 22 Aralık modeli kesimlerde %95, kesintisiz akışta %0-10 tanıyordu.
# Bu yüzden kesimler ISIN_S kadar uzun üretilir ve baştaki kısım atılır (kartta ön işleyici hep ısınmıştır).
ISIN_S = 1.7


def isinmis(gen, kare=None):
    """Baştaki ISIN_S'i atar; kare verilirse yalnız son 'kare' özelliği bırakır."""
    at = int(ISIN_S * 100)
    for s in gen:
        if s.shape[0] <= at + 50: continue
        yield s[-min(kare, s.shape[0] - at):] if kare else s[at:]


def kaydet(gen, hedef):
    hedef = str(hedef)
    if os.path.exists(hedef):
        print('var, atlandı:', hedef); return
    os.makedirs(os.path.dirname(hedef), exist_ok=True)
    RaggedMmap.from_generator(out_dir=hedef, sample_generator=gen, batch_size=200, verbose=False)
    print('yazıldı:', hedef, len(RaggedMmap(hedef)))


def poz(kaynak, ad, tekrar_egitim, bolum=0.1):
    clips = Clips(input_directory=kaynak, file_pattern='*.wav', max_clip_duration_s=None, remove_silence=False,
                  random_split_seed=10, split_count=bolum)
    aug = Augmentation(augmentation_duration_s=2.3 + ISIN_S,   # eğitim son 204 özelliği kullanır
                       augmentation_probabilities={"SevenBandParametricEQ": 0.15, "TanhDistortion": 0.1, "PitchShift": 0.1,
                                                   "BandStopFilter": 0.1, "AddColorNoise": 0.25, "AddBackgroundNoise": 0.9,
                                                   "Gain": 1.0, "RIR": 0.6},
                       impulse_paths=RIR, background_paths=ARKA, background_min_snr_db=-3, background_max_snr_db=15,
                       min_gain_db=-30, max_gain_db=0, min_jitter_s=0.195, max_jitter_s=0.205)
    for bol, sp, tekrar, kay in (('training', 'train', tekrar_egitim, 5), ('validation', 'validation', 1, 5),
                                 ('testing', 'test', 1, 1)):
        g = SpectrogramGeneration(clips=clips, augmenter=aug, slide_frames=kay, step_ms=10)
        kaydet(isinmis(g.spectrogram_generator(split=sp, repeat=tekrar), 224), O / ad / bol / 'wakeword_mmap')


def neg(kaynaklar, ad, sure, tekrar=1, olas=None, jitter=(0.0, 0.0)):
    for i, kaynak in enumerate(kaynaklar):
        clips = Clips(input_directory=kaynak, file_pattern='*.wav', max_clip_duration_s=None, remove_silence=False,
                      random_split_seed=20, split_count=0.05)
        aug = Augmentation(augmentation_duration_s=sure + ISIN_S if sure else None,
                           augmentation_probabilities=olas or {"SevenBandParametricEQ": 0.1, "PitchShift": 0.1,
                                                               "AddColorNoise": 0.2, "AddBackgroundNoise": 0.5,
                                                               "Gain": 1.0, "RIR": 0.5},
                           impulse_paths=RIR, background_paths=ARKA, background_min_snr_db=0, background_max_snr_db=20,
                           min_gain_db=-30, max_gain_db=0, truncate_randomly=True,
                           min_jitter_s=jitter[0], max_jitter_s=jitter[1])
        for bol, sp, t in (('training', 'train', tekrar), ('validation', 'validation', 1), ('testing', 'test', 1)):
            g = SpectrogramGeneration(clips=clips, augmenter=aug, slide_frames=None, step_ms=10)
            kaydet(isinmis(g.spectrogram_generator(split=sp, repeat=t)), O / ad / bol / f'{Path(kaynak).name}_mmap')


def ortam_akisi(hedef_wav, dakika, tohum):
    """Uzun karışık akış: arka plan + aralıklı negatif konuşma (+ sözsüz gerçek kayıtlar varsa); "Hey Nova" yok."""
    rng = np.random.default_rng(tohum); HZ = 16000; N = int(dakika * 60 * HZ)
    import librosa
    arka = sorted(glob.glob(str(V / 'arkaplan/*.wav'))) + sorted(glob.glob(str(V / 'gercek_arka/*.wav')))
    soz = sorted(glob.glob(str(V / 'tts/yakin/*.wav'))) + sorted(glob.glob(str(V / 'tts/tr/*.wav'))) + \
          sorted(glob.glob(str(V / 'tts/en/*.wav')))
    rng.shuffle(soz); soz = soz[:3000]
    x = np.zeros(N, np.float32); t = 0
    while t < N:
        d, sr = sf.read(arka[rng.integers(len(arka))], dtype='float32')
        b = min(len(d), N - t); x[t:t + b] += d[:b] * 10 ** (rng.uniform(-6, 6) / 20); t += b
    t = int(rng.uniform(0, 2) * HZ)
    while t < N:
        d, sr = sf.read(soz[rng.integers(len(soz))], dtype='float32')
        d = librosa.resample(d, orig_sr=sr, target_sr=HZ) * 10 ** (rng.uniform(-30, -6) / 20)
        b = min(len(d), N - t); x[t:t + b] += d[:b]; t += b + int(rng.exponential(2.5) * HZ)
    os.makedirs(os.path.dirname(hedef_wav), exist_ok=True)
    sf.write(hedef_wav, np.clip(x, -1, 1), HZ, subtype='PCM_16')


def ortam_test():
    for bol, tohum, dk in (('validation_ambient', 1, 40), ('testing_ambient', 2, 40)):
        d = K / 'veri' / 'akis' / bol
        if not d.exists() or not list(d.glob('*.wav')):
            for j in range(4):
                ortam_akisi(str(d / f'akis_{j}.wav'), dk / 4, tohum * 10 + j)
        clips = Clips(input_directory=str(d), file_pattern='*.wav', max_clip_duration_s=None, remove_silence=False)
        g = SpectrogramGeneration(clips=clips, augmenter=None, slide_frames=None, step_ms=10)
        kaydet(g.spectrogram_generator(), O / 'ortam_test' / bol / 'akis_mmap')


if __name__ == '__main__':
    random.seed(1); np.random.seed(1)
    for k in sys.argv[1:]:
        if k == 'poz_tts': poz(str(V / 'tts/poz'), 'poz_tts', 1)
        elif k == 'poz_aksan': poz(str(V / 'tts/poz_aksan'), 'poz_aksan', 2)
        elif k == 'poz_gercek': poz(str(V / 'gercek_poz'), 'poz_gercek', 10, bolum=0.15)
        elif k == 'neg_konusma': neg([str(V / 'tts/yakin'), str(V / 'tts/tr')], 'neg_konusma', 3.0, 1)
        elif k == 'neg_en': neg([str(V / 'tts/en')], 'neg_konusma', 3.0, 1)
        elif k == 'neg_zor': neg([str(V / 'tts/zor')], 'neg_zor', 2.3, 2, jitter=(0.05, 0.4))
        elif k == 'neg_ortam':
            kay = [str(V / 'arkaplan')] + ([str(V / 'gercek_arka')] if (V / 'gercek_arka').exists() else [])
            neg(kay, 'neg_ortam', None, 3, {"AddColorNoise": 0.3, "Gain": 1.0, "RIR": 0.3})
        elif k == 'ortam_test': ortam_test()
        else: print('bilinmeyen küme', k)
