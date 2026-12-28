#!/bin/bash
# İki ayrı Python ortamı: tts (torch + piper) ve mww (tensorflow + microWakeWord)
set -e
cd "${NOVA_UYANMA:-$HOME/nova_uyanma}"
uv venv -q --python 3.12 venv_tts
uv venv -q --python 3.12 venv_mww
VIRTUAL_ENV=venv_tts uv pip install -q "torch==2.6.0" "torchaudio==2.6.0" "piper-tts==1.3.0" "audiomentations==0.33.0" webrtcvad soundfile "numpy>=2,<3" && echo TTS_OK
VIRTUAL_ENV=venv_mww uv pip install -q "git+https://github.com/whatsnowplaying/audio-metadata@d4ebb238e6a401bb1a5aaaac60c9e2b3cb30929f" && \
VIRTUAL_ENV=venv_mww uv pip install -q -e araclar/microWakeWord pymicro-wakeword "datasets==3.6.0" tensorboard pyroomacoustics soundfile && echo MWW_OK
df -h /home | tail -1
