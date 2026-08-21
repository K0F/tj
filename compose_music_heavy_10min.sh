#!/bin/bash
# Heavy layered composition from MUSIC/ overnight recordings
# 10 minutes, no keylock (untuned), tempo-synced via --bpm auto + --snap
# 28 entries: 2 beds + rhythmic engine waves, peak density 6-7 layers
#
# Source analysis (tj analyze MUSIC/*.wav):
# 260722_0298.wav  62.4 BPM  6A  d=6.90/s pulse=0.11  pulse   1327s  rhythmic engine
# 260816_0299.wav 104.8 BPM  1A  d=1.25/s pulse=0.08  ambient 7453s  event swells
# 260816_0300.wav   0.0 BPM  6A  d=0.02/s             ambient 7453s  master bed (no stretch)
# 260816_0301.wav  76.1 BPM  1A  d=0.02/s             ambient 7453s  secondary bed
# 260816_0302.wav 137.8 BPM  1A  pulse=0.44           ambient 7453s  periodic driver
# 260816_0303.wav  70.5 BPM  9B  d=0.02/s             ambient 7453s  breakdown texture
# 260817_0304.wav 178.7 BPM  1A  d=2.60/s pulse=0.15  motion  7453s  bursts
# 260817_0305.wav 141.2 BPM  9B  d=0.37/s             ambient 7453s  pad color
# 260817_0306.wav  54.2 BPM  6A  d=2.02/s pulse=0.22  motion   169s  accents

set -e
cd "$(dirname "$0")"

DIR="$HOME/recordings"
OUT="${1:-music_10min_heavy_mix.wav}"

EDL="\
in0 out600 at0 fin14 fout20 v-9 ${DIR}/260816_0300.wav,\
in0 out60 at0 fin2 fout4 v-3 ${DIR}/260817_0306.wav,\
in300 out400 at30 fin6 fout6 v-8 ${DIR}/260816_0299.wav,\
in60 out590 at60 fin8 fout12 v-11 ${DIR}/260816_0301.wav,\
in120 out220 at75 fin6 fout6 v-5 ${DIR}/260722_0298.wav,\
in1500 out1650 at120 fin6 fout8 v-6 ${DIR}/260817_0304.wav,\
in900 out1080 at160 fin6 fout6 v-7 ${DIR}/260817_0305.wav,\
in240 out400 at190 fin5 fout6 v-5 ${DIR}/260722_0298.wav,\
in3300 out3460 at210 fin5 fout6 v-6 ${DIR}/260817_0304.wav,\
in2700 out2893 at240 fin8 fout8 v-7 ${DIR}/260816_0302.wav,\
in480 out660 at255 fin5 fout5 v-4 ${DIR}/260722_0298.wav,\
in5200 out5332 at280 fin5 fout6 v-5 ${DIR}/260817_0304.wav,\
in3600 out3760 at300 fin5 fout5 v-8 ${DIR}/260816_0303.wav,\
in100 out280 at310 fin5 fout5 v-6 ${DIR}/260722_0298.wav,\
in4500 out4640 at330 fin5 fout6 v-7 ${DIR}/260817_0305.wav,\
in80 out169 at350 fin4 fout4 v-4 ${DIR}/260817_0306.wav,\
in2400 out2555 at380 fin5 fout5 v-8 ${DIR}/260816_0299.wav,\
in6300 out6421 at370 fin6 fout6 v-8 ${DIR}/260816_0302.wav,\
in700 out880 at395 fin4 fout4 v-5 ${DIR}/260722_0298.wav,\
in1800 out1965 at420 fin6 fout10 v-6 ${DIR}/260816_0303.wav,\
in900 out1050 at430 fin5 fout8 v-6 ${DIR}/260722_0298.wav,\
in6600 out6659 at450 fin5 fout8 v-7 ${DIR}/260817_0304.wav,\
in5000 out5036 at505 fin6 fout6 v-5 ${DIR}/260817_0304.wav,\
in1100 out1200 at520 fin5 fout5 v-4 ${DIR}/260722_0298.wav,\
in2000 out2036 at540 fin6 fout10 v-8 ${DIR}/260816_0299.wav,\
in7200 out7232 at530 fin8 fout12 v-9 ${DIR}/260817_0305.wav,\
in120 out152 at555 fin4 fout8 v-4 ${DIR}/260817_0306.wav,\
in2400 out2511 at480 fin10 fout25 v-10 ${DIR}/260816_0303.wav"

# Master volume arc: emerge -> build -> peak -> rupture -> final swell -> dissolve
ARC="0:0.0,15:0.55,60:0.7,120:0.8,240:1.0,420:1.0,450:0.85,510:0.9,560:1.0,585:0.7,600:0.0"

echo "=== Heavy Layered Composition ==="
echo "Duration: 10 min | Tempo: auto (~90 median) | Entries: 28 | Keylock: off"
echo ""

make -s

./tj "$EDL" "$OUT" --bpm auto --snap --arc "$ARC" \
    --fade-in 2 --fade-out 6 --master pop

echo ""
echo "Done! Output: $OUT (+ ${OUT%.wav}_master.wav)"
