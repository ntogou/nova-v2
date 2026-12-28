#!/bin/bash
# Nova V2 — ESP-IDF derlemesi (Aşama 1). Linux ya da WSL'de.
# Önce: ESP-IDF v5.5.5 kurulu ve export.sh çalıştırılmış; bileşenler derleme_araclari/idf_nova/kur.sh ile hazır,
# NOVA_BILESEN onları gösteriyor. Çıktı: nova_<sürüm>_idf.bin (panelde "Yazılım yükle" ile yüklenir).
# NOVA_RTC=1: WebRTC derlemesi (build_rtc/, nova_<sürüm>_idf_rtc.bin): konuşma WebRTC'den (Aşama 4); WebSocket ayrı derleme.
# NOVA_PSRAMBSS=1: sabit değişkenlerin bir kısmı PSRAM'de (aday, sdkconfig.defaults.psrambss).
set -e
cd "$(dirname "$0")"
: "${NOVA_BILESEN:?NOVA_BILESEN ayarlı değil (derleme_araclari/idf_nova/kur.sh)}"
export IDF_COMPONENT_MANAGER=0
V=$(grep '^#define FW_VERSION' ../nova_live/config.h | cut -d'"' -f2)
# NOVA_PSRAMBSS=1: aday ayar (sdkconfig.defaults.psrambss), ayrı klasörde; ikisi birlikte de verilebilir
B=build; EK=; D="sdkconfig.defaults"
[ -n "$NOVA_RTC" ] && { B=${B}_rtc; EK=${EK}_rtc; D="$D;sdkconfig.defaults.rtc"; }
[ -n "$NOVA_PSRAMBSS" ] && { B=${B}_psrambss; EK=${EK}_psrambss; D="$D;sdkconfig.defaults.psrambss"; }
if [ "$B" = build ]; then set --; else set -- -B "$B" -D SDKCONFIG="$B/sdkconfig" -D SDKCONFIG_DEFAULTS="$D"; fi
# sdkconfig.defaults değiştiyse eski sdkconfig sessizce kullanılmasın
OZ=$(cat ${D//;/ } | md5sum | cut -c1-32); SK=sdkconfig; [ "$B" = build ] || SK=$B/sdkconfig
if [ -f "$B/CMakeCache.txt" ] && [ "$(cat "$B/ayar.md5" 2>/dev/null)" != "$OZ" ]; then
  echo "sdkconfig ayarları değişti: baştan derleniyor"; rm -f "$SK"
fi
[ -f "$B/CMakeCache.txt" ] && [ -f "$SK" ] || idf.py "$@" set-target esp32s3
# Aynı anda en çok NOVA_IS derleyici: 7 GB'lık WSL'de sınırsız derleme belleği bitirip WSL'i kapattı (26 Aralık)
[ -f "$B/build.ninja" ] || idf.py "$@" reconfigure
ninja -C "$B" -j "${NOVA_IS:-8}"
idf.py "$@" build
echo "$OZ" > "$B/ayar.md5"
cp "$B/nova_idf.bin" "nova_${V}_idf${EK}.bin"
echo "Hazır: nova_${V}_idf${EK}.bin ($(stat -c %s "nova_${V}_idf${EK}.bin") bayt)"
