#!/bin/bash
# Dense rhythmic composition from 2026 field recordings
# 12 minutes, no tuning, ~110 BPM, sectional structure
# 16 tracks: 3 texture beds + 13 rhythmic layers
# All small mp3s for fast loading

set -e

DIR="/mnt/data/recordings/field/2026"
OUT="dense_rhythmic_12min.wav"

# Fast-loading rhythmic sources (all < 50MB):
# 260316_0232.mp3  58.1BPM  pulse=0.68  d=8.28/s  -- VERY rhythmic, 346s, 13MB
# 260318_0233.mp3  58.2BPM  pulse=0.69  d=8.53/s  -- VERY rhythmic, 237s, 9MB
# 260406_0251.mp3  5.70/s   pulse=0.29  d=5.70/s  -- motion, 373s, 14MB
# 260316_0231.mp3  4.43/s   pulse=0.13  d=4.43/s  -- texture, 277s, 10MB
# + medium mp3s:
# 260515_0260.mp3  114.7BPM pulse=0.23  d=6.13/s  -- 50MB
# 260515_0258.mp3  97.1BPM  pulse=0.11  d=6.02/s  -- 28MB
# 260609_0280.wav  126.6BPM pulse=0.14  d=6.63/s  -- 47MB, 164s

EDL="\
in0out720 at0 v-6 fin30 fout10 ${DIR}/260316_0231.mp3,\
in0out720 at0 v-7 fin30 fout10 ${DIR}/260316_0232.mp3,\
in30out210 at15 v-3 fin8 fout8 ${DIR}/260316_0232.mp3,\
in50out230 at60 v-2 fin5 fout5 ${DIR}/260318_0233.mp3,\
in150out330 at150 v-2 fin5 fout5 ${DIR}/260316_0232.mp3,\
in0out180 at180 v-2 fin5 fout5 ${DIR}/260318_0233.mp3,\
in200out380 at240 v-2 fin5 fout5 ${DIR}/260316_0232.mp3,\
in100out280 at300 v-2 fin5 fout5 ${DIR}/260318_0233.mp3,\
in0out180 at340 v-2 fin5 fout8 ${DIR}/260406_0251.mp3,\
in250out430 at380 v-2 fin5 fout5 ${DIR}/260316_0232.mp3,\
in150out330 at440 v-2 fin5 fout5 ${DIR}/260318_0233.mp3,\
in0out180 at480 v-2 fin5 fout10 ${DIR}/260406_0251.mp3,\
in100out280 at540 v-3 fin5 fout15 ${DIR}/260316_0232.mp3,\
in0out180 at600 v-3 fin5 fout20 ${DIR}/260318_0233.mp3,\
in0out120 at660 v-4 fin5 fout30 ${DIR}/260316_0231.mp3"

# Master volume arc
ARC="0:0.0,10:0.6,30:0.8,60:1.0,480:1.0,540:0.95,600:0.8,660:0.5,700:0.2,720:0.0"

echo "=== Dense Rhythmic Composition ==="
echo "Duration: 12 min | Tempo: 110 BPM | Tracks: 15"
echo "Sources: 260316_0232.mp3 (pulse 0.68), 260318_0233.mp3 (pulse 0.69),"
echo "         260406_0251.mp3 (motion), 260316_0231.mp3 (texture)"
echo ""

./tj "$EDL" "$OUT" --bpm 110 --arc "$ARC" --fade-in 3 --fade-out 5

echo ""
echo "Done! Output: $OUT"
