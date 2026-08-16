# tj

Renders an audio mix from a text EDL (Edit Decision List) to a WAV file.
Single-file C tool; shells out to `ffmpeg` for decode/slice, and to
`soundstretch`/`keyfinder-cli` for per-track analysis (BPM + musical key).

## Requirements

- `gcc`
- `ffmpeg` on `PATH`
- `soundstretch` for BPM analysis / beat-matching (the SoundTouch library,
  the same one Mixxx's engine uses)
- `keyfinder-cli` for key analysis (libKeyFinder, the library Mixxx uses)

## Build

```sh
make
```

## Usage

```sh
./tj analyze <file>...                              # print BPM + key per track
./tj "<edl_string>" <output.wav> [--bpm [auto|<bpm>]] [--snap]
```

Analysis results are cached in `~/.cache/tj/`, so repeat runs are instant.

### EDL syntax

Tracks are comma-separated. Each track may start with optional time tags
followed by a file path:

- `in<sec>` — start offset into the source
- `out<sec>` — end offset into the source
- `at<sec>` — position on the output timeline
- `v<db>` — per-track volume in dB (e.g. `v-6db` for background, `v0db` default)

### Options

- `--bpm auto` — analyze every track and time-stretch all of them to the
  median detected BPM (beat-matching)
- `--bpm <bpm>` — time-stretch to a fixed target BPM
- `--snap` — snap `in`/`out`/`at` times to the nearest beat on the grid
  (source tags use each track's own BPM, `at` uses the target BPM)

### Example

```sh
./tj "in10out50 at2 input1.mp3, in5out25 at10 v-6db input2.flac" final.wav
./tj "in0 out120 at0 a.flac, in0 out120 at12 b.flac" beatmatched.wav --bpm auto --snap
```

## Details

- Output: 16-bit stereo PCM, 48 kHz WAV
- Up to 32 tracks
- ~1.2 s equal-power sine-law fade-in and ~15 s fade-out per track (studio default)
- Float mixing with fixed -3 dB headroom (0.7071x) and TPDF dither
