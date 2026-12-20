#!/usr/bin/env bash
# EES475 — tek koşul için ölçüm yönetimi (Linux, 2.9.34). kosul.sh ile aynı klasöre koy (paketin scripts/ klasörü).
#
#   1. Ağ koşulunu kosul.sh ile kurar (ref ve real_* için netem kaldırılır).
#   2. Nova'nın panelinden test kipini başlatır (koşul etiketi, yol, cümle sayısı).
#   3. Test bitene kadar bekler (ilerlemeyi yazar), kaydı data/device/ altına indirir, karttaki kaydı siler.
#   4. Koşulu kaldırır.
#
# Kullanım (paketin kök klasöründen):
#   sudo -E NOVA=192.168.4.23 ./scripts/ees475_olcum.sh <ag_kosulu> [yol] [cümle sayısı]
#     ag_kosulu : ref, bw_600k ... combo_loss3p_jit50ms, real_home_wifi ... (./scripts/kosul.sh liste)
#     yol       : hepsi (varsayılan) | ws_pcm_24k | ws_pcm_16k | ws_g711_8k | webrtc_opus_16k
#     cümle     : 10 (varsayılan, s01..s10)
#   Panel şifresi NOVA_SIFRE'den okunur; yoksa sorulur (ekrana yazılmaz). Kullanıcı adı "nova".
#   Opus ayarı panelden ya da: ... --opus 16 5   (kb/sn, karmaşıklık; komut satırının sonuna)
#
# Örnek tarama (bant genişliği, dört yol):
#   for k in ref bw_600k bw_400k bw_200k bw_100k bw_50k; do sudo -E NOVA=192.168.4.23 ./scripts/ees475_olcum.sh $k; done
set -euo pipefail

KOSUL="${1:?ag_kosulu gerekli (./scripts/kosul.sh liste)}"
YOL="${2:-hepsi}"
CUMLE="${3:-10}"
OPUS=""
if [ "${4:-}" = "--opus" ]; then OPUS="${5:?kb/sn} ${6:?karmaşıklık}"; fi
NOVA="${NOVA:-nova.local}"
BURASI="$(cd "$(dirname "$0")" && pwd)"
KOK="$(cd "$BURASI/.." && pwd)"
KOSUL_SH="$BURASI/kosul.sh"
if [ -z "${NOVA_SIFRE:-}" ]; then read -r -s -p "Nova panel şifresi: " NOVA_SIFRE; echo; fi

# ag_kosulu -> kosul.sh bağımsız değişkenleri (gecikme, dalgalanma, kayıp, bant)
case "$KOSUL" in
  ref|real_home_wifi|real_hotspot|real_campus) ARG="sifirla" ;;
  bw_600k) ARG="0 0 0 600" ;;   bw_400k) ARG="0 0 0 400" ;;   bw_200k) ARG="0 0 0 200" ;;
  bw_100k) ARG="0 0 0 100" ;;   bw_50k)  ARG="0 0 0 50" ;;
  delay_100ms) ARG="100 0 0 0" ;; delay_200ms) ARG="200 0 0 0" ;; delay_400ms) ARG="400 0 0 0" ;; delay_800ms) ARG="800 0 0 0" ;;
  jitter_100_20ms) ARG="100 20 0 0" ;; jitter_100_50ms) ARG="100 50 0 0" ;; jitter_100_100ms) ARG="100 100 0 0" ;;
  loss_1p) ARG="0 0 1 0" ;; loss_3p) ARG="0 0 3 0" ;; loss_5p) ARG="0 0 5 0" ;; loss_10p) ARG="0 0 10 0" ;;
  combo_loss3p_jit50ms) ARG="100 50 3 0" ;;
  *) echo "Bilinmeyen koşul: $KOSUL (./scripts/kosul.sh liste)"; exit 2 ;;
esac

panel() {   # panel <yol> [curl ek argümanları]
  local y="$1"; shift
  curl -sS --fail-with-body --max-time 20 -u "nova:$NOVA_SIFRE" "$@" "http://$NOVA$y"
}
komut() {   # komut "/ees ..."  (sayfanın yazı kutusuyla aynı yol)
  panel /say -X POST -H 'X-Nova: 1' -G --data-urlencode "t=$1" > /dev/null
  sleep 0.4
}
ees_alan() {  # test kipinin durumu (küçük JSON; /durum'un tamamı kısıtlı ağda ölçümü etkilerdi)
  panel /ees475/durum | python3 -c "import sys,json; e=json.load(sys.stdin); v=e.get('$1'); print('' if v is None else (str(v).lower() if isinstance(v,bool) else v))"
}

echo "== $KOSUL · $YOL · $CUMLE cümle · Nova $NOVA =="
panel /ees475/durum > /dev/null || { echo "Nova'ya ulaşılamadı ($NOVA). NOVA=<ip> ver; şifreyi kontrol et."; exit 1; }
if [ "$(ees_alan aktif)" = "true" ]; then echo "Nova'da test zaten sürüyor; panelden durdur."; exit 1; fi

if [ "$ARG" = "sifirla" ]; then "$KOSUL_SH" sifirla; else "$KOSUL_SH" $ARG; fi
trap '"$KOSUL_SH" sifirla > /dev/null 2>&1 || true' EXIT

komut "/ees kosul $KOSUL"
komut "/ees yol $YOL"
komut "/ees cumle $CUMLE"
[ -n "$OPUS" ] && komut "/ees opus $OPUS"
komut "/ees baslat"

basla=$(date +%s)
for _ in $(seq 1 15); do [ "$(ees_alan aktif)" = "true" ] && break; sleep 2; done
if [ "$(ees_alan aktif)" != "true" ]; then echo "Test başlamadı: $(ees_alan bilgi)"; exit 1; fi
son=""
while [ "$(ees_alan aktif 2>/dev/null || echo true)" = "true" ]; do
  d="$(ees_alan yol) · s$(printf %02d "$(ees_alan cumle)") · $(ees_alan biten)/$(ees_alan toplam) · $(ees_alan kip)"
  [ "$d" != "$son" ] && echo "  $(date +%H:%M:%S)  $d" && son="$d"
  sleep 10                                    # seyrek: panel trafiği de kısıtlı ağdan geçiyor
  if [ $(( $(date +%s) - basla )) -gt 3600 ]; then echo "1 saati geçti; durduruluyor"; komut "/ees durdur"; break; fi
done
echo "  bitti: $(ees_alan bilgi)"

mkdir -p "$KOK/data/device"
DOSYA="$KOK/data/device/nova_kayit_${KOSUL}_${YOL}_$(date +%Y%m%d_%H%M%S).txt"
panel /ees475/kayit.txt -o "$DOSYA"
n=$(grep -c '^{' "$DOSYA" || true)
echo "  kayıt: $DOSYA ($n satır)"
if [ "$n" -gt 0 ]; then komut "/ees kayit sil"; echo "  karttaki kayıt silindi"; fi
