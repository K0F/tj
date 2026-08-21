#!/bin/bash
# Day Cycle - 2 hour composition from field recordings + music
# 12 movements x 600s: dawn -> morning -> midday -> afternoon -> evening -> night
#
# Two passes per movement:
#   A) music-only EDL rendered with --bpm auto --snap --keylock auto
#   B) rendered music + RAW field recordings (native speed, never stretched),
#      overlapped via at/v/fin/fout, mastered with --master subtle
# The 12 mastered parts are concatenated losslessly into day_cycle_2h_mix.wav.
#
# Field sources: /mnt/data/recordings/field/{2024,2025,2026}
# Music sources: ~/recordings (2606xx-2608xx session recordings)

set -e
cd "$(dirname "$0")"

MUS="$HOME/recordings"
FLD="/mnt/data/recordings/field"
PART_LEN=600
PREFIX="day_cycle_2h"
FORCE="${FORCE:-}"

make -s

# --- sanity-check every EDL entry: span>0 and end<=PART_LEN -----------------
validate_edl() {
    local edl="$1" label="$2"
    echo "$edl" | tr ',' '\n' | awk -v L="$PART_LEN" -v lbl="$label" '
    {
        at=0; inn=-1; out=-1
        n=split($0, t, " ")
        for (i=1; i<=n; i++) {
            if (t[i] ~ /^at/)      { sub(/^at/, "", t[i]);      at=t[i]+0 }
            else if (t[i] ~ /^in/) { sub(/^in/, "", t[i]);      inn=t[i]+0 }
            else if (t[i] ~ /^out/) { sub(/^out/, "", t[i]);    out=t[i]+0 }
        }
        if (inn >= 0 && out > 0) {
            span = out - inn
            if (span <= 0) { printf("%s: bad span in%d-out%d\n", lbl, inn, out); bad=1 }
            if (at + span > L + 0.001) { printf("%s: overflow end %.1f > %d (%s)\n", lbl, at+span, L, $0); bad=1 }
        }
        count++
    }
    END {
        if (count > 30) { printf("%s: %d entries exceeds MAX_TRACKS safety\n", lbl, count); exit 1 }
        if (bad) exit 1
    }'
}

CHECK_ONLY="${CHECK_ONLY:-}"

render_part() {
    local nn="$1" arc="$2" music_edl="$3" field_edl="$4"
    local base="${PREFIX}_part${nn}"

    validate_edl "$music_edl" "part${nn}/music"
    validate_edl "$field_edl" "part${nn}/field"
    [ -n "$CHECK_ONLY" ] && { echo "--- part ${nn}: EDL ok"; return 0; }

    local music_wav="${base}_music.wav"
    local part_wav="${base}.wav"
    local master_wav="${base}_master.wav"

    if [ -f "$master_wav" ] && [ -z "$FORCE" ]; then
        echo "--- part ${nn}: exists, skipping (FORCE=1 to rebuild)"
        return 0
    fi

    echo "--- part ${nn}: pass A (music, beat-matched/keylocked)"
    ./tj "$music_edl" "$music_wav" --bpm auto --snap --keylock auto \
        --arc "$arc" --fade-in 0.5 --fade-out 2

    echo "--- part ${nn}: pass B (+ field recordings, native speed)"
    local bed="in0 at0 v0 fin0.5 fout0.5 ${music_wav}"
    ./tj "${bed},${field_edl}" "$part_wav" \
        --fade-in 0.5 --fade-out 2 --master subtle

    local d
    d=$(LC_NUMERIC=C ffprobe -v error -show_entries format=duration -of default=nk=1:nw=1 "$master_wav")
    printf "    part %s rendered: %s s\n" "$nn" "$d"

    # BPM stretching can push entries past the window; trim to exactly
    # PART_LEN with a seam fade so concatenation stays on the grid.
    ffmpeg -v error -y -i "$master_wav" \
        -af "atrim=0:${PART_LEN},afade=t=out:st=$((PART_LEN-4)):d=4" \
        -c:a pcm_s16le -f wav "${master_wav}.trim" && mv "${master_wav}.trim" "$master_wav"
    d=$(LC_NUMERIC=C ffprobe -v error -show_entries format=duration -of default=nk=1:nw=1 "$master_wav")
    printf "    part %s done: %s s\n" "$nn" "$d"
}

