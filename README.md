# tj

Renders an audio mix from a text EDL (Edit Decision List) to a WAV file.
Single-file C tool; uses `ffmpeg` on the command line to decode and slice audio.

## Requirements

- `gcc`
- `ffmpeg` on `PATH`

## Build

```sh
make
```

## Usage

```sh
./tj "<edl_string>" <output.wav>
```

Tracks are comma-separated. Each track may start with optional time tags
followed by a file path:

- `in<sec>` — start offset into the source
- `out<sec>` — end offset into the source
- `at<sec>` — position on the output timeline

### Example

```sh
./tj "in10out50 at2 input1.mp3, in5out25 at10 input2.flac" final.wav
```

## Details

- Output: 16-bit stereo PCM, 48 kHz WAV
- Up to 32 tracks
- ~50 ms equal-power sine-law fade in/out per track
- 16-bit clipping protection when mixing
