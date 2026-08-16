# tj

Renders an audio mix from a text EDL (Edit Decision List) to a WAV file.
Single-file C tool; shells out to `ffmpeg` for decode/slice, and to
`soundstretch`/`keyfinder-cli`/`aubioonset` for per-track analysis
(BPM + musical key + rhythmic texture).

## Requirements

- `gcc`
- `ffmpeg` on `PATH`
- `soundstretch` for BPM analysis / beat-matching (the SoundTouch library,
  the same one Mixxx's engine uses)
- `keyfinder-cli` for key analysis (libKeyFinder, the library Mixxx uses)
- `aubioonset` (aubio) for rhythmic-texture analysis

## Build

```sh
make
```

## Usage

```sh
./tj analyze <file>...   # print BPM + key + texture per track
./tj "<edl_string>" <output.wav> [--bpm [auto|<bpm>]] [--snap]
    [--keylock [auto|<key>]] [--fade-in <s>] [--fade-out <s>]
    [--arc t:g,...] [--master [pop|subtle|<graph>]]
```

Analysis results are cached in `~/.cache/tj/`, so repeat runs are instant.

### EDL syntax

Tracks are comma-separated. Each track may start with optional time tags
followed by a file path:

- `in<sec>` — start offset into the source
- `out<sec>` — end offset into the source
- `at<sec>` — position on the output timeline
- `v<db>` — per-track volume in dB (e.g. `v-6db` for background, `v0db` default)
- `fin<sec>` — fade-in length for this track (overrides `--fade-in`)
- `fout<sec>` — fade-out length for this track (overrides `--fade-out`)

### Options

- `--bpm auto` — analyze every track and time-stretch all of them to the
  median detected BPM (beat-matching)
- `--bpm <bpm>` — time-stretch to a fixed target BPM
- `--snap` — snap `in`/`out`/`at` times to the nearest beat on the grid
  (source tags use each track's own BPM, `at` uses the target BPM)
- `--keylock [auto|<key>]` — transpose every track into one musical key.
  `auto` picks the most common detected key; default is `auto`.
- `--fade-in <s>` / `--fade-out <s>` — global default per-track fade lengths
- `--arc t:g,...` — master dynamics automation over the whole timeline,
  e.g. `0:0.3,60:0.5,120:1.0` (quiet build-up to a loud peak)
- `--master [pop|subtle|<graph>]` — final mastering pass (compressor + stereo
  tools + limiter). `pop` = heavy glue compression, `subtle` = light. A raw
  ffmpeg `-af` graph string is also accepted. Output is written to
  `<output>_master.wav`, hard peak-limited to -3 dBFS.

### Analyze output

`tj analyze` prints, per file: BPM, key (Camelot), onset density (onsets/s),
pulse (0..1 envelope periodicity), steadiness (RMS variation) and a texture
label:

- `ambient` — sparse onset bed (drones, pads, long textures)
- `motion` — moderate activity
- `pulse` — steady beat/kick (good rhythmic top layer)

When rendering, `tj` warns about clashes between overlapping tracks:
distant Camelot keys, tempo mismatch (unless beat-matching), two pulsed
layers on top of each other — use `v-6db` on one — and any motion/pulse
layer with no ambient bed beneath it (layer one for a build-up).

### Example

```sh
./tj "in10out50 at2 input1.mp3, in5out25 at10 v-6db input2.flac" final.wav
./tj "in0 out120 at0 a.flac, in0 out120 at12 b.flac" beatmatched.wav --bpm auto --snap
./tj "in0 out90 at0 fin8 perlin.flac, in0 out90 at12 fout6 v-6 kick.flac" night.wav \
     --keylock --arc 0:0.3,45:0.6,90:1.0 --master pop
```

## Details

- Output: 16-bit stereo PCM, 48 kHz WAV
- Up to 32 tracks
- ~1.2 s equal-power sine-law fade-in and ~15 s fade-out per track (studio default)
- Float mixing with fixed -3 dB headroom (0.7071x) and TPDF dither
- Key-lock uses ffmpeg's `asetrate`+`aresample` pitch chain (no tempo change)
- Mastering output is peak-limited to -3 dBFS in-process (ffmpeg `alimiter`
  alone is not a reliable hard ceiling)
- Analysis samples 1 min from the start; sources over 2 min are also sampled
  from the middle and the more rhythmic window wins, so a long quiet intro
  can't hide a pulsing set
