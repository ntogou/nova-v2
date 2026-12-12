#!/usr/bin/env python3
"""Nova'nın C++ motoru (t_mww --dok) ile Python'un (pymicro-features + LiteRT) aynı sonucu verdiğini sınar.
Kullanım: parite.py <model.tflite> <dok.bin> <wav...>"""
import sys, numpy as np, soundfile as sf
from pymicro_features import MicroFrontend
from ai_edge_litert.interpreter import Interpreter

model, dokyol, wavlar = sys.argv[1], sys.argv[2], sys.argv[3:]
b = open(dokyol, 'rb').read()
dosyalar, F, P, i = [], [], [], 0
while i < len(b):
    t = b[i:i+1]; i += 1
    if t == b'F': F.append(np.frombuffer(b[i:i+40], np.int8)); i += 40
    elif t == b'P': P.append(b[i]); i += 1
    elif t == b'E': dosyalar.append((np.array(F), np.array(P))); F, P = [], []

def py_ozellik(wav):
    d, sr = sf.read(wav, dtype='int16'); assert sr == 16000
    fe = MicroFrontend(); out = []; raw = d.tobytes(); j = 0
    while j + 320 <= len(raw):
        r = fe.process_samples(raw[j:j+320]); j += r.samples_read * 2
        if r.features: out.append(r.features)
    u16 = np.rint(np.array(out, np.float64) * 25.6).astype(np.int64)        # ön ucun tamsayı çıkışı
    return np.clip((u16 * 256 + 333) // 666 - 128, -128, 127).astype(np.int8)

def litert(feats):
    from ai_edge_litert.interpreter import OpResolverType
    it = Interpreter(model_path=model, experimental_op_resolver_type=OpResolverType.BUILTIN_REF); it.allocate_tensors()
    gi, co = it.get_input_details()[0], it.get_output_details()[0]
    adim = gi['shape'][1]; ps = []
    for k in range(0, len(feats) - adim + 1, adim):
        it.set_tensor(gi['index'], feats[k:k+adim][None]); it.invoke()
        ps.append(int(it.get_tensor(co['index'])[0][0]))
    return np.array(ps)

top_oz = top_p = fark_oz = 0; enfazla = 0
for (cf, cp), w in zip(dosyalar, wavlar):
    pf = py_ozellik(w)
    n = min(len(pf), len(cf)); fark_oz += int((pf[:n] != cf[:n]).sum()); top_oz += n * 40
    pp = litert(cf)
    m = min(len(pp), len(cp)); d = np.abs(pp[:m].astype(int) - cp[:m].astype(int))
    top_p += m; enfazla = max(enfazla, int(d.max()) if m else 0)
    print(f"{w}: özellik {len(cf)} (py {len(pf)}), farklı değer {(pf[:n] != cf[:n]).sum()}; olasılık {m}, en büyük fark {d.max() if m else 0}")
print(f"TOPLAM: özellik farkı {fark_oz}/{top_oz}, olasılık en büyük farkı {enfazla} / 255")