# ============================================================================
# I. DAWN (parts 01-02)
# ============================================================================
render_part 01 "0:1.0,300:0.95,600:0.9" \
"in2000 out2600 at0 v-13 fin25 fout25 ${MUS}/260816_0300.wav" \
"in300 out900 at0 v-2 fin15 fout15 ${FLD}/2026/260212_0218.mp3,\
in0 out234 at240 v-3 fin12 fout12 ${FLD}/2024/240721_0064.wav,\
in1600 out1780 at420 v-3 fin15 fout20 ${FLD}/2026/260115_0213.wav"

render_part 02 "0:0.9,300:0.85,600:0.8" \
"in6000 out6600 at0 v-11 fin20 fout25 ${MUS}/260816_0300.wav,\
in210 out510 at300 v-13 fin25 fout25 ${MUS}/260816_0301.wav" \
"in0 out520 at0 v-2 fin15 fout15 ${FLD}/2026/260205_0216.wav,\
in160 out380 at380 v-4 fin15 fout20 ${FLD}/2024/240721_0063.wav,\
in0 out3 at500 v0 fin0.5 fout0.5 ${FLD}/2026/260326_0243.mp3"

# ============================================================================
# II. MORNING (parts 03-04)
# ============================================================================
render_part 03 "0:0.4,120:0.7,300:0.85,570:0.9,600:0.9" \
"in0 out600 at0 v-12 fin20 fout20 ${MUS}/260816_0300.wav,\
in100 out280 at60 v-6 fin10 fout10 ${MUS}/260722_0298.wav,\
in1500 out1680 at240 v-7 fin8 fout10 ${MUS}/260817_0304.wav,\
in240 out510 at300 v-11 fin20 fout20 ${MUS}/260816_0301.wav" \
"in0 out373 at0 v-4 fin12 fout12 ${FLD}/2026/260406_0251.mp3,\
in100 out400 at300 v-5 fin15 fout15 ${FLD}/2025/250301_0176.wav,\
in0 out95 at470 v-4 fin6 fout10 ${FLD}/2024/241121_0172.wav"

render_part 04 "0:0.6,180:0.8,360:1.0,600:1.0" \
"in0 out600 at0 v-12 fin15 fout15 ${MUS}/260816_0300.wav,\
in240 out430 at90 v-5 fin8 fout8 ${MUS}/260722_0298.wav,\
in1550 out1710 at210 v-7 fin8 fout10 ${MUS}/260817_0304.wav,\
in2700 out2960 at330 v-6 fin10 fout15 ${MUS}/260816_0302.wav,\
in3050 out3210 at420 v-7 fin8 fout12 ${MUS}/260816_0299.wav" \
"in0 out346 at60 v-5 fin12 fout12 ${FLD}/2026/260316_0232.mp3,\
in0 out300 at300 v-6 fin10 fout12 ${FLD}/2025/250905_0204.wav,\
in2100 out2280 at420 v-6 fin15 fout20 ${FLD}/2026/260215_0222.mp3"

# ============================================================================
# III. MIDDAY (parts 05-06) - peak density
# ============================================================================
render_part 05 "0:0.8,120:1.0,480:1.0,600:1.0" \
"in0 out600 at0 v-11 fin10 fout15 ${MUS}/260816_0300.wav,\
in2700 out3040 at0 v-6 fin10 fout10 ${MUS}/260816_0302.wav,\
in100 out280 at120 v-4 fin6 fout8 ${MUS}/260722_0298.wav,\
in3250 out3430 at180 v-5 fin6 fout8 ${MUS}/260817_0304.wav,\
in480 out660 at300 v-4 fin6 fout8 ${MUS}/260722_0298.wav,\
in6300 out6480 at390 v-7 fin8 fout12 ${MUS}/260816_0302.wav" \
"in1200 out1720 at0 v-3 fin12 fout12 ${FLD}/2026/260205_0216.wav,\
in0 out52 at240 v-5 fin4 fout8 ${FLD}/2025/250905_0202.wav,\
in0 out164 at360 v-5 fin8 fout10 ${FLD}/2026/260609_0281.wav,\
in500 out680 at420 v-8 fin15 fout20 ${FLD}/2026/260220_0224.mp3"

