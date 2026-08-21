#!/bin/bash
# Pulse - heavy layered composition from ~/recordings (ex-MUSIC/)
# 10 minutes, native tempo (no time-stretch), no keylock (untuned)
# 21 entries: rhythmic engine backbone (0298), orbiting bursts/accents
# Nominal lengths = audible spans; slices play at source speed.

set -e
cd "$(dirname "$0")"

DIR="$HOME/recordings"
OUT="${1:-music_10min_pulse_mix.wav}"

EDL="in800 out1400 at0 fin14 fout20 v-9 ${DIR}/260816_0300.wav,\
in0 out55 at0 fin2 fout4 v-3 ${DIR}/260817_0306.wav,\
in60 out580 at70 fin8 fout12 v-11 ${DIR}/260816_0301.wav,\
in120 out240 at75 fin6 fout6 v-4 ${DIR}/260722_0298.wav,\
in1550 out1700 at125 fin6 fout8 v-6 ${DIR}/260817_0304.wav,\
in950 out1130 at165 fin6 fout6 v-7 ${DIR}/260817_0305.wav,\
in340 out530 at245 fin5 fout5 v-4 ${DIR}/260722_0298.wav,\
in2700 out3040 at250 fin8 fout8 v-7 ${DIR}/260816_0302.wav,\
in3350 out3500 at280 fin5 fout6 v-5 ${DIR}/260817_0304.wav,\
in980 out1140 at330 fin5 fout5 v-5 ${DIR}/260722_0298.wav,\
in0 out95 at310 fin4 fout4 v-4 ${DIR}/260817_0306.wav,\
in3650 out3810 at360 fin5 fout5 v-8 ${DIR}/260816_0299.wav,\
in6300 out6460 at370 fin5 fout6 v-8 ${DIR}/260816_0302.wav,\
in1850 out2028 at420 fin8 fout12 v-6 ${DIR}/260816_0303.wav,\
in1150 out1305 at435 fin5 fout8 v-6 ${DIR}/260817_0304.wav,\
in740 out865 at470 fin4 fout6 v-4 ${DIR}/260722_0298.wav,\
in6755 out6858 at495 fin5 fout8 v-7 ${DIR}/260817_0305.wav,\
in1200 out1283 at515 fin4 fout6 v-4 ${DIR}/260722_0298.wav,\
in2500 out2618 at480 fin8 fout20 v-9 ${DIR}/260816_0303.wav,\
in80 out138 at540 fin4 fout8 v-4 ${DIR}/260817_0306.wav,\
in2050 out2098 at550 fin5 fout12 v-8 ${DIR}/260816_0299.wav"

# Master volume arc
ARC="0:0.0,10:0.6,60:0.75,240:0.95,420:0.8,470:1.0,555:0.95,600:0.0"

echo "=== Pulse Composition ==="
echo "Duration: 10 min | Tempo: native (no stretch) | Entries: 21 | Keylock: off"
echo ""

make -s

./tj "$EDL" "$OUT" --arc "$ARC" \
    --fade-in 2 --fade-out 6 --master pop

echo ""
echo "Done! Output: $OUT (+ ${OUT%.wav}_master.wav)"
