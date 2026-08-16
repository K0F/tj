#!/bin/sh
set -e

cd "$(dirname "$0")"

OUT="$1"

make

# Six-movement arc, native tempo (no --bpm), tempo changes only between movements:
#   I   0-360s  slow  ~108-115 (Sun_Apr_17, raining, slow_cycles + formant bed)
#   II  360-720s mid   ~119-126 (Thu_May__5, Tue_Sep__5, Wed_Sep_21, Thu_Oct_13 + Sat21 bed)
#   III 720-960s peak  ~144-147 (gold_engine, kick_his_deep_saw, abstractions_piano)
#   IV  960-1200s lowering ~118-120 (half_awake, Thu_Oct__6, Fri_Aug__4 + fine_tune bed)
#   V   1200-1500s ascent  ~128-141 (radio_mash, sunlighSonata, machinery, more_than_morning)
#   VI  1500-1740s finale  ~158-185 (perlin+birds, then abstractions_piano_beat+series)
EDL="in0 out120 at0 livecoding/loudnorm_Sun_Apr_17_21_59_33_CEST_2016.flac, in0 out110 at30 v-6db livecoding/loudnorm_deeply_awake.flac, in0 out120 at120 livecoding/loudnorm_raining.flac, in0 out120 at240 livecoding/loudnorm_slow_cycles.flac, in0 out360 at0 v-12db livecoding/loudnorm_formant_perlin_tone.flac, in0 out120 at360 livecoding/loudnorm_Thu_May__5_17_11_52_CEST_2016.flac, in0 out120 at480 livecoding/loudnorm_Tue_Sep__5_00_08_32_CEST_2017.flac, in0 out120 at510 livecoding/loudnorm_Wed_Sep_21_15_49_19_CEST_2016.flac, in0 out120 at600 livecoding/loudnorm_Thu_Oct_13_03_51_26_CEST_2016.flac, in0 out360 at360 v-12db livecoding/loudnorm_Sat21.flac, in0 out120 at720 livecoding/loudnorm_gold_engine.flac, in0 out110 at840 livecoding/loudnorm_kick_his_deep_saw.flac, in0 out90 at870 livecoding/loudnorm_abstractions_piano.flac, in0 out120 at960 livecoding/loudnorm_half_awake.flac, in0 out120 at1020 livecoding/loudnorm_Thu_Oct__6_01_11_01_CEST_2016.flac, in0 out120 at1080 livecoding/loudnorm_Fri_Aug__4_23_40_59_CEST_2017.flac, in0 out240 at960 v-12db livecoding/loudnorm_fine_tune.flac, in0 out120 at1200 livecoding/loudnorm_radio_mash.flac, in0 out110 at1300 livecoding/loudnorm_sunlighSonata.flac, in0 out90 at1410 livecoding/loudnorm_machinery.flac, in0 out90 at1410 livecoding/loudnorm_more_than_morning.flac, in0 out300 at1200 v-12db livecoding/loudnorm_more_than_morning2.flac, in0 out120 at1500 livecoding/loudnorm_perlin.flac, in0 out120 at1500 v-12db livecoding/loudnorm_birds_knows.flac, in0 out120 at1620 livecoding/loudnorm_abstractions_piano_beat.flac, in0 out90 at1650 livecoding/loudnorm_series_of_strange_meetings.flac"

./tj "$EDL" $OUT --snap
