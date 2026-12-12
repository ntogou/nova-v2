#!/bin/bash
# nova_live'ı konteynerde (Linux) derlemek için arduino-cli + esp32 çekirdeği 3.3.12 kurar (2.9.9).
# downloads.arduino.cc ve espressif.github.io bu ortamdan erişilemiyor; her şey GitHub'dan alınır:
#   - arduino-cli: GitHub sürümü
#   - paket dizini: espressif/arduino-esp32 gh-pages dalı (raw.githubusercontent.com), yalnızca gereken araçlara kırpılır
#   - ctags (Arduino'nun .ino ön işlemcisi): arduino/ctags GitHub sürümü
#   - Adafruit ST7735 / GFX / BusIO: GitHub
# Kullanım: kur.sh [hedef klasör]   (varsayılan /home/claude/ard)
set -e
A=${1:-/home/claude/ard}
H=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$A" && cd "$A"
[ -x arduino-cli ] || { curl -sSL -o /tmp/ac.tgz https://github.com/arduino/arduino-cli/releases/download/v1.3.1/arduino-cli_1.3.1_Linux_64bit.tar.gz; tar xzf /tmp/ac.tgz arduino-cli; }
curl -sS -o /tmp/idx.json https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json
python3 - <<'PY'
import json
d=json.load(open('/tmp/idx.json'))
p=d['packages'][0]
keep={'esp-x32','esptool_py','esp32s3-libs','esp32-libs','mkspiffs','mklittlefs'}
p['platforms']=[pl for pl in p['platforms'] if pl['version']=='3.3.12']
for pl in p['platforms']:
    pl['toolsDependencies']=[t for t in pl['toolsDependencies'] if t['name'] in keep]
deps={(t['name'],t['version']) for t in p['platforms'][0]['toolsDependencies']}
p['tools']=[t for t in p['tools'] if (t['name'],t['version']) in deps]
d['packages']=[p]
json.dump(d,open('package_esp32_local_index.json','w'))
PY
cat > arduino-cli.yaml <<EOC
board_manager:
  additional_urls:
    - file://$A/package_esp32_local_index.json
directories:
  data: $A/data
  downloads: $A/dl
  user: $A/user
network:
  connection_timeout: 600s
EOC
./arduino-cli --config-file arduino-cli.yaml core update-index 2>&1 | grep -v "^Error initializing\|downloads.arduino.cc\|Some indexes" || true
./arduino-cli --config-file arduino-cli.yaml core install esp32:esp32@3.3.12 2>&1 | grep -i "installed\|error" | tail -3
mkdir -p user/libraries tools/ctags
for r in adafruit/Adafruit-ST7735-Library adafruit/Adafruit-GFX-Library adafruit/Adafruit_BusIO; do
  n=$(basename $r); [ -d user/libraries/$n ] || git clone -q --depth 1 https://github.com/$r.git user/libraries/$n
done
[ -x tools/ctags/ctags ] || { curl -sSL -o /tmp/ctags.tbz https://github.com/arduino/ctags/releases/download/5.8-arduino11/ctags-5.8-arduino11-x86_64-pc-linux-gnu.tar.bz2; tar xjf /tmp/ctags.tbz -C tools/ctags; }
cp "$H/derle.sh" "$A/derle.sh"; chmod +x "$A/derle.sh"
echo "kurulum tamam: $A/derle.sh <nova_live klasörü>"
