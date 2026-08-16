#!/bin/sh
set -e

cd "$(dirname "$0")"

OUT="${1:-unnamed_9min_mix.wav}"
BPM="${BPM:-auto}"

make

EDL="in0 out120 at0 livecoding/loudnorm_Fri_Aug_25_22_31_25_CEST_2017.flac, in0 out120 at30 livecoding/loudnorm_Fri_Aug_25_22_39_31_CEST_2017.flac, in0 out120 at24 livecoding/loudnorm_Fri_Oct_14_05_22_36_CEST_2016.flac, in0 out120 at120 livecoding/loudnorm_Fri_Aug__4_23_31_51_CEST_2017.flac, in0 out120 at132 livecoding/loudnorm_Fri_Oct_14_05_12_15_CEST_2016.flac, in0 out120 at144 livecoding/loudnorm_Fri_Oct__6_04_35_54_CEST_2017.flac, in0 out120 at240 livecoding/loudnorm_Mon_Apr_18_06_37_47_CEST_2016.flac, in0 out120 at252 livecoding/loudnorm_Mon_Apr_18_08_39_10_CEST_2016.flac, in0 out120 at264 livecoding/loudnorm_Mon_Oct__3_05_07_56_CEST_2016.flac, in0 out120 at360 livecoding/loudnorm_Mon_Sep_19_08_27_15_CEST_2016.flac, in0 out120 at372 livecoding/loudnorm_Thu_Sep_29_01_34_28_CEST_2016.flac, in0 out120 at384 livecoding/loudnorm_Sun_Sep_18_13_40_48_CEST_2016.flac, in100 out140 at500 livecoding/loudnorm_Wed_Aug_30_21_20_32_CEST_2017_crop.flac"

./tj "$EDL" "$OUT" --bpm "$BPM" --snap
