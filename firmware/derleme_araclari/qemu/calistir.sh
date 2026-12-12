#!/bin/bash
# WebRTC deneme programını Espressif QEMU'sunda (esp32s3, qemu 9.2.2) açar: açılış, PSRAM, NVS'ten kimlik, Opus, WiFi kurulumu.
# Ağ yok: POST/ICE/DTLS denenemez. QEMU'da donanım AES/GDMA yok (asılır) ve QIO + Arduino önyükleyicisi çöker;
# bu yüzden ayrı bir derleme (DIO, donanım şifreleme kapalı: sdkconfig.qemu) ve ESP-IDF'in önyükleyicisi kullanılır.
# NVS'e sahte kimlik yazılır (nvs_sahte.csv); gerçek anahtar kullanılmaz.
# Kullanım: calistir.sh [süre sn]   (IDF ortamı yüklü olmalı: . $HOME/nova_idf_deneme/env.sh)
set -e
H=$(cd "$(dirname "$0")" && pwd)
P=$(cd "$H/../../nova_webrtc_deneme" && pwd)
Q=${QEMU_DIR:-$HOME/nova_qemu}
SURE=${1:-40}
mkdir -p "$Q"
cd "$P"
export NOVA_RTC_BILESEN=${NOVA_RTC_BILESEN:-$HOME/nova_idf_deneme/bilesen} IDF_COMPONENT_MANAGER=0
idf.py -B "$Q/build_q" -D SDKCONFIG="$Q/sdkconfig.q" -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;$H/sdkconfig.qemu" build > "$Q/build_q.log" 2>&1 || { tail -20 "$Q/build_q.log"; exit 1; }
python3 "$IDF_PATH/components/nvs_flash/nvs_partition_generator/nvs_partition_gen.py" generate "$H/nvs_sahte.csv" "$Q/nvs.bin" 0x5000 > /dev/null
cd "$Q/build_q"
esptool.py --chip esp32s3 merge_bin --fill-flash-size 16MB -o "$Q/flash.bin" @flash_args 0x9000 "$Q/nvs.bin" > /dev/null
# Boş otadata'yla (hepsi FF) önyükleyici "No factory image, trying OTA 0" deyip yazmaya kalkıyor ve QEMU çöküyor
# (segmentation fault). ota_0'ı seçen geçerli bir kayıt yazılır: sıra 1, durum VALID (2), CRC = crc32(sıra).
python3 - "$Q/flash.bin" <<'PY'
import struct, sys, zlib
f = open(sys.argv[1], 'r+b'); f.seek(0xe000)
f.write(struct.pack('<I', 1) + b'\xff' * 20 + struct.pack('<II', 2, zlib.crc32(struct.pack('<I', 1), 0xFFFFFFFF)))
f.close()
PY
[ -f "$Q/efuse.bin" ] || dd if=/dev/zero of="$Q/efuse.bin" bs=1024 count=1 2>/dev/null
timeout "$SURE" qemu-system-xtensa -nographic -machine esp32s3 -m 8M \
  -drive file="$Q/flash.bin",if=mtd,format=raw \
  -drive file="$Q/efuse.bin",if=none,format=raw,id=efuse -global driver=nvram.esp32s3.efuse,property=drive,value=efuse \
  -global driver=ssi_psram,property=is_octal,value=true \
  -global driver=timer.esp32s3.timg,property=wdt_disable,value=true 2>&1 | tee "$Q/qemu_son.log" || true
