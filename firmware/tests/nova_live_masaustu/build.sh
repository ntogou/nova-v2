#!/bin/bash
# Masaüstü testi (Linux, g++): bağlantı mantığı sahte GPT-Live sunucusuyla (uyandırma, bakım, yazılı soru, veda, araya girme).
# Kullanım: ./build.sh [nova_live klasörü] && ./t_wake
H=$(cd "$(dirname "$0")" && pwd)
N=${1:-$H/../../nova_live}
rm -f "$H"/t_wake "$H"/t_arac "$H"/t_echo "$H"/t_g711 "$H"/t_ekran "$H"/t_mww   # derlenemezse eskisi çalışıp "geçti" demesin
g++ -std=gnu++17 -O1 -g -Wall -Wno-unused-function -DNOVA_HOST_TEST -I"$H" -I"$N" -o "$H/t_wake" \
  "$H/test_main.cpp" "$H/mocks.cpp" "$N/link.cpp" "$N/gptlive.cpp" "$N/wsclient.cpp" 2>&1 | grep -v "^$" | head -40 &
# Hafıza, zamanlayıcı, cihaz araçları ve sesle ses komutu: ./t_arac
g++ -std=gnu++17 -O1 -g -Wall -DNOVA_HOST_TEST -I"$H" -I"$N" -o "$H/t_arac" "$H/arac_test.cpp" "$N/hafiza.cpp" "$N/araclar.cpp" "$N/hava.cpp" "$N/notcikar.cpp" "$N/gundem.cpp" "$N/agistek.cpp" "$N/isiolcer.cpp" 2>&1 | grep -v "^$" | head -20 &
# Yankı silmenin donanımdan bağımsız parçaları: ./t_echo
g++ -std=gnu++17 -O2 -Wall -I"$N" -o "$H/t_echo" "$H/echo_test.cpp" 2>&1 | grep -v "^$" | head -20 &
# G.711 yolu (2.9.34, EES475): kodlayıcı/çözücü, süzgeçler, audio/pcmu. Doğrulama vektörleri: ./t_g711 <klasör>
g++ -std=gnu++17 -O1 -g -Wall -DNOVA_HOST_TEST -I"$H" -I"$N" -o "$H/t_g711" "$H/g711_test.cpp" "$N/gptlive.cpp" 2>&1 | grep -v "^$" | head -20 &
# Ekran çizimi ve yazı tamponu (AddressSanitizer ile): ./t_ekran
g++ -std=gnu++17 -O1 -g -Wall -fsanitize=address,undefined -fno-omit-frame-pointer -I"$N" -o "$H/t_ekran" "$H/ekran_test.cpp" "$N/ekran.cpp" 2>&1 | grep -v "^$" | head -20 &
# Özel uyandırma motoru (2.9.33, uyanma_mww.cpp + gömülü "Hey Nova" modeli): TFLite Micro gerekir, yalnızca
# NOVA_BILESEN (derleme_araclari/idf_nova/kur.sh) ayarlıysa derlenir. İlk seferde TFLite Micro bir kez derlenir (~5 dk).
if [ -n "$NOVA_BILESEN" ] && [ -d "$NOVA_BILESEN/esp-tflite-micro" ] && [ -f "$N/heynova_mww.c" ]; then
  T=$NOVA_BILESEN/esp-tflite-micro; F=$NOVA_BILESEN/mikro_ozellik; L=${NOVA_TFLM_X86:-$H/.tflm_x86}
  "$H/tflm_derle.sh" "$T" "$F" "$L" > /dev/null
  gcc -c -O1 -o "$L/heynova_mww.o" "$N/heynova_mww.c"
  g++ -std=gnu++17 -O1 -g -Wall -fno-exceptions -fno-rtti -DTF_LITE_STATIC_MEMORY -I"$N" -I"$T" -I"$T/third_party/gemmlowp" \
    -I"$T/third_party/ruy" -I"$T/third_party/flatbuffers/include" -I"$F" -o "$H/t_mww" "$H/mww_test.cpp" "$N/uyanma_mww.cpp" \
    "$L/heynova_mww.o" "$L/libtflm.a" 2>&1 | grep -v "^$" | head -20
fi
wait
for t in t_wake t_arac t_echo t_g711 t_ekran; do [ -x "$H/$t" ] || { echo "DERLENEMEDI: $t"; exit 1; }; done
