#!/bin/sh
set -e

cd "$(dirname "$0")"

OUT="$1"
BPM="${BPM:-auto}"

make

EDL="in0 out120 at0 livecoding/loudnorm_Fri_Aug_25_22_31_25_CEST_2017.flac, in0 out76 at120 livecoding/loudnorm_Fri_Aug_25_22_39_31_CEST_2017.flac, in0 out100 at135 livecoding/loudnorm_Fri_Oct_14_05_22_36_CEST_2016.flac, in0 out120 at240 livecoding/loudnorm_Fri_Aug__4_23_31_51_CEST_2017.flac, in0 out120 at360 livecoding/loudnorm_Fri_Oct_14_05_12_15_CEST_2016.flac, in0 out120 at480 livecoding/loudnorm_Fri_Oct__6_04_35_54_CEST_2017.flac, in0 out120 at600 livecoding/loudnorm_Mon_Apr_18_08_39_10_CEST_2016.flac, in0 out120 at720 livecoding/loudnorm_Mon_Apr_18_06_37_47_CEST_2016.flac, in0 out120 at840 livecoding/loudnorm_Mon_Oct__3_05_07_56_CEST_2016.flac, in0 out120 at960 livecoding/loudnorm_Mon_Sep_19_08_27_15_CEST_2016.flac, in0 out120 at1080 livecoding/loudnorm_Thu_Sep_29_01_34_28_CEST_2016.flac, in0 out120 at1200 livecoding/loudnorm_Sun_Sep_18_13_40_48_CEST_2016.flac, in100 out140 at1320 livecoding/loudnorm_Wed_Aug_30_21_20_32_CEST_2017_crop.flac, in0 out120 at1320 livecoding/loudnorm_Sat_Aug__5_00_37_56_CEST_2017.flac, in0 out120 at1440 livecoding/loudnorm_Wed_Sep_28_16_30_14_CEST_2016.flac, in0 out120 at1560 livecoding/loudnorm_Sun_Apr_17_06_24_12_CEST_2016.flac, in0 out120 at1620 livecoding/loudnorm_Tue_Jul_25_16_03_17_CEST_2017.flac, in200 out320 at600 livecoding/loudnorm_Fri_Aug__4_23_31_51_CEST_2017.flac, in150 out270 at840 livecoding/loudnorm_Fri_Oct_14_05_12_15_CEST_2016.flac, in250 out370 at1080 livecoding/loudnorm_Fri_Oct__6_04_35_54_CEST_2017.flac, in0 out780 at0 v-12db livecoding/loudnorm_Tue_Oct_25_23_53_35_CEST_2016.flac, in200 out980 at480 v-12db livecoding/loudnorm_Sat_Nov_26_03_10_59_CET_2016.flac, in400 out1100 at900 v-12db livecoding/loudnorm_Tue_Jul_25_16_03_17_CEST_2017.flac"

./tj "$EDL" $OUT --bpm "$BPM" --snap
