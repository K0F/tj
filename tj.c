#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <ctype.h>
#include <math.h>
#include <unistd.h>
#include <sys/stat.h>
#include <glob.h>

#define TARGET_SAMPLE_RATE 48000
#define TARGET_CHANNELS 2
#define MAX_TRACKS 32
#define FADE_IN_SECONDS 1.2f
#define FADE_OUT_SECONDS 15.0f
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

typedef struct {
    char filepath[512];
    float in_sec;
    float out_sec;
    int has_in;
    int has_out;
    float at_sec;
    int has_at;
    float vol;
} TrackSpec;

// Standard WAV header structure
typedef struct {
    char riff[4];
    uint32_t overall_size;
    char wave[4];
    char fmt_chunk_marker[4];
    uint32_t length_of_fmt;
    uint16_t format_type;
    uint16_t channels;
    uint32_t sample_rate;
    uint32_t byterate;
    uint16_t block_align;
    uint16_t bits_per_sample;
    char data_chunk_id[4];
    uint32_t data_size;
} WavHeader;

// TPDF dither (1 LSB) to avoid quantization distortion in float->int16
static uint32_t dither_state = 0x12345678u;
static float tpdf_dither(void) {
    dither_state = dither_state * 1664525u + 1013904223u;
    float a = ((dither_state >> 8) & 0xFFFF) * (1.0f / 65535.0f);
    dither_state = dither_state * 1664525u + 1013904223u;
    float b = ((dither_state >> 8) & 0xFFFF) * (1.0f / 65535.0f);
    return a - b;
}

int write_wav(const char *filename, const float *data, uint32_t num_samples, float scale) {
    FILE *fp = fopen(filename, "wb");
    if (!fp) return 0;

    uint32_t data_size = num_samples * sizeof(int16_t);
    WavHeader header;
    memcpy(header.riff, "RIFF", 4);
    header.overall_size = data_size + 36;
    memcpy(header.wave, "WAVE", 4);
    memcpy(header.fmt_chunk_marker, "fmt ", 4);
    header.length_of_fmt = 16;
    header.format_type = 1; // PCM
    header.channels = TARGET_CHANNELS;
    header.sample_rate = TARGET_SAMPLE_RATE;
    header.bits_per_sample = 16;
    header.block_align = (TARGET_CHANNELS * 16) / 8;
    header.byterate = TARGET_SAMPLE_RATE * header.block_align;
    memcpy(header.data_chunk_id, "data", 4);
    header.data_size = data_size;

    fwrite(&header, sizeof(WavHeader), 1, fp);
    for (uint32_t i = 0; i < num_samples; i++) {
        float v = data[i] * scale + tpdf_dither();
        if (v > 32767.0f) v = 32767.0f;
        if (v < -32768.0f) v = -32768.0f;
        int16_t s = (int16_t)lrintf(v);
        fwrite(&s, sizeof(int16_t), 1, fp);
    }
    fclose(fp);
    return 1;
}

static void trim_ws(char *s) {
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = '\0';
    char *p = s;
    while (*p && isspace((unsigned char)*p)) p++;
    if (p != s) memmove(s, p, strlen(p) + 1);
}

// FNV-1a hash of a string, for cache keys
static unsigned long fnv1a(const char *s) {
    unsigned long h = 14695981039346656037UL;
    while (*s) {
        h ^= (unsigned char)*s++;
        h *= 1099511628211UL;
    }
    return h;
}

static void cache_dir(char *buf, size_t n) {
    const char *home = getenv("HOME");
    if (home) snprintf(buf, n, "%s/.cache/tj", home);
    else snprintf(buf, n, ".tj_cache");
}

static void cache_path(const char *file, const char *ext, char *buf, size_t n) {
    char dir[512];
    cache_dir(dir, sizeof(dir));
    mkdir(dir, 0700);
    snprintf(buf, n, "%s/%08lx.%s", dir, fnv1a(file), ext);
}

