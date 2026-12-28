#!/usr/bin/env python3
"""dinner_party_eval doğrulama kümesinden 4 x 15 dakikalık kesit alır (hazir_negatif/dinner_party_eval_kisa).
Tamamı (9,7 saat) eğitim doğrulamasında 100 ms'lik pencerelere bölünür ve 8 GB belleğe sığmaz."""
import os
import numpy as np
from pathlib import Path
from mmap_ninja.ragged import RaggedMmap
H = Path(os.environ.get('NOVA_UYANMA', Path.home() / 'nova_uyanma')) / 'hazir_negatif'
r = RaggedMmap(str(H / 'dinner_party_eval/validation_ambient/chime6_dev_eval_mmap'))
hedef = H / 'dinner_party_eval_kisa/validation_ambient/chime6_mmap'
hedef.parent.mkdir(parents=True, exist_ok=True)
RaggedMmap.from_generator(out_dir=str(hedef), sample_generator=(np.array(r[i][200000:290000]) for i in range(len(r))), batch_size=1)
print('yazıldı:', hedef)
