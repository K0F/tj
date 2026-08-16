#!/bin/sh
set -e

cd "$(dirname "$0")"

OUT="$1"
BPM="${BPM:-auto}"

make

EDL="in0 out120 at0 livecoding/loudnorm_Thu_May__5_17_11_52_CEST_2016.flac, in0 out120 at120 livecoding/loudnorm_Tue_Sep__5_00_08_32_CEST_2017.flac, in0 out120 at240 livecoding/loudnorm_Sun_Sep_17_18_08_06_CEST_2017.flac, in0 out120 at360 livecoding/loudnorm_Thu_Oct_13_03_51_26_CEST_2016.flac, in0 out120 at480 livecoding/loudnorm_Wed_Sep_21_15_49_19_CEST_2016.flac, in0 out120 at600 livecoding/loudnorm_Thu_Sep__7_02_42_21_CEST_2017.flac, in0 out120 at720 livecoding/loudnorm_Thu_Oct__5_03_29_59_CEST_2017.flac, in0 out120 at840 livecoding/loudnorm_Sun_May__8_19_15_47_CEST_2016.flac, in0 out120 at960 livecoding/loudnorm_Thu_Oct__6_01_11_01_CEST_2016.flac, in0 out120 at1080 livecoding/loudnorm_Sat_Jan_21_17_29_26_CET_2017.flac, in0 out120 at1200 livecoding/loudnorm_Thu_Jul_27_12_08_18_CEST_2017.flac, in0 out120 at1320 livecoding/loudnorm_Thu_Sep__7_01_46_53_CEST_2017.flac, in0 out120 at1440 livecoding/loudnorm_Thu_Oct__6_01_28_05_CEST_2016.flac, in0 out120 at1560 livecoding/loudnorm_Sun_Apr_17_21_59_33_CEST_2016.flac, in0 out120 at1620 livecoding/loudnorm_Fri_Aug__4_23_40_59_CEST_2017.flac, in300 out420 at300 livecoding/loudnorm_Sun_Sep_17_18_08_06_CEST_2017.flac, in200 out320 at660 livecoding/loudnorm_Wed_Sep_21_15_49_19_CEST_2016.flac, in300 out420 at900 livecoding/loudnorm_Sun_May__8_19_15_47_CEST_2016.flac, in0 out780 at0 v-12db livecoding/loudnorm_Fri_Aug__4_23_40_59_CEST_2017.flac, in200 out900 at480 v-12db livecoding/loudnorm_Sat_Jan_21_17_29_26_CET_2017.flac, in300 out1000 at900 v-12db livecoding/loudnorm_Thu_Sep__7_01_46_53_CEST_2017.flac"

./tj "$EDL" $OUT --bpm "$BPM" --snap