static int read_cached_float(const char *file, const char *ext, float *val) {
    char path[1024];
    cache_path(file, ext, path, sizeof(path));
    FILE *fp = fopen(path, "r");
    if (!fp) return 0;
    if (fscanf(fp, "%f", val) != 1) { fclose(fp); return 0; }
    fclose(fp);
    return 1;
}

static void write_cached_float(const char *file, const char *ext, float val) {
    char path[1024];
    cache_path(file, ext, path, sizeof(path));
    FILE *fp = fopen(path, "w");
    if (!fp) return;
    fprintf(fp, "%.4f\n", val);
    fclose(fp);
}

static int read_cached_str(const char *file, const char *ext, char *val, size_t n) {
    char path[1024];
    cache_path(file, ext, path, sizeof(path));
    FILE *fp = fopen(path, "r");
    if (!fp) return 0;
    if (!fgets(val, (int)n, fp)) { fclose(fp); return 0; }
    fclose(fp);
    trim_ws(val);
    return val[0] != '\0';
}

static void write_cached_str(const char *file, const char *ext, const char *val) {
    char path[1024];
    cache_path(file, ext, path, sizeof(path));
    FILE *fp = fopen(path, "w");
    if (!fp) return;
    fprintf(fp, "%s\n", val);
    fclose(fp);
}

// Capture a command's combined stdout+stderr into a buffer
static int run_capture(const char *cmd, char *out, size_t outlen) {
    if (outlen == 0) return system(cmd) == 0 ? 0 : -1;
    FILE *p = popen(cmd, "r");
    if (!p) return -1;
    size_t total = 0;
    while (total + 1 < outlen) {
        size_t r = fread(out + total, 1, outlen - total - 1, p);
        if (r == 0) break;
        total += r;
    }
    out[total] = '\0';
    int rc = pclose(p);
    return rc == 0 ? 0 : -1;
}

// Decode a file to a temp mono 44.1k WAV for analysis
static int decode_analysis_wav(const char *file, char *wav, size_t n) {
    snprintf(wav, n, "/tmp/tj_analyze_%d.wav", (int)getpid());
    char cmd[4096];
    snprintf(cmd, sizeof(cmd), "ffmpeg -v quiet -y -i \"%s\" -ac 1 -ar 44100 -f wav \"%s\"",
             file, wav);
    return system(cmd) == 0 ? 0 : -1;
}

// BPM via soundstretch (SoundTouch, the same library Mixxx's engine uses)
static float detect_bpm(char *wav) {
    char cmd[4096];
    char out[1024] = "";
    snprintf(cmd, sizeof(cmd), "soundstretch \"%s\" -bpm 2>&1", wav);
    if (run_capture(cmd, out, sizeof(out)) != 0) return 0.0f;
    const char *p = strstr(out, "Detected BPM rate");
    if (!p) return 0.0f;
    float bpm = atof(p + strlen("Detected BPM rate"));
    if (bpm < 30.0f || bpm > 500.0f) return 0.0f;
    return bpm;
}

// Musical key via keyfinder-cli (libKeyFinder, the same library Mixxx uses)
static void detect_key(char *wav, char *key, size_t keylen) {
    char cmd[4096];
    char out[256] = "";
    snprintf(cmd, sizeof(cmd), "keyfinder-cli -n camelot \"%s\" 2>/dev/null", wav);
    if (run_capture(cmd, out, sizeof(out)) == 0) {
        trim_ws(out);
        snprintf(key, keylen, "%s", out[0] ? out : "?");
    } else {
        snprintf(key, keylen, "?");
    }
}

