#!/bin/bash
# Time-of-Day Composition (memory-optimized)
# 7 sections x 1.26 min, key-locked, field+livecoding
# Uses only small files to stay under memory limit

set -e

DIR="/mnt/data/recordings/field/2026"
LIVE="/home/kof/src/tj/livecoding"
OUT="time_of_day_composition.wav"

SEC=75.6

# Section 1: Dawn - 260501_0255.mp3 (speech 2.5s) + 250723_0194.wav (48s)
S1="in0out3 at0 v0 fin0.5 fout0.5 ${DIR}/260501_0255.mp3,in0out80 at0 v-6 fin3 fout3 ${LIVE}/250723_0194.wav"

# Section 2: Early Morning - 260326_0243.mp3 (speech 2.3s) + 250326_0178.wav (46s)
S2="in0out3 at75.6 v0 fin0.5 fout0.5 ${DIR}/260326_0243.mp3,in0out80 at75.6 v-6 fin3 fout3 ${LIVE}/250326_0178.wav"

# Section 3: Morning - 260406_0251.mp3 (motion, 14MB) + 250905_0202.wav (52s, 15MB)
S3="in60out140 at151.2 v-1 fin4 fout4 ${DIR}/260406_0251.mp3,in0out80 at151.2 v-6 fin4 fout4 ${LIVE}/250905_0202.wav"

# Section 4: Afternoon - 260316_0232.mp3 (pulse 0.68, 13MB) + 250905_0203.wav (114s, 32MB)
S4="in100out180 at226.8 v-1 fin4 fout4 ${DIR}/260316_0232.mp3,in0out80 at226.8 v-6 fin4 fout4 ${LIVE}/250905_0203.wav"

# Section 5: Evening SPEECH - 260401_0245.mp3 (speech, 305MB but only 80s slice) + 250722_0191.wav (219s, 61MB)
S5="in1800out1880 at302.4 v0 fin4 fout4 ${DIR}/260401_0245.mp3,in0out80 at302.4 v-6 fin4 fout4 ${LIVE}/250722_0191.wav"

# Section 6: Night SPEECH - 260410_0252.mp3 (speech, 81MB) + 250422_0185.wav (371s, 102MB)
S6="in600out680 at378.0 v0 fin4 fout4 ${DIR}/260410_0252.mp3,in0out80 at378.0 v-6 fin4 fout4 ${LIVE}/250422_0185.wav"

# Section 7: Late Night SPEECH - 260331_0244.mp3 (speech, 245MB) + 241024_0169.wav (105s, 30MB)
S7="in2400out2480 at453.6 v0 fin4 fout4 ${DIR}/260331_0244.mp3,in0out80 at453.6 v-6 fin4 fout4 ${LIVE}/241024_0169.wav"

EDL="${S1},${S2},${S3},${S4},${S5},${S6},${S7}"
ARC="0:0.0,5:0.6,15:0.9,60:1.0,480:1.0,520:0.85,535:0.4,545:0.0"

echo "=== Time-of-Day Composition ==="
echo "7 sections x 1.26 min | Key-locked auto | ~10 min"
echo ""

./tj "$EDL" "$OUT" --keylock auto --bpm 110 --arc "$ARC" --fade-in 5 --fade-out 10

echo ""
echo "Done! Output: $OUT"
