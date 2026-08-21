#!/bin/bash
# Cycles - heavy layered composition from ~/recordings (ex-MUSIC/)
# 10 minutes, native tempo (no time-stretch), no keylock (untuned)
# 23 entries: three swell-and-release waves (S04/S98/S02 lead)
# Nominal lengths = audible spans; slices play at source speed.

set -e
cd "$(dirname "$0")"

DIR="$HOME/recordings"
OUT="${1:-music_10min_cycles_mix.wav}"

EDL="in6000 out6600 at0 fin15 fout20 v-9 ${DIR}/260816_0300.wav,\
in60 out525 at55 fin10 fout12 v-11 ${DIR}/260816_0301.wav,\
in1500 out1680 at60 fin6 fout8 v-4 ${DIR}/260817_0304.wav,\
in100 out260 at70 fin5 fout6 v-6 ${DIR}/260722_0298.wav,\
in850 out1010 at90 fin5 fout6 v-7 ${DIR}/260817_0305.wav,\
in0 out85 at110 fin4 fout6 v-5 ${DIR}/260817_0306.wav,\
in3050 out3210 at130 fin5 fout6 v-7 ${DIR}/260816_0299.wav,\
in240 out430 at230 fin6 fout6 v-4 ${DIR}/260722_0298.wav,\
in2650 out3000 at240 fin8 fout10 v-7 ${DIR}/260816_0302.wav,\
in3250 out3430 at250 fin5 fout6 v-5 ${DIR}/260817_0304.wav,\
in950 out1130 at270 fin5 fout6 v-7 ${DIR}/260817_0305.wav,\
in3450 out3610 at300 fin5 fout6 v-8 ${DIR}/260816_0299.wav,\
in540 out700 at320 fin4 fout5 v-5 ${DIR}/260722_0298.wav,\
in1850 out1990 at350 fin6 fout10 v-7 ${DIR}/260816_0303.wav,\
in6350 out6528 at420 fin8 fout8 v-6 ${DIR}/260816_0302.wav,\
in5250 out5410 at430 fin5 fout6 v-5 ${DIR}/260817_0304.wav,\
in0 out85 at440 fin4 fout6 v-4 ${DIR}/260817_0306.wav,\
in660 out815 at440 fin4 fout5 v-4 ${DIR}/260722_0298.wav,\
in5450 out5580 at465 fin5 fout6 v-6 ${DIR}/260817_0304.wav,\
in3650 out3770 at475 fin5 fout8 v-7 ${DIR}/260817_0305.wav,\
in2050 out2130 at510 fin6 fout10 v-8 ${DIR}/260816_0299.wav,\
in2550 out2628 at520 fin8 fout16 v-9 ${DIR}/260816_0303.wav,\
in70 out119 at545 fin3 fout6 v-5 ${DIR}/260817_0306.wav"

# Master volume arc
ARC="0:0.0,20:0.6,60:0.85,180:1.0,215:0.55,240:0.8,350:1.0,395:0.6,425:0.85,520:1.0,560:0.9,580:0.6,600:0.0"

echo "=== Cycles Composition ==="
echo "Duration: 10 min | Tempo: native (no stretch) | Entries: 23 | Keylock: off"
echo ""

make -s

./tj "$EDL" "$OUT" --arc "$ARC" \
    --fade-in 2 --fade-out 6 --master pop

echo ""
echo "Done! Output: $OUT (+ ${OUT%.wav}_master.wav)"