// Analyze one track (BPM + key), caching results in ~/.cache/tj
static int analyze_track(const char *file, float *bpm, char *key, size_t keylen) {
    int have_bpm = read_cached_float(file, "bpm", bpm);
    int have_key = read_cached_str(file, "key", key, keylen);
    if (have_bpm && have_key) return 1;

    char wav[512];
    if (decode_analysis_wav(file, wav, sizeof(wav)) != 0) return 0;

    if (!have_bpm) {
        float b = detect_bpm(wav);
        if (b > 0) {
            *bpm = b;
            write_cached_float(file, "bpm", b);
            have_bpm = 1;
        }
    }
    if (!have_key) {
        char k[32];
        detect_key(wav, k, sizeof(k));
        if (k[0] && k[0] != '?') {
            snprintf(key, keylen, "%s", k);
            write_cached_str(file, "key", k);
            have_key = 1;
        } else {
            snprintf(key, keylen, "?");
        }
    }

    unlink(wav);
    return have_bpm || have_key;
}

// Next available tj_take_NNN_* take number in the current working directory
static int next_take(void) {
    glob_t g;
    int max = 0;
    if (glob("tj_take_*.wav", 0, NULL, &g) == 0) {
        for (size_t i = 0; i < g.gl_pathc; i++) {
            int n;
            if (sscanf(g.gl_pathv[i], "tj_take_%d", &n) == 1 && n > max) max = n;
        }
        globfree(&g);
    }
    return max + 1;
}

static int cmp_float(const void *a, const void *b) {
    float x = *(const float *)a, y = *(const float *)b;
    return (x > y) - (x < y);
}

static float median_bpm(float *arr, int n) {
    if (n <= 0) return 0.0f;
    qsort(arr, (size_t)n, sizeof(float), cmp_float);
    if (n % 2 == 1) return arr[n / 2];
    return (arr[n / 2 - 1] + arr[n / 2]) / 2.0f;
}

// Snap a time to the nearest beat at the given BPM
static float snap_beat(float sec, float bpm) {
    if (bpm <= 0.0f) return sec;
    float beat = 60.0f / bpm;
    return roundf(sec / beat) * beat;
}

// Build an ffmpeg atempo filter chain for a tempo factor
static void tempo_filter(char *filt, size_t n, float factor) {
    if (factor <= 0.0f) { snprintf(filt, n, "atempo=1"); return; }
    char *p = filt;
    size_t left = n;
    int first = 1;
    while (factor > 2.0f && left > 16) {
        if (!first) *p++ = ',';
        first = 0;
        int w = snprintf(p, left, "atempo=2.0");
        if (w < 0 || (size_t)w >= left) return;
        p += w; left -= (size_t)w;
        factor /= 2.0f;
    }
    while (factor < 0.5f && left > 16) {
        if (!first) *p++ = ',';
        first = 0;
        int w = snprintf(p, left, "atempo=0.5");
        if (w < 0 || (size_t)w >= left) return;
        p += w; left -= (size_t)w;
        factor /= 0.5f;
    }
    if (!first && left > 1) { *p++ = ','; left--; }
    snprintf(p, left, "atempo=%.6g", factor);
}

// Parse a single EDL token like "in10out50 at2 input.mp3"
void parse_track_spec(const char *str, TrackSpec *spec) {
    memset(spec, 0, sizeof(TrackSpec));
    spec->vol = 1.0f;
    char buffer[1024];
    strncpy(buffer, str, sizeof(buffer));
    
    char *p = buffer;
    while (*p) {
        while (*p && isspace(*p)) p++;
        if (!*p) break;
        
        if (strncmp(p, "in", 2) == 0 && (isdigit(p[2]) || p[2] == '.')) {
            spec->in_sec = atof(p + 2);
            spec->has_in = 1;
            while (*p && !isspace(*p)) p++;
        } else if (strncmp(p, "out", 3) == 0 && (isdigit(p[3]) || p[3] == '.')) {
            spec->out_sec = atof(p + 3);
            spec->has_out = 1;
            while (*p && !isspace(*p)) p++;
        } else if (strncmp(p, "at", 2) == 0 && (isdigit(p[2]) || p[2] == '.')) {
            spec->at_sec = atof(p + 2);
            spec->has_at = 1;
            while (*p && !isspace(*p)) p++;
        } else if (p[0] == 'v' && (isdigit(p[1]) || p[1] == '-' || p[1] == '.')) {
            spec->vol = powf(10.0f, atof(p + 1) / 20.0f);
            while (*p && !isspace(*p)) p++;
        } else {
            while (*p && isspace(*p)) p++;
            strncpy(spec->filepath, p, sizeof(spec->filepath));
            size_t len = strlen(spec->filepath);
            while (len > 0 && (spec->filepath[len-1] == '\n' || spec->filepath[len-1] == '\r' || isspace(spec->filepath[len-1]))) {
                spec->filepath[--len] = '\0';
            }
            break;
        }
    }
}

