#!/usr/bin/env python3
"""microWakeWord eğitimi (mixednet, notebook'taki okay_nabu benzeri yapı). Var olan özellik kümelerini kullanır.
Kullanım: egit.py <çıktı klasörü> <adımlar, ör. 12000,4000> [öğrenme hızları, ör. 0.001,0.0002]"""
import os, sys, subprocess, yaml
from pathlib import Path
O = Path(os.environ.get('NOVA_UYANMA', Path.home() / 'nova_uyanma')) / os.environ.get('NOVA_OZELLIK', 'ozellik')
cikti = sys.argv[1]
adimlar = [int(x) for x in sys.argv[2].split(',')]
hizlar = [float(x) for x in (sys.argv[3].split(',') if len(sys.argv) > 3 else ['0.001'] * len(adimlar))]
n = len(adimlar)
adim = sum(adimlar)


def var(ad):
    return (O / ad).exists()


f = [{"features_dir": str(O / 'poz_tts'), "sampling_weight": 2.0, "penalty_weight": 1.0, "truth": True,
      "truncation_strategy": "truncate_start", "type": "mmap"}]
if var('poz_aksan'):
    f.append({"features_dir": str(O / 'poz_aksan'), "sampling_weight": 1.0, "penalty_weight": 1.0, "truth": True,
              "truncation_strategy": "truncate_start", "type": "mmap"})
if var('poz_gercek'):
    f.append({"features_dir": str(O / 'poz_gercek'), "sampling_weight": float(os.environ.get("GERCEK_AGIRLIK", "1.5")), "penalty_weight": 1.5, "truth": True,
              "truncation_strategy": "truncate_start", "type": "mmap"})
if var('neg_konusma'):
    f.append({"features_dir": str(O / 'neg_konusma'), "sampling_weight": 10.0, "penalty_weight": 1.0, "truth": False,
              "truncation_strategy": "random", "type": "mmap"})
if var('neg_zor'):
    f.append({"features_dir": str(O / 'neg_zor'), "sampling_weight": float(os.environ.get("ZOR_AGIRLIK", "4.0")), "penalty_weight": 1.0, "truth": False,
              "truncation_strategy": "random", "type": "mmap"})
if var('neg_ortam'):
    f.append({"features_dir": str(O / 'neg_ortam'), "sampling_weight": 5.0, "penalty_weight": 1.0, "truth": False,
              "truncation_strategy": "random", "type": "mmap"})
if var('neg_gercek'):
    f.append({"features_dir": str(O / 'neg_gercek'), "sampling_weight": 3.0, "penalty_weight": 1.5, "truth": False,
              "truncation_strategy": "random", "type": "mmap"})
if var('ortam_test'):
    f.append({"features_dir": str(O / 'ortam_test'), "sampling_weight": 0.0, "penalty_weight": 1.0, "truth": False,
              "truncation_strategy": "split", "type": "mmap"})
# 2.9.38: microWakeWord'ün hazır negatif özellikleri (gerçek konuşma, müzik, ev gürültüsü; huggingface kahrendt/microwakeword).
# $NOVA_UYANMA/hazir_negatif altına açılmışsa kullanılır; dinner_party_eval_kisa
# (ambiyans_kes.py) eğitim sırasında saatte yanlış uyanmayı ölçer, eğitime girmez.
H = O.parent / 'hazir_negatif'
for ad, agirlik in (('speech', 10.0), ('dinner_party', 10.0), ('no_speech', 5.0)):
    if (H / ad).exists():
        f.append({"features_dir": str(H / ad), "sampling_weight": agirlik, "penalty_weight": 1.0, "truth": False,
                  "truncation_strategy": "random", "type": "mmap"})
if (H / 'dinner_party_eval_kisa').exists():
    f.append({"features_dir": str(H / 'dinner_party_eval_kisa'), "sampling_weight": 0.0, "penalty_weight": 1.0, "truth": False,
              "truncation_strategy": "split", "type": "mmap"})
c = {"window_step_ms": 10, "train_dir": cikti, "features": f,
     "training_steps": adimlar, "positive_class_weight": [1] * n, "negative_class_weight": [20] * n,
     "learning_rates": hizlar, "batch_size": 128,
     "time_mask_max_size": [0] * n, "time_mask_count": [0] * n, "freq_mask_max_size": [0] * n, "freq_mask_count": [0] * n,
     "eval_step_interval": min(500, max(100, adim // 10)), "clip_duration_ms": 1500,
     "target_minimization": 0.9, "minimization_metric": None, "maximization_metric": "average_viable_recall"}
os.makedirs(cikti, exist_ok=True)
yol = os.path.join(cikti, 'egitim.yaml')
yaml.dump(c, open(yol, 'w'))
komut = [sys.executable, '-m', 'microwakeword.model_train_eval', f'--training_config={yol}', '--train', '1',
         '--restore_checkpoint', '1', '--test_tf_nonstreaming', '0', '--test_tflite_nonstreaming', '0',
         '--test_tflite_nonstreaming_quantized', '0', '--test_tflite_streaming', '0',
         '--test_tflite_streaming_quantized', '1', '--use_weights', 'best_weights', 'mixednet',
         '--pointwise_filters', '64,64,64,64', '--repeat_in_block', '1, 1, 1, 1',
         '--mixconv_kernel_sizes', '[5], [7,11], [9,15], [23]', '--residual_connection', '0,0,0,0',
         '--first_conv_filters', '32', '--first_conv_kernel_size', '5', '--stride', '3']
print(' '.join(komut), flush=True)
sys.exit(subprocess.call(komut))
