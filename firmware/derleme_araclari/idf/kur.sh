#!/bin/bash
# WebRTC deneme programı (firmware/nova_webrtc_deneme) için ESP-IDF v5.5.5 + bileşenler (22 Kasım 2026).
# Component Registry (components.espressif.com) ve dl.espressif.com bu ortamdan erişilemiyor; bileşenler GitHub'dan.
# Aynı adımlar 22 Kasım'da elle yapıldı; bu betik onların sırası (betik olarak baştan sona yeniden koşulmadı).
# Kullanım: kur.sh [hedef klasör]   (varsayılan $HOME/nova_idf_deneme)
set -e
I=${1:-$HOME/nova_idf_deneme}
H=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$I" && cd "$I"
[ -d esp-idf ] || git clone -q -b v5.5.5 --depth 1 --recursive --shallow-submodules https://github.com/espressif/esp-idf.git
export IDF_PYTHON_CHECK_CONSTRAINTS=no            # kısıt dosyası dl.espressif.com'da: erişilemiyor
(cd esp-idf && ./install.sh esp32s3)
[ -d esp-webrtc-solution ] || git clone -q --depth 1 https://github.com/espressif/esp-webrtc-solution.git   # esp_peer 1.5.8 (dc3ab92)
[ -d esp-adf-libs ] || git clone -q --depth 1 https://github.com/espressif/esp-adf-libs.git                 # esp_audio_codec 2.6.2, esp_libsrtp (7162d32)
[ -d esp-protocols ] || git clone -q --depth 1 https://github.com/espressif/esp-protocols.git               # mdns (08d93b7)
# Registry, esp_peer'in esp_libsrtp bağımlılığını idf_component.yml'den ekliyor; elle derlemede CMake'e yazılır
(cd esp-webrtc-solution && git apply --check "$H/esp_peer_srtp.patch" 2>/dev/null && git apply "$H/esp_peer_srtp.patch" || true)
mkdir -p bilesen
ln -sfn ../esp-webrtc-solution/components/esp_peer bilesen/esp_peer
ln -sfn ../esp-adf-libs/esp_libsrtp bilesen/esp_libsrtp
ln -sfn ../esp-adf-libs/esp_audio_codec bilesen/esp_audio_codec
ln -sfn ../esp-protocols/components/mdns bilesen/mdns
cp "$H/env.sh" "$I/env.sh"
echo "tamam. Derleme: cd firmware/nova_webrtc_deneme && bash -c '. $I/env.sh; export NOVA_RTC_BILESEN=$I/bilesen IDF_COMPONENT_MANAGER=0; idf.py build'"
