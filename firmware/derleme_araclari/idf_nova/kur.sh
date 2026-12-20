#!/bin/bash
# Nova V2 — ESP-IDF derlemesinin bileşenlerini hazırlar (Aşama 1, 2.9.18). Linux ya da WSL'de çalışır.
#
# Kullanım:
#   kur.sh <hedef> <Arduino kütüphaneleri> <esp32s3-libs 3.3.12>
#     hedef:                  bileşenlerin kurulacağı klasör (ör. ~/nova_idf_bilesen)
#     Arduino kütüphaneleri:  Adafruit_BusIO, Adafruit_GFX_Library, Adafruit_ST7735_and_ST7789_Library'nin
#                             bulunduğu klasör (Windows'ta Belgeler\Arduino\libraries)
#     esp32s3-libs:           Arduino15\packages\esp32\tools\esp32s3-libs\3.3.12 (esp_new_jpeg buradan)
#   Sonra:  export NOVA_BILESEN=<hedef>/bilesen ; firmware/nova_idf içinde derle.sh
#
# Neden böyle: ESP-IDF'in bileşen yöneticisi registry'den indirir; konteyner registry'ye ulaşamıyor. Bu yüzden
# bileşen yöneticisi kapalı (IDF_COMPONENT_MANAGER=0) ve her şey GitHub'dan, Arduino 3.3.12'nin kullandığı
# sürümlerle (esp32s3-libs/3.3.12/versions.txt) kuruluyor:
#   ESP-IDF v5.5.5, arduino-esp32 3.3.12, esp-sr 2.5.3, esp-dl 3.3.11, dl_fft 0.7.0, esp-dsp 1.8.0, mdns 1.13.1,
#   esp_new_jpeg 1.0.2 (registry'de de yalnızca derlenmiş kütüphane), Adafruit kütüphaneleri bilgisayardaki sürüm.
#   WebRTC (Aşama 1 Adım 8'den beri, NOVA_RTC=1 derlemesi): esp_peer 1.5.8 (esp-webrtc-solution dc3ab92),
#   esp_libsrtp 1.0.0 ve esp_audio_codec 2.6.2 (esp-adf-libs 7162d32); WebRTC deneme programıyla aynı sürümler.
#   2.9.22: esp_peer'in derlenmiş kütüphanesindeki malloc/calloc/realloc, derlemede objcopy'yle nova_peer_* adına
#   çevrilir (ekler/esp_peer_psram.patch); Nova bunları PSRAM'den verir (iç RAM WebRTC oturumunda yetmiyordu).
#   2.9.33: özel "Hey Nova" modeli (microWakeWord): esp-tflite-micro 1.4.1 ve esp-nn 1.5.0 (ESPHome'un micro_wake_word
#   bileşeniyle aynı sürümler), ses özellikleri için pymicro-features 2.0.2'nin C kodu (eğitimdekiyle aynı; mikro_ozellik).
# Kaynak adresleri NOVA_GIT ile değiştirilebilir (ör. yerel kopyalar: NOVA_GIT=/yol/klonlar).
set -e
H=$(cd "$(dirname "$0")" && pwd)
D=${1:?hedef klasör}; LIB=${2:?Arduino kütüphaneleri klasörü}; S3=${3:?esp32s3-libs/3.3.12 klasörü}
GIT=${NOVA_GIT:-https://github.com/espressif}
GIT_RH=${NOVA_GIT_RH:-https://github.com/rhasspy}
mkdir -p "$D/kaynak" "$D/bilesen"
D=$(cd "$D" && pwd)
cd "$D/kaynak"

klon() {  # klon <depo> <klasör> <sürüm> [kaynak kökü]
  [ -d "$2/.git" ] || git clone -q "${4:-$GIT}/$1" "$2"
  git -C "$2" -c advice.detachedHead=false checkout -q -f "$3"
  echo "  $2: $3"
}
echo "Kaynaklar:"
klon arduino-esp32 arduino 3.3.12
klon esp-sr esp-sr 0a6e15d            # 2.5.3
klon esp-dl esp-dl v3.3.11
klon esp-dsp esp-dsp v1.8.0
klon esp-protocols esp-protocols mdns-v1.13.1
klon esp-webrtc-solution esp-webrtc-solution dc3ab92
klon esp-adf-libs esp-adf-libs 7162d32
klon esp-tflite-micro esp-tflite-micro v1.4.1        # 5d505b5
klon esp-nn esp-nn v1.5.0
klon pymicro-features pymicro-features v2.0.2 "$GIT_RH"   # 96bd69c

echo "Yamalar (bileşen yöneticisinin otomatik eklediği bağımlılıklar açıkça):"
git -C arduino apply "$H/ekler/arduino.patch" && echo "  arduino/CMakeLists.txt"
git -C esp-sr apply "$H/ekler/esp-sr.patch" && echo "  esp-sr/CMakeLists.txt"
git -C esp-webrtc-solution apply "$H/ekler/esp_peer_srtp.patch" && echo "  esp_peer/CMakeLists.txt (esp_libsrtp bağımlılığı)"
git -C esp-webrtc-solution apply "$H/ekler/esp_peer_psram.patch" && echo "  esp_peer/CMakeLists.txt (kütüphanenin malloc'u PSRAM'e, 2.9.22)"
git -C esp-tflite-micro apply "$H/ekler/esp-tflite-micro.patch" && echo "  esp-tflite-micro/CMakeLists.txt (esp-nn bağımlılığı, 2.9.33)"

# dl_fft 0.7.0: esp-dl deposunda tools/dl_fft (1fe6198 "add shared FFT table" = 0.7.0)
rm -rf dl_fft_070 && mkdir dl_fft_070 && git -C esp-dl archive 1fe6198 tools/dl_fft | tar -x -C dl_fft_070

B="$D/bilesen"
cd "$B"
ln -sfn ../kaynak/arduino arduino
ln -sfn ../kaynak/esp-sr esp-sr
ln -sfn ../kaynak/esp-dl/esp-dl espressif__esp-dl
ln -sfn ../kaynak/esp-dsp espressif__esp-dsp
ln -sfn ../kaynak/dl_fft_070/tools/dl_fft espressif__dl_fft
ln -sfn ../kaynak/esp-protocols/components/mdns mdns
ln -sfn ../kaynak/esp-webrtc-solution/components/esp_peer esp_peer
ln -sfn ../kaynak/esp-adf-libs/esp_libsrtp esp_libsrtp
ln -sfn ../kaynak/esp-adf-libs/esp_audio_codec esp_audio_codec
ln -sfn ../kaynak/esp-tflite-micro esp-tflite-micro
ln -sfn ../kaynak/esp-nn espressif__esp-nn
rm -rf mikro_ozellik && mkdir mikro_ozellik && cp -r ../kaynak/pymicro-features/tensorflow ../kaynak/pymicro-features/kissfft mikro_ozellik/ \
  && cp "$H/ekler/mikro_ozellik/CMakeLists.txt" mikro_ozellik/
for d in cjson espressif__cjson dl_fft; do rm -rf $d; cp -r "$H/ekler/$d" $d; done
rm -rf esp_new_jpeg && mkdir -p esp_new_jpeg/lib && cp "$H/ekler/esp_new_jpeg/CMakeLists.txt" esp_new_jpeg/ \
  && cp -r "$S3/include/espressif__esp_new_jpeg/include" esp_new_jpeg/ && cp "$S3/lib/libesp_new_jpeg.a" esp_new_jpeg/lib/

# Adafruit kütüphaneleri: kaynaklar bilgisayardaki Arduino kütüphanelerinden, CMakeLists ekler/'den
ada() {  # ada <bileşen adı> <kütüphane klasörü>
  rm -rf "$1" && cp -r "$LIB/$2" "$1" && cp "$H/ekler/$1/CMakeLists.txt" "$1/"
  # GFX 1.x kaynakları kökte (2.0.0'da src/ altında): CMakeLists o düzene çevrilir (WSL'deki 1.13.0, 30 Kasım)
  if grep -q '"src/' "$1/CMakeLists.txt" && [ ! -d "$1/src" ]; then
    sed -i 's#"src/#"#g; s#INCLUDE_DIRS "src"#INCLUDE_DIRS "."#' "$1/CMakeLists.txt"
  fi
  echo "  $1: $(grep '^version' "$1/library.properties" | cut -d= -f2)"
}
echo "Adafruit:"
ada Adafruit_BusIO Adafruit_BusIO
ada Adafruit-GFX-Library Adafruit_GFX_Library
ada Adafruit-ST7735-Library Adafruit_ST7735_and_ST7789_Library
echo "Tamam: export NOVA_BILESEN=$B"