render_part 06 "0:1.0,300:1.0,540:1.0,600:0.9" \
"in2000 out2600 at0 v-11 fin15 fout15 ${MUS}/260816_0300.wav,\
in2700 out3030 at60 v-5 fin8 fout10 ${MUS}/260816_0302.wav,\
in240 out430 at150 v-4 fin6 fout8 ${MUS}/260722_0298.wav,\
in3450 out3630 at240 v-5 fin6 fout8 ${MUS}/260817_0304.wav,\
in540 out700 at330 v-4 fin6 fout8 ${MUS}/260722_0298.wav,\
in6350 out6510 at420 v-6 fin8 fout12 ${MUS}/260816_0302.wav,\
in1950 out2070 at480 v-6 fin8 fout14 ${MUS}/260816_0299.wav" \
"in500 out800 at0 v-7 fin10 fout10 ${FLD}/2026/260220_0224.mp3,\
in0 out260 at300 v-5 fin10 fout12 ${FLD}/2025/250605_0188.wav,\
in0 out180 at420 v-5 fin10 fout14 ${FLD}/2024/240402_0028.wav,\
in0 out3 at540 v0 fin0.5 fout0.5 ${FLD}/2026/260501_0255.mp3"

# ============================================================================
# IV. AFTERNOON (parts 07-08) - rupture waves decaying
# ============================================================================
render_part 07 "0:0.9,150:1.0,330:0.85,450:0.9,600:0.85" \
"in0 out600 at0 v-12 fin12 fout15 ${MUS}/260816_0300.wav,\
in3650 out3830 at60 v-7 fin8 fout10 ${MUS}/260817_0305.wav,\
in120 out280 at150 v-5 fin6 fout8 ${MUS}/260722_0298.wav,\
in5250 out5410 at240 v-5 fin6 fout8 ${MUS}/260817_0304.wav,\
in6650 out6790 at330 v-7 fin8 fout10 ${MUS}/260816_0302.wav,\
in850 out1010 at420 v-7 fin8 fout12 ${MUS}/260817_0305.wav" \
"in0 out340 at60 v-5 fin10 fout10 ${FLD}/2024/240815_0098.wav,\
in0 out219 at330 v-5 fin10 fout12 ${FLD}/2025/250722_0193.wav,\
in0 out120 at480 v-5 fin8 fout14 ${FLD}/2025/250831_0196.wav"

render_part 08 "0:0.85,240:0.75,420:0.6,600:0.55" \
"in0 out600 at0 v-12 fin12 fout15 ${MUS}/260816_0300.wav,\
in2650 out2930 at60 v-8 fin10 fout12 ${MUS}/260816_0302.wav,\
in1850 out2010 at240 v-7 fin10 fout12 ${MUS}/260816_0303.wav,\
in2400 out2560 at360 v-7 fin8 fout12 ${MUS}/260816_0299.wav,\
in2250 out2330 at480 v-8 fin8 fout14 ${MUS}/260816_0299.wav" \
"in0 out277 at0 v-5 fin10 fout12 ${FLD}/2026/260316_0231.mp3,\
in0 out271 at240 v-4 fin12 fout15 ${FLD}/2024/240914_0142.wav,\
in0 out128 at470 v-4 fin8 fout12 ${FLD}/2026/260401_0246.mp3"

# ============================================================================
# V. EVENING (parts 09-10)
# ============================================================================
render_part 09 "0:0.6,240:0.75,480:0.8,600:0.8" \
"in4000 out4600 at0 v-10 fin25 fout25 ${MUS}/260816_0300.wav,\
in950 out1230 at120 v-9 fin15 fout15 ${MUS}/260817_0305.wav,\
in3150 out3330 at240 v-8 fin12 fout15 ${MUS}/260816_0299.wav,\
in240 out480 at360 v-11 fin20 fout20 ${MUS}/260816_0301.wav" \
"in0 out219 at0 v-3 fin15 fout15 ${FLD}/2025/250722_0191.wav,\
in0 out262 at180 v-4 fin12 fout12 ${FLD}/2025/250422_0182.wav,\
in3000 out3240 at360 v-5 fin15 fout15 ${FLD}/2026/260428_0254.mp3,\
in600 out720 at480 v-2 fin10 fout12 ${FLD}/2026/260410_0252.mp3"

