#!/bin/sh
set -e

cd "$(dirname "$0")"

OUT="${1:-texture_night_mix.wav}"

make

# Layered by texture (see `./tj analyze livecoding/*.flac`):
#   beds (ambient):     formant_perlin_tone, perlin, passingPowerlines
#   movement (motion):  gold_engine
#   tops (pulse):       kick_his_deep_saw, abstractions_piano_beat, birds_knows
# Pulse layers never overlap - one rhythmic top at a time over the ambient
# beds so build-ups stay clean (the render should warn only about tempo/
# texture, never two pulsed layers). --keylock pulls everything into one key,
# --arc breathes the arrangement, --master finishes it.

./tj "in0 out330 at0 fin10 fout15 livecoding/formant_perlin_tone.flac, \
in0 out242 at8 fin12 fout10 livecoding/perlin.flac, \
in0 out105 at45 fin6 livecoding/gold_engine.flac, \
in0 out90 at60 fin4 fout6 v-6 livecoding/kick_his_deep_saw.flac, \
in0 out45 at165 fin5 fout5 v-6 livecoding/abstractions_piano_beat.flac, \
in0 out120 at210 fin8 fout12 livecoding/passingPowerlines_r1_session_2017-08-05_1635.flac, \
in0 out60 at250 fin5 fout8 v-6 livecoding/birds_knows.flac" \
"$OUT" --bpm auto --snap --keylock \
--arc 0:0.35,45:0.5,150:0.65,200:0.9,280:0.75,330:0.4 \
--master pop
