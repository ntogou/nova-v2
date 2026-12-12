# Özel "Hey Nova" modeli: eğitim betikleri (2.9.33)

Claude'un konteynerinde çalıştı (`/home/claude/uyanma`; yollar betiklerin içinde sabit). Sıra:

1. `kur_ortam.sh`: iki Python ortamı (venv_tts: torch + piper; venv_mww: tensorflow + microWakeWord).
2. `tts_uret.py`: Piper LibriTTS-R üretecinden yapay ses (`metin/pozitif.txt`, `yakin.txt`, `zor.txt`, `turkce.txt`, `ingilizce.txt`).
3. `rir_uret.py` (oda yankısı), `arkaplan_uret.py` (arka plan).
4. `bolutle.py <kayıt klasörü>`: Nova'dan indirilen `nova_heynova_*.wav` / `nova_sozsuz_*.wav` kayıtlarını böler.
5. `ozellik_hazirla.py poz_tts poz_gercek neg_konusma neg_en neg_zor neg_ortam ortam_test`: microWakeWord özellikleri.
6. `egit.py <çıktı> 14000,6000 0.001,0.0002` (`ZOR_AGIRLIK` ortam değişkeni: zor negatiflerin ağırlığı).
7. `degerlendir.py` / `ozet.sh`: modeli Nova'nın C++ motoruyla (tests/nova_live_masaustu/t_mww) dener, eşik taraması.
8. `model_gom.py`: modeli `nova_live/heynova_mww.c/.h` olarak gömer (eşikler).

`parite.py`: Nova'nın C++ ses özelliklerinin eğitimdekiyle (pymicro-features) bit bit aynı olduğunu sınar.