render_part 10 "0:0.7,300:0.6,540:0.5,600:0.45" \
"in6000 out6600 at0 v-11 fin20 fout25 ${MUS}/260816_0300.wav,\
in850 out1130 at180 v-9 fin15 fout18 ${MUS}/260817_0305.wav,\
in2550 out2628 at360 v-9 fin12 fout15 ${MUS}/260816_0303.wav,\
in6050 out6170 at480 v-10 fin15 fout20 ${MUS}/260816_0303.wav" \
"in0 out300 at0 v-4 fin12 fout12 ${FLD}/2025/251111_0210.wav,\
in0 out240 at240 v-3 fin12 fout12 ${FLD}/2025/250604_0187.wav,\
in0 out180 at420 v-4 fin15 fout20 ${FLD}/2024/240824_0117.wav,\
in0 out3 at560 v0 fin0.5 fout0.5 ${FLD}/2026/260501_0255.mp3"

# ============================================================================
# VI. NIGHT (parts 11-12) - dissolve into pure field recordings
# ============================================================================
render_part 11 "0:1.0,600:1.0" \
"in2000 out2450 at60 v-14 fin30 fout35 ${MUS}/260816_0300.wav,\
in1250 out1430 at300 v-14 fin20 fout25 ${MUS}/260816_0303.wav" \
"in0 out600 at0 v-2 fin20 fout25 ${FLD}/2026/260204_0215.wav,\
in0 out234 at300 v-2 fin15 fout20 ${FLD}/2024/240721_0064.wav,\
in600 out780 at420 v-3 fin15 fout20 ${FLD}/2026/260115_0213.wav,\
in2400 out2500 at500 v-3 fin10 fout15 ${FLD}/2026/260331_0244.mp3"

render_part 12 "0:1.0,600:1.0" \
"in4000 out4300 at0 v-16 fin30 fout45 ${MUS}/260816_0300.wav" \
"in0 out600 at0 v-2 fin15 fout30 ${FLD}/2026/260212_0218.mp3,\
in0 out130 at300 v-2 fin10 fout15 ${FLD}/2024/240822_0108.wav,\
in0 out120 at430 v-3 fin10 fout15 ${FLD}/2026/260410_0252.mp3,\
in0 out120 at470 v-2 fin10 fout25 ${FLD}/2024/240721_0064.wav"

if [ -n "$CHECK_ONLY" ]; then
    echo "All EDLs valid."
    exit 0
fi

# ============================================================================
# Concatenate the mastered parts losslessly
# ============================================================================
echo ""
echo "=== concatenating parts ==="
LIST=$(mktemp)
rm -f "${PREFIX}_mix.wav"
for n in 01 02 03 04 05 06 07 08 09 10 11 12; do
    echo "file '${PWD}/${PREFIX}_part${n}_master.wav'" >> "$LIST"
done
ffmpeg -v error -y -f concat -safe 0 -i "$LIST" -c copy "${PREFIX}_mix.wav"
rm -f "$LIST"

# ============================================================================
# Exports + verification
# ============================================================================
echo "=== exports ==="
[ -f "${PREFIX}_mix.flac" ] || ffmpeg -v error -y -i "${PREFIX}_mix.wav" -c:a flac "${PREFIX}_mix.flac"
[ -f "${PREFIX}_mix.mp3" ] || ffmpeg -v error -y -i "${PREFIX}_mix.wav" -c:a libmp3lame -b:a 320k "${PREFIX}_mix.mp3"

for f in "${PREFIX}_mix.wav" "${PREFIX}_mix.flac" "${PREFIX}_mix.mp3"; do
    d=$(LC_NUMERIC=C ffprobe -v error -show_entries format=duration -of default=nk=1:nw=1 "$f")
    printf "%-28s %s s (%s min)\n" "$f" "$d" "$(echo "$d" | awk '{print $1/60}')"
done

echo ""
echo "Done! Output: ${PREFIX}_mix.{wav,flac,mp3}"
