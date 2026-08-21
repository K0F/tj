#!/bin/bash
# Drift - heavy layered composition from ~/recordings (ex-MUSIC/)
# 10 minutes, native tempo (no time-stretch), no keylock (untuned)
# 22 entries: slow bloom from beds, densest 330-560s
# Nominal lengths = audible spans; slices play at source speed.

set -e
cd "$(dirname "$0")"

DIR="$HOME/recordings"
OUT="${1:-music_10min_drift_mix.wav}"

EDL="in4000 out4600 at0 fin20 fout25 v-9 ${DIR}/260816_0300.wav,\
in60 out510 at90 fin20 fout15 v-11 ${DIR}/260816_0301.wav,\
in950 out1230 at150 fin12 fout12 v-8 ${DIR}/260817_0305.wav,\
in2750 out2930 at210 fin10 fout10 v-8 ${DIR}/260816_0302.wav,\
in1550 out1710 at240 fin10 fout8 v-7 ${DIR}/260817_0304.wav,\
in150 out310 at280 fin8 fout8 v-6 ${DIR}/260722_0298.wav,\
in3150 out3330 at300 fin8 fout10 v-8 ${DIR}/260816_0299.wav,\
in3450 out3630 at330 fin6 fout8 v-7 ${DIR}/260817_0304.wav,\
in330 out490 at350 fin5 fout6 v-5 ${DIR}/260722_0298.wav,\
in6450 out6630 at370 fin6 fout8 v-7 ${DIR}/260816_0302.wav,\
in0 out85 at390 fin5 fout6 v-5 ${DIR}/260817_0306.wav,\
in4750 out4935 at410 fin6 fout10 v-8 ${DIR}/260817_0305.wav,\
in530 out695 at430 fin4 fout6 v-4 ${DIR}/260722_0298.wav,\
in2050 out2208 at440 fin5 fout8 v-8 ${DIR}/260816_0299.wav,\
in6800 out6910 at485 fin5 fout8 v-7 ${DIR}/260816_0302.wav,\
in690 out778 at510 fin4 fout8 v-5 ${DIR}/260722_0298.wav,\
in2350 out2410 at535 fin6 fout12 v-8 ${DIR}/260817_0304.wav,\
in2650 out2765 at480 fin10 fout18 v-9 ${DIR}/260816_0303.wav,\
in1250 out1430 at120 fin12 fout10 v-10 ${DIR}/260816_0303.wav,\
in30 out99 at460 fin4 fout6 v-6 ${DIR}/260817_0306.wav,\
in5450 out5610 at435 fin6 fout10 v-8 ${DIR}/260817_0304.wav,\
in6050 out6230 at400 fin8 fout10 v-9 ${DIR}/260816_0303.wav"

# Master volume arc
ARC="0:0.0,30:0.45,120:0.55,240:0.7,330:0.85,430:1.0,540:0.95,580:0.7,600:0.0"

echo "=== Drift Composition ==="
echo "Duration: 10 min | Tempo: native (no stretch) | Entries: 22 | Keylock: off"
echo ""

make -s

./tj "$EDL" "$OUT" --arc "$ARC" \
    --fade-in 2 --fade-out 6 --master pop

echo ""
echo "Done! Output: $OUT (+ ${OUT%.wav}_master.wav)"
