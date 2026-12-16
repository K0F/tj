# tj

Single-file C tool that renders a mix from a text EDL (Edit Decision List) to
a WAV file. It shells out to `ffmpeg` (decode/slice) and to
`soundstretch`/`keyfinder-cli`/`aubioonset` for per-track analysis
(BPM + musical key + rhythmic texture).

## Build

```sh
make
```

## Usage

```sh
./tj analyze <file>...   # print BPM, key, and texture per track
./tj "<edl>" out.wav [--bpm [auto|<bpm>]] [--snap] [--keylock [auto|<key>]]
    [--fade-in <s>] [--fade-out <s>] [--long] [--arc t:g,...]
    [--master [pop|subtle|space|<graph>]] [-AV]
./tj --scsynth [out.wav] [--sc-style day|storm|drift|pulse|rupture]
    [--sc-arc arch|surge|plateau|waves|fracture] [--sc-len 15m]
    [--sc-dense 1..6] [--sc-seed N] [-AV]
./tj --waveform-only <audio> [out.mp4]
```

Analysis results are cached in `~/.cache/tj/`, so repeat runs are instant.

### EDL syntax

Tracks are comma-separated. Optional tags precede each file path:

- `in<sec>` / `out<sec>` — slice start/end into the source
- `at<sec>` — position on the output timeline
- `v<db>` — per-track volume, e.g. `v-6db`
- `fin<sec>` / `fout<sec>` — per-track fade-in/out

### Options

- `--bpm auto|<bpm>` — time-stretch tracks to a target BPM (beat-matching)
- `--snap` — snap times to the beat grid
- `--keylock [auto|<key>]` — transpose all tracks into one musical key
- `--arc t:g,...` — master volume automation, e.g. `0:0.3,60:0.5,120:1.0`
- `--master [pop|subtle|<graph>]` — compressor/stereo/limiter pass, written to
  `out_master.wav`, hard-limited to -3 dBFS

### Example

```sh
./tj "in0 out90 at0 fin8 perlin.flac, in0 out90 at12 fout6 v-6 kick.flac" \
     night.wav --keylock --arc 0:0.3,45:0.6,90:1.0 --master pop
```

## Texture labels

`ambient` — sparse bed (drones, pads), `motion` — moderate activity,
`pulse` — steady beat/kick, a good top layer. When rendering, `tj` warns
about overlapping-track clashes: distant keys, tempo mismatch, two pulsed
layers on top of each other, or a motion/pulse layer with no ambient bed
underneath it.

## Requirements

`gcc`, `ffmpeg`, `soundstretch`, `keyfinder-cli`, `aubioonset`.

All are optional except `gcc` (build) and `ffmpeg` (decode/slice). Missing
analyzers degrade gracefully: BPM, key, and texture are simply reported as
unknown and the mixed output is still correct.

## Termux (Android)

Build and run this inside Termux:

```sh
pkg install clang make ffmpeg soundtouch aubio
make
```

Termux provides `soundstretch` (from `soundtouch`) and `aubioonset` (from
`aubio`); there is no `keyfinder-cli` package, so key detection reports `?`
and `--keylock` mode is unavailable — BPM matching and texture analysis still
work. Everything else (slicing, mixing, `--master`) is identical to desktop
Linux.