// Load and slice audio on-the-fly via FFmpeg pipe, optionally time-stretched
int16_t* load_audio_slice(TrackSpec *spec, uint32_t *out_num_samples, float tempo) {
    char cmd[2048];
    char filt[128];
    if (tempo <= 0.0f) tempo = 1.0f;
    tempo_filter(filt, sizeof(filt), tempo);

    if (spec->has_in && spec->has_out) {
        float duration = spec->out_sec - spec->in_sec;
        if (duration < 0) duration = 0.1f;
        snprintf(cmd, sizeof(cmd), "ffmpeg -v quiet -ss %.3f -t %.3f -i \"%s\" -af \"%s\" -f s16le -acodec pcm_s16le -ar %d -ac %d -", 
                 spec->in_sec, duration, spec->filepath, filt, TARGET_SAMPLE_RATE, TARGET_CHANNELS);
    } else if (spec->has_in) {
        snprintf(cmd, sizeof(cmd), "ffmpeg -v quiet -ss %.3f -i \"%s\" -af \"%s\" -f s16le -acodec pcm_s16le -ar %d -ac %d -", 
                 spec->in_sec, spec->filepath, filt, TARGET_SAMPLE_RATE, TARGET_CHANNELS);
    } else {
        snprintf(cmd, sizeof(cmd), "ffmpeg -v quiet -i \"%s\" -af \"%s\" -f s16le -acodec pcm_s16le -ar %d -ac %d -", 
                 spec->filepath, filt, TARGET_SAMPLE_RATE, TARGET_CHANNELS);
    }

    FILE *pipe = popen(cmd, "r");
    if (!pipe) {
        fprintf(stderr, "Error opening pipe for %s\n", spec->filepath);
        return NULL;
    }

    size_t capacity = 4096 * 1024;
    size_t size = 0;
    int16_t *buffer = malloc(capacity);
    if (!buffer) {
        pclose(pipe);
        return NULL;
    }

    while (1) {
        if (size + 4096 > capacity) {
            capacity *= 2;
            int16_t *new_buf = realloc(buffer, capacity);
            if (!new_buf) {
                free(buffer);
                pclose(pipe);
                return NULL;
            }
            buffer = new_buf;
        }
        size_t bytes_read = fread((uint8_t*)buffer + size, 1, 4096, pipe);
        if (bytes_read == 0) break;
        size += bytes_read;
    }

    pclose(pipe);
    *out_num_samples = size / sizeof(int16_t);
    return buffer;
}

