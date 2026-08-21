#!/bin/bash
# Rupture - heavy layered composition from ~/recordings (ex-MUSIC/)
# 10 minutes, native tempo (no time-stretch), no keylock (untuned)
# 23 entries: dense open, hard cut ~200s, rebuild 300-560s, coda
# Nominal lengths = audible spans; slices play at source speed.

set -e
cd "$(dirname "$0")"

DIR="$HOME/recordings"
OUT="${1:-music_10min_rupture_mix.wav}"

EDL="in5000 out5600 at0 fin6 fout25 v-10 ${DIR}/260816_0300.wav,\
in0 out60 at0 fin1 fout3 v-3 ${DIR}/260817_0306.wav,\
in100 out250 at10 fin3 fout4 v-4 ${DIR}/260722_0298.wav,\
in1450 out1610 at15 fin3 fout4 v-4 ${DIR}/260817_0304.wav,\
in2650 out2830 at25 fin4 fout6 v-6 ${DIR}/260816_0302.wav,\
in850 out1010 at40 fin4 fout5 v-6 ${DIR}/260817_0305.wav,\
in3050 out3210 at55 fin4 fout5 v-6 ${DIR}/260816_0299.wav,\
in60 out510 at50 fin5 fout10 v-11 ${DIR}/260816_0301.wav,\
in280 out420 at110 fin3 fout4 v-5 ${DIR}/260722_0298.wav,\
in1650 out1770 at130 fin3 fout4 v-5 ${DIR}/260817_0304.wav,\
in1850 out1990 at190 fin8 fout10 v-7 ${DIR}/260816_0303.wav,\
in3450 out3570 at230 fin8 fout10 v-9 ${DIR}/260816_0299.wav,\
in340 out480 at300 fin6 fout5 v-5 ${DIR}/260722_0298.wav,\
in5250 out5370 at320 fin5 fout5 v-6 ${DIR}/260817_0304.wav,\
in6350 out6530 at340 fin6 fout8 v-7 ${DIR}/260816_0302.wav,\
in950 out1110 at360 fin6 fout8 v-7 ${DIR}/260817_0305.wav,\
in0 out85 at380 fin4 fout5 v-4 ${DIR}/260817_0306.wav,\
in4250 out4410 at400 fin4 fout6 v-6 ${DIR}/260816_0299.wav,\
in560 out700 at420 fin4 fout5 v-4 ${DIR}/260722_0298.wav,\
in5550 out5705 at440 fin4 fout6 v-5 ${DIR}/260817_0304.wav,\
in2450 out2498 at550 fin6 fout12 v-8 ${DIR}/260816_0303.wav,\
in7250 out7283 at565 fin4 fout8 v-9 ${DIR}/260817_0305.wav,\
in130 out148 at580 fin2 fout3 v-5 ${DIR}/260817_0306.wav"

# Master volume arc
ARC="0:0.9,15:1.0,160:1.0,185:0.45,230:0.3,290:0.5,360:0.8,430:0.95,555:0.9,570:0.4,600:0.0"

echo "=== Rupture Composition ==="
echo "Duration: 10 min | Tempo: native (no stretch) | Entries: 23 | Keylock: off"
echo ""

make -s

./tj "$EDL" "$OUT" --arc "$ARC" \
    --fade-in 2 --fade-out 6 --master pop

echo ""
echo "Done! Output: $OUT (+ ${OUT%.wav}_master.wav)"
