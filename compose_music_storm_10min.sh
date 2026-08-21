#!/bin/bash
# Storm - heavy layered composition from ~/recordings (ex-MUSIC/)
# 10 minutes, native tempo (no time-stretch), no keylock (untuned)
# 24 entries: front-loaded peak 100-300s, long decay after 380s
# Nominal lengths = audible spans; slices play at source speed.

set -e
cd "$(dirname "$0")"

DIR="$HOME/recordings"
OUT="${1:-music_10min_storm_mix.wav}"

EDL="in2000 out2600 at0 fin10 fout25 v-10 ${DIR}/260816_0300.wav,\
in0 out85 at0 fin3 fout6 v-4 ${DIR}/260817_0306.wav,\
in100 out280 at30 fin4 fout5 v-5 ${DIR}/260722_0298.wav,\
in60 out520 at40 fin6 fout15 v-11 ${DIR}/260816_0301.wav,\
in1450 out1630 at70 fin4 fout5 v-4 ${DIR}/260817_0304.wav,\
in2650 out3030 at90 fin6 fout10 v-7 ${DIR}/260816_0302.wav,\
in850 out1030 at100 fin4 fout6 v-7 ${DIR}/260817_0305.wav,\
in300 out460 at140 fin4 fout4 v-4 ${DIR}/260722_0298.wav,\
in3250 out3430 at160 fin4 fout5 v-5 ${DIR}/260817_0304.wav,\
in3050 out3230 at190 fin5 fout6 v-8 ${DIR}/260816_0299.wav,\
in60 out220 at210 fin4 fout5 v-5 ${DIR}/260722_0298.wav,\
in6350 out6530 at230 fin5 fout6 v-8 ${DIR}/260816_0302.wav,\
in3650 out3830 at260 fin4 fout6 v-7 ${DIR}/260817_0305.wav,\
in120 out280 at290 fin4 fout6 v-6 ${DIR}/260722_0298.wav,\
in5250 out5410 at310 fin4 fout6 v-5 ${DIR}/260817_0304.wav,\
in1950 out2110 at340 fin5 fout8 v-7 ${DIR}/260816_0299.wav,\
in4600 out4760 at370 fin6 fout10 v-8 ${DIR}/260817_0305.wav,\
in1850 out2010 at400 fin6 fout10 v-6 ${DIR}/260816_0303.wav,\
in6650 out6815 at425 fin6 fout10 v-8 ${DIR}/260816_0302.wav,\
in500 out623 at475 fin8 fout18 v-11 ${DIR}/260816_0301.wav,\
in5600 out5720 at470 fin6 fout10 v-7 ${DIR}/260817_0304.wav,\
in2250 out2330 at510 fin8 fout12 v-8 ${DIR}/260816_0299.wav,\
in2550 out2618 at530 fin8 fout14 v-9 ${DIR}/260816_0303.wav,\
in120 out140 at575 fin2 fout4 v-6 ${DIR}/260817_0306.wav"

# Master volume arc
ARC="0:0.0,8:0.7,60:0.95,120:1.0,300:1.0,380:0.85,450:0.7,520:0.5,600:0.0"

echo "=== Storm Composition ==="
echo "Duration: 10 min | Tempo: native (no stretch) | Entries: 24 | Keylock: off"
echo ""

make -s

./tj "$EDL" "$OUT" --arc "$ARC" \
    --fade-in 2 --fade-out 6 --master pop

echo ""
echo "Done! Output: $OUT (+ ${OUT%.wav}_master.wav)"