int main(int argc, char *argv[]) {
    if (argc >= 2 && strcmp(argv[1], "analyze") == 0) {
        if (argc < 3) {
            fprintf(stderr, "Usage: %s analyze <file>...\n", argv[0]);
            return 1;
        }
        for (int i = 2; i < argc; i++) {
            float bpm = 0.0f;
            char key[32] = "?";
            analyze_track(argv[i], &bpm, key, sizeof(key));
            printf("%-64s %6.1f BPM  %s\n", argv[i], bpm, key);
        }
        return 0;
    }

    if (argc < 2) {
        fprintf(stderr, "Usage: %s \"<edl_string>\" [output.wav] [--bpm [<bpm>|auto]] [--snap]\n", argv[0]);
        return 1;
    }

    char edl_str[2048];
    strncpy(edl_str, argv[1], sizeof(edl_str));
    const char *out_file = NULL;
    int auto_name = 1;
    if (argc >= 3 && argv[2][0] != '-') {
        out_file = argv[2];
        auto_name = 0;
    }

    int bpm_mode = 0;
    int fixed = 0;
    float fixed_bpm = 0.0f;
    int snap = 0;
    for (int i = auto_name ? 2 : 3; i < argc; i++) {
        if (strcmp(argv[i], "--bpm") == 0) {
            bpm_mode = 1;
            if (i + 1 < argc && argv[i + 1][0] && isdigit((unsigned char)argv[i + 1][0])) {
                fixed_bpm = atof(argv[++i]);
                fixed = fixed_bpm > 0;
            }
        } else if (strncmp(argv[i], "--bpm=", 6) == 0) {
            bpm_mode = 1;
            fixed_bpm = atof(argv[i] + 6);
            fixed = fixed_bpm > 0;
        } else if (strcmp(argv[i], "--snap") == 0) {
            snap = 1;
        }
    }

    TrackSpec tracks[MAX_TRACKS];
    int track_count = 0;

    char *token = strtok(edl_str, ",");
    while (token != NULL && track_count < MAX_TRACKS) {
        parse_track_spec(token, &tracks[track_count]);
        track_count++;
        token = strtok(NULL, ",");
    }

    if (track_count == 0) {
        fprintf(stderr, "No valid tracks specified in EDL string.\n");
        return 1;
    }

    float track_bpm[MAX_TRACKS] = {0};
    char track_key[MAX_TRACKS][32] = {{0}};
    float target = 0.0f;

    if (bpm_mode) {
        float valid[MAX_TRACKS];
        int nvalid = 0;
        for (int i = 0; i < track_count; i++) {
            analyze_track(tracks[i].filepath, &track_bpm[i], track_key[i], sizeof(track_key[i]));
            if (track_bpm[i] > 0 && nvalid < MAX_TRACKS) valid[nvalid++] = track_bpm[i];
        }
        if (fixed) {
            target = fixed_bpm;
        } else if (nvalid > 0) {
            target = median_bpm(valid, nvalid);
        }
        if (target > 0) {
            printf("Target BPM: %.1f (%s)\n", target, fixed ? "fixed" : "auto median");
            if (snap) printf("Snapping in/out/at times to the beat grid.\n");
        } else {
            fprintf(stderr, "Warning: no BPM detected; mixing without tempo matching.\n");
        }
    }

    int16_t *track_buffers[MAX_TRACKS];
    uint32_t track_samples[MAX_TRACKS];
    uint32_t max_total_samples = 0;

    for (int i = 0; i < track_count; i++) {
        float tempo = 1.0f;
        if (bpm_mode && target > 0 && track_bpm[i] > 0) {
            tempo = target / track_bpm[i];
            if (snap) {
                float sbpm = track_bpm[i];
                if (tracks[i].has_in) tracks[i].in_sec = snap_beat(tracks[i].in_sec, sbpm);
                if (tracks[i].has_out) tracks[i].out_sec = snap_beat(tracks[i].out_sec, sbpm);
                if (tracks[i].has_at) tracks[i].at_sec = snap_beat(tracks[i].at_sec, target);
            }
        }
        if (bpm_mode && track_bpm[i] > 0) {
            if (tempo != 1.0f)
                printf("Processing [%d/%d]: %s (%.1f BPM, %s, tempo x%.3f)\n", i + 1,
                       track_count, tracks[i].filepath, track_bpm[i], track_key[i], tempo);
            else
                printf("Processing [%d/%d]: %s (%.1f BPM, %s)\n", i + 1,
                       track_count, tracks[i].filepath, track_bpm[i], track_key[i]);
        } else if (bpm_mode && track_key[i][0] && track_key[i][0] != '?') {
            printf("Processing [%d/%d]: %s (no beat grid, %s)\n", i + 1,
                   track_count, tracks[i].filepath, track_key[i]);
        } else {
            printf("Processing [%d/%d]: %s\n", i + 1, track_count, tracks[i].filepath);
        }
        track_buffers[i] = load_audio_slice(&tracks[i], &track_samples[i], tempo);
        if (!track_buffers[i]) {
            fprintf(stderr, "Failed to load/slice track: %s\n", tracks[i].filepath);
            for (int j = 0; j < i; j++) free(track_buffers[j]);
            return 1;
        }

        uint32_t offset_samples = tracks[i].has_at ? (uint32_t)(tracks[i].at_sec * TARGET_SAMPLE_RATE * TARGET_CHANNELS) : 0;
        uint32_t total_end = offset_samples + track_samples[i];
        if (total_end > max_total_samples) {
            max_total_samples = total_end;
        }
    }

    float *out_buf = calloc(max_total_samples, sizeof(float));
    if (!out_buf) {
        fprintf(stderr, "Memory allocation failed for output timeline.\n");
        for (int i = 0; i < track_count; i++) free(track_buffers[i]);
        return 1;
    }

    uint32_t fade_in_samples = (uint32_t)(TARGET_SAMPLE_RATE * TARGET_CHANNELS * FADE_IN_SECONDS);
    uint32_t fade_out_samples = (uint32_t)(TARGET_SAMPLE_RATE * TARGET_CHANNELS * FADE_OUT_SECONDS);

    for (int i = 0; i < track_count; i++) {
        uint32_t offset_samples = tracks[i].has_at ? (uint32_t)(tracks[i].at_sec * TARGET_SAMPLE_RATE * TARGET_CHANNELS) : 0;
        uint32_t num_samps = track_samples[i];
        int16_t *src = track_buffers[i];
        float vol = tracks[i].vol;

        uint32_t fin = fade_in_samples;
        uint32_t fout = fade_out_samples;
        if (fin > num_samps / 2) fin = num_samps / 2;
        if (fout > num_samps / 2) fout = num_samps / 2;

        for (uint32_t j = 0; j < num_samps; j++) {
            uint32_t timeline_idx = offset_samples + j;
            if (timeline_idx >= max_total_samples) break;

            float gain = 1.0f;
            if (j < fin) {
                // Studio-grade equal-power sine-law fade-in
                float progress = (float)j / (float)fin;
                gain = sinf(progress * (M_PI / 2.0f));
            } else if (j > num_samps - fout) {
                // Studio-grade equal-power sine-law fade-out
                float progress = (float)(num_samps - j) / (float)fout;
                gain = sinf(progress * (M_PI / 2.0f));
            }

            out_buf[timeline_idx] += (float)src[j] * gain * vol;
        }
    }

    // Fixed -3 dB headroom (0.7071x)
    const float scale = 0.7071f;

    char auto_out[64];
    if (auto_name) {
        int mins = (int)lroundf((float)max_total_samples / (TARGET_SAMPLE_RATE * TARGET_CHANNELS) / 60.0f);
        snprintf(auto_out, sizeof(auto_out), "tj_take_%03d_%dmins_mix.wav", next_take(), mins);
        out_file = auto_out;
    }

    if (write_wav(out_file, out_buf, max_total_samples, scale)) {
        char edl_path[1024];
        snprintf(edl_path, sizeof edl_path, "%s", out_file);
        size_t len = strlen(edl_path);
        if (len > 4 && strcmp(edl_path + len - 4, ".wav") == 0)
            snprintf(edl_path + len - 4, sizeof edl_path - (len - 4), ".edl");
        else
            snprintf(edl_path + len, sizeof edl_path - len, ".edl");
        FILE *fp = fopen(edl_path, "w");
        if (fp) {
            fprintf(fp, "%s\n", edl_str);
            fclose(fp);
        }
        printf("Successfully rendered EDL -> %s (Length: %.2f seconds, EDL: %s)\n", 
               out_file, (float)max_total_samples / (TARGET_SAMPLE_RATE * TARGET_CHANNELS), edl_path);
    } else {
        fprintf(stderr, "Failed to write output WAV file.\n");
    }

    for (int i = 0; i < track_count; i++) {
        free(track_buffers[i]);
    }
    free(out_buf);
    return 0;
}
