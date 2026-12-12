#!/bin/bash
# nova_live'ı kullanıcının Arduino ayarlarıyla konteynerde derler (sahte secrets.h / kisisel.h).
# Kullanım: derle.sh <nova_live klasörü> [çıktı klasörü]
set -e
A=$(cd "$(dirname "$0")" && pwd)
SRC=${1:?nova_live klasoru}
OUT=${2:-$A/out}
SK=$A/sk/nova_live
rm -rf "$A/sk"; mkdir -p "$SK"
(cd "$SRC" && tar cf - --exclude=build --exclude=secrets.h --exclude=kisisel.h .) | (cd "$SK" && tar xf -)
cp "$SK/secrets.example.h" "$SK/secrets.h"
cp "$SK/kisisel.example.h" "$SK/kisisel.h"
FQBN="esp32:esp32:esp32s3:UploadSpeed=921600,USBMode=hwcdc,CDCOnBoot=default,MSCOnBoot=default,DFUOnBoot=default,UploadMode=default,CPUFreq=240,FlashMode=qio,FlashSize=16M,PartitionScheme=custom,DebugLevel=none,PSRAM=opi,LoopCore=1,EventsCore=1,EraseFlash=none,JTAGAdapter=default,ZigbeeMode=default"
"$A/arduino-cli" --config-file "$A/arduino-cli.yaml" compile --fqbn "$FQBN" --build-path "$OUT" --warnings default \
  --build-property "runtime.tools.ctags.path=$A/tools/ctags" "$SK" 2>&1 | grep -v "^Error initializing instance\|^Downloading index"
