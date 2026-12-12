#!/bin/bash
# Model özeti: yeni TTS pozitifleri, karışık negatifler, yapay ortam akışı, yakın sözler
M=$1; cd "${NOVA_UYANMA:-$HOME/nova_uyanma}"
for k in "poz veri/test16/poz" "neg veri/test16/neg" "neg veri/akis/testing_ambient"; do
  venv_mww/bin/python -I betikler/degerlendir.py $M $k | grep -E "dosya|0.80|0.90|0.95|0.97" | sed 's/(saatte/(s/;s/yanlış uyanma/YU/;s/duyuldu//' | tr '\n' ' '; echo
done
s=""; for d in /tmp/ifade/w1 /tmp/ifade/w3 /tmp/ifade/w4 /tmp/ifade/w8 /tmp/ifade/w10 /tmp/ifade2/w1 /tmp/ifade2/w14 /tmp/ifade2/w3; do
  n=$(cat ${d%/w*}/$(basename $d | tr -d w).txt); r=$(venv_mww/bin/python -I betikler/degerlendir.py $M neg $d | grep -E '0.90|0.97' | sed 's/.*uyanma \([0-9]*\).*/\1/' | tr '\n' '/'); s="$s $n=$r"
done; echo "yakın (0.90/0.97 /16-20):$s"
