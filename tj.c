#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>
#include <glob.h>
#include <strings.h>
#include "sc_render.h"

#define TARGET_SAMPLE_RATE 48000
#define TARGET_CHANNELS 2
#define MAX_TRACKS 128
#define FADE_IN_SECONDS 1.2f
#define FADE_OUT_SECONDS 15.0f
#define MAX_ARC 64
typedef struct { float t; float g; } ArcPoint;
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
    float fin_sec;
    float fout_sec;
    int has_fin;
    int has_fout;
} TrackSpec;

// Texture descriptor: how rhythmic / steady / bright a source is.
// rhythm < 0 means "unknown" (analysis failed / tools missing).
typedef struct {
    float density;   // onsets per second (aubioonset)
    float pulse;     // 0..1 transient periodicity (envelope autocorrelation)
    float steady;    // coefficient of variation of frame RMS (low = steady bed)
    float zcr;       // mean zero-crossing rate (brightness / spectral tilt)
    float rhythm;    // composite 0..1 rhythmicity score, or -1 if unknown
} Texture;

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

// Analysis windows are capped so long recordings analyze quickly. For
// sources longer than two windows, a start window and a middle window are
// analyzed and the more rhythmic one wins (see analyze_track).
#define ANALYSIS_WINDOW 60

// Decode a window of a file to a temp mono 44.1k WAV for analysis.
// start_sec = 0 decodes from the beginning; >0 seeks into the file.
static int decode_analysis_window(const char *file, char *wav, size_t n, double start_sec) {
    snprintf(wav, n, "/tmp/tj_analyze_%d.wav", (int)getpid());
    char cmd[4096];
    if (start_sec > 0)
        snprintf(cmd, sizeof(cmd), "ffmpeg -v quiet -y -ss %.3f -i \"%s\" -map 0:a:0 -ac 1 -ar 44100 -t %d -f wav \"%s\"",
                 start_sec, file, ANALYSIS_WINDOW, wav);
    else
        snprintf(cmd, sizeof(cmd), "ffmpeg -v quiet -y -i \"%s\" -map 0:a:0 -ac 1 -ar 44100 -t %d -f wav \"%s\"",
                 file, ANALYSIS_WINDOW, wav);
    return system(cmd) == 0 ? 0 : -1;
}

// Total duration of a source in seconds via ffprobe, or -1 if unknown.
static double source_duration_sec(const char *file) {
    char cmd[4096];
    char out[256] = "";
    snprintf(cmd, sizeof(cmd), "ffprobe -v error -show_entries format=duration -of default=nk=1:nw=1 \"%s\" 2>/dev/null", file);
    if (run_capture(cmd, out, sizeof(out)) != 0) return -1.0;
    double d = atof(out);
    return d > 0 ? d : -1.0;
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

static float clampf(float x, float lo, float hi) {
    return x < lo ? lo : (x > hi ? hi : x);
}

// Camelot key string like "8A" -> pitch class 0..11 (C=0), or -1 if unparsable.
// Minor (A) series: 1A=B, 2A=F#, ... ; Major (B) series: 1B=C, 2B=G, ...
static int camelot_pitch(const char *key) {
    if (!key || !key[0] || key[0] == '?') return -1;
    int n = atoi(key);
    if (n < 1 || n > 12) return -1;
    int major = strchr(key, 'B') != NULL;
    if (!major && !strchr(key, 'A')) return -1;
    int p = major ? (n - 1) * 7 : 11 - (n - 1) * 5;
    return ((p % 12) + 12) % 12;
}

static int camelot_dist(const char *a, const char *b) {
    int pa = camelot_pitch(a), pb = camelot_pitch(b);
    if (pa < 0 || pb < 0) return -1;
    int d = ((pa - pb) % 12 + 12) % 12;
    if (d > 6) d = 12 - d;
    return d;
}

static const char *texture_label(float rhythm) {
    if (rhythm < 0) return "n/a";
    if (rhythm < 0.30f) return "ambient";
    if (rhythm < 0.55f) return "motion";
    return "pulse";
}

static float texture_score(const Texture *t) {
    float density_n = clampf(log1pf(t->density) / log1pf(8.0f), 0.0f, 1.0f);
    float steady_n  = clampf(t->steady / 2.0f, 0.0f, 1.0f);
    return 0.55f * density_n + 0.30f * clampf(t->pulse, 0.0f, 1.0f) + 0.15f * steady_n;
}

static int read_cached_tex(const char *file, Texture *t) {
    char path[1024];
    cache_path(file, "tex", path, sizeof(path));
    FILE *fp = fopen(path, "r");
    if (!fp) return 0;
    char ver[8];
    int ok = fscanf(fp, "%7s %f %f %f %f", ver, &t->density, &t->pulse, &t->steady, &t->zcr) == 5
        && strcmp(ver, "tex2") == 0;
    fclose(fp);
    if (ok) t->rhythm = texture_score(t);
    return ok;
}

static void write_cached_tex(const char *file, const Texture *t) {
    char path[1024];
    cache_path(file, "tex", path, sizeof(path));
    FILE *fp = fopen(path, "w");
    if (!fp) return;
    fprintf(fp, "tex2 %.4f %.4f %.4f %.4f\n", t->density, t->pulse, t->steady, t->zcr);
    fclose(fp);
}

// Locate the PCM data chunk in a RIFF/WAVE file (ffmpeg may write
// LIST/INFO chunks before "data"). Returns 0 on success.
static int wav_data_info(FILE *fp, uint32_t *rate, uint16_t *block_align,
                         long *data_pos, uint32_t *data_size) {
    char id[4];
    if (fread(id, 1, 4, fp) != 4 || memcmp(id, "RIFF", 4) != 0) return -1;
    if (fseek(fp, 4, SEEK_CUR) != 0) return -1;
    if (fread(id, 1, 4, fp) != 4 || memcmp(id, "WAVE", 4) != 0) return -1;
    for (;;) {
        uint32_t sz;
        if (fread(id, 1, 4, fp) != 4) break;
        if (fread(&sz, 4, 1, fp) != 1) break;
        long chunk_start = ftell(fp);
        if (memcmp(id, "fmt ", 4) == 0) {
            uint16_t fmt, ch;
            if (fread(&fmt, 2, 1, fp) != 1 || fread(&ch, 2, 1, fp) != 1) break;
            if (fread(rate, 4, 1, fp) != 1) break;
            uint32_t byterate;
            if (fread(&byterate, 4, 1, fp) != 1) break;
            if (fread(block_align, 2, 1, fp) != 1) break;
        } else if (memcmp(id, "data", 4) == 0) {
            *data_pos = chunk_start;
            *data_size = sz;
            return 0;
        }
        if (fseek(fp, chunk_start + (long)sz + (long)(sz & 1), SEEK_SET) != 0) break;
    }
    return -1;
}

// Analyze rhythmic texture from a decoded mono 44.1k int16 WAV:
// onset density (aubioonset) + a single streaming pass for envelope stats.
static int detect_texture(const char *wav, Texture *tex) {
    memset(tex, 0, sizeof(*tex));
    tex->rhythm = -1.0f;

    char cmd[4096];
    char out[262144] = "";
    snprintf(cmd, sizeof(cmd), "aubioonset \"%s\" 2>/dev/null", wav);
    int have_onsets = run_capture(cmd, out, sizeof(out)) == 0 && out[0] != '\0';

    FILE *fp = fopen(wav, "rb");
    if (!fp) return 0;

    uint32_t rate = 0;
    uint16_t block_align = 0;
    long data_pos = -1;
    uint32_t data_size = 0;
    if (wav_data_info(fp, &rate, &block_align, &data_pos, &data_size) != 0) {
        fclose(fp);
        return 0;
    }
    if (rate == 0 || block_align == 0) { fclose(fp); return 0; }

    if (have_onsets) {
        int n = 0;
        char *p = out;
        while (*p) {
            while (*p && isspace((unsigned char)*p)) p++;
            if (!*p) break;
            n++;
            while (*p && !isspace((unsigned char)*p)) p++;
        }
        float dur = (float)data_size / (float)block_align / (float)rate;
        if (dur > 0) tex->density = (float)n / dur;
    }

    if (fseek(fp, data_pos, SEEK_SET) != 0) { fclose(fp); return 0; }
    int16_t *s = malloc(data_size);
    if (!s) { fclose(fp); return 0; }
    size_t got = fread(s, 1, data_size, fp);
    fclose(fp);
    size_t nsamp = got / sizeof(int16_t);
    if (nsamp < 1024) { free(s); return 0; }

    const int FRAME = 1024, HOP = 512;
    int nframes = (int)((nsamp - FRAME) / HOP) + 1;
    float *E = malloc((size_t)nframes * sizeof(float));
    float *Z = malloc((size_t)nframes * sizeof(float));
    float *S = malloc((size_t)nframes * sizeof(float));
    if (!E || !Z || !S) {
        free(E); free(Z); free(S); free(s);
        return 0;
    }

    double esum = 0.0;
    for (int i = 0; i < nframes; i++) {
        size_t off = (size_t)i * HOP;
        double e = 0.0;
        long zc = 0;
        int prev = 0;
        for (int j = 0; j < FRAME; j++) {
            int v = s[off + j];
            e += (double)v * v;
            if (j > 0 && ((prev < 0) != (v < 0))) zc++;
            prev = v;
        }
        float rms = (float)sqrt(e / FRAME);
        E[i] = rms;
        Z[i] = (float)zc / (float)FRAME;
        esum += E[i];
    }
    free(s);

    double mean = esum / nframes;
    double var = 0.0;
    for (int i = 0; i < nframes; i++) var += ((double)E[i] - mean) * ((double)E[i] - mean);
    var /= nframes;
    tex->steady = mean > 0 ? (float)(sqrt(var) / mean) : 0.0f;

    double zsum = 0.0;
    for (int i = 0; i < nframes; i++) zsum += Z[i];
    tex->zcr = (float)(zsum / nframes);
    free(Z);

    // flux = rectified rise in frame energy
    for (int i = 0; i < nframes; i++)
        S[i] = i > 0 ? fmaxf(0.0f, E[i] - E[i - 1]) : E[0];
    float smax = 0.0f;
    for (int i = 0; i < nframes; i++) if (S[i] > smax) smax = S[i];
    if (smax > 0) for (int i = 0; i < nframes; i++) S[i] /= smax;
    free(E);

    // autocorrelate the flux envelope over periods of 0.2s..2.0s
    double smean = 0.0;
    for (int i = 0; i < nframes; i++) smean += S[i];
    smean /= nframes;
    double svar = 0.0;
    for (int i = 0; i < nframes; i++) svar += ((double)S[i] - smean) * ((double)S[i] - smean);
    svar /= nframes;

    float dt = (float)HOP / (float)rate;
    int lag0 = (int)(0.2f / dt + 0.5f); if (lag0 < 1) lag0 = 1;
    int lag1 = (int)(2.0f / dt + 0.5f); if (lag1 >= nframes) lag1 = nframes - 1;
    float best = 0.0f;
    if (svar > 1e-12 && lag1 > lag0) {
        for (int lag = lag0; lag <= lag1; lag++) {
            double acc = 0.0;
            for (int i = 0; i < nframes - lag; i++)
                acc += ((double)S[i] - smean) * ((double)S[i + lag] - smean);
            double ac = acc / (svar * (double)(nframes - lag));
            if (ac > best) best = (float)ac;
        }
    }
    free(S);
    tex->pulse = best;
    tex->rhythm = texture_score(tex);
    return 1;
}

// Hard brickwall: clip any sample beyond ±limit (peak ceiling, e.g. 0.7071
// for -3 dBFS). ffmpeg's alimiter is unreliable as a hard limit, so we
// guarantee the ceiling ourselves on the finished master.
static void brickwall_limit(const char *path, float limit) {
    FILE *fp = fopen(path, "r+b");
    if (!fp) return;
    uint32_t rate;
    uint16_t block_align;
    long data_pos;
    uint32_t data_size;
    if (wav_data_info(fp, &rate, &block_align, &data_pos, &data_size) != 0) {
        fclose(fp);
        return;
    }
    if (fseek(fp, data_pos, SEEK_SET) != 0) { fclose(fp); return; }
    int16_t *s = malloc(data_size);
    if (!s) { fclose(fp); return; }
    size_t got = fread(s, 1, data_size, fp);
    size_t ns = got / sizeof(int16_t);
    int16_t lim = (int16_t)(limit * 32767.0f);
    int clipped = 0;
    for (size_t i = 0; i < ns; i++) {
        if (s[i] > lim) { s[i] = lim; clipped++; }
        else if (s[i] < -lim) { s[i] = (int16_t)(-lim); clipped++; }
    }
    if (clipped && fseek(fp, data_pos, SEEK_SET) == 0)
        fwrite(s, 1, got, fp);
    free(s);
    fclose(fp);
    if (clipped)
        fprintf(stderr, "  peak-limited %d samples to %.1f dBFS\n",
                clipped, 20.0f * log10f(limit));
}

// Analyze one track (BPM + key + texture), caching results in ~/.cache/tj
static int analyze_track(const char *file, float *bpm, char *key, size_t keylen, Texture *tex) {
    int have_bpm = read_cached_float(file, "bpm", bpm);
    int have_key = read_cached_str(file, "key", key, keylen);
    int have_tex = read_cached_tex(file, tex);
    if (have_bpm && have_key && have_tex) return 1;

    char wav[512];
    if (decode_analysis_window(file, wav, sizeof(wav), 0.0) != 0) return 0;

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
    if (!have_tex) {
        Texture t;
        if (detect_texture(wav, &t)) {
            // Long sources: also sample a middle window and keep the more
            // rhythmic one, so a quiet intro/outro can't hide a pulsing body.
            double dur = source_duration_sec(file);
            if (dur > 2.0 * ANALYSIS_WINDOW) {
                double mid = (dur - ANALYSIS_WINDOW) / 2.0;
                if (decode_analysis_window(file, wav, sizeof(wav), mid) == 0) {
                    Texture tmid;
                    if (detect_texture(wav, &tmid) && tmid.density > t.density) t = tmid;
                }
            }
            *tex = t;
            write_cached_tex(file, &t);
            have_tex = 1;
        }
    }

    unlink(wav);
    return have_bpm || have_key || have_tex;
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
        
        if (strncmp(p, "fin", 3) == 0 && (isdigit(p[3]) || p[3] == '.')) {
            spec->fin_sec = atof(p + 3);
            spec->has_fin = 1;
            while (*p && !isspace(*p)) p++;
        } else if (strncmp(p, "fout", 4) == 0 && (isdigit(p[4]) || p[4] == '.')) {
            spec->fout_sec = atof(p + 4);
            spec->has_fout = 1;
            while (*p && !isspace(*p)) p++;
        } else if (strncmp(p, "in", 2) == 0 && (isdigit(p[2]) || p[2] == '.')) {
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
// and pitch-shifted (key-lock). pitch is a frequency factor: 2^(semitones/12).
int16_t* load_audio_slice(TrackSpec *spec, uint32_t *out_num_samples, float tempo, float pitch) {
    char cmd[2048];
    char filt[512];
    char tempo_filt[128];
    if (tempo <= 0.0f) tempo = 1.0f;
    if (pitch <= 0.0f) pitch = 1.0f;
    tempo_filter(tempo_filt, sizeof(tempo_filt), tempo / pitch);
    if (pitch != 1.0f) {
        // Pitch shift without changing duration: retag the rate, resample back,
        // then the atempo chain carries the net time-stretch factor.
        snprintf(filt, sizeof(filt), "aresample=48000,asetrate=48000*%.6g,aresample=48000,%s",
                 pitch, tempo_filt);
    } else {
        snprintf(filt, sizeof(filt), "%s", tempo_filt);
    }

    if (spec->has_in && spec->has_out) {
        float duration = spec->out_sec - spec->in_sec;
        if (duration < 0) duration = 0.1f;
        snprintf(cmd, sizeof(cmd), "ffmpeg -v quiet -ss %.3f -t %.3f -i \"%s\" -map 0:a:0 -af \"%s\" -f s16le -acodec pcm_s16le -ar %d -ac %d -", 
                 spec->in_sec, duration, spec->filepath, filt, TARGET_SAMPLE_RATE, TARGET_CHANNELS);
    } else if (spec->has_in) {
        snprintf(cmd, sizeof(cmd), "ffmpeg -v quiet -ss %.3f -i \"%s\" -map 0:a:0 -af \"%s\" -f s16le -acodec pcm_s16le -ar %d -ac %d -", 
                 spec->in_sec, spec->filepath, filt, TARGET_SAMPLE_RATE, TARGET_CHANNELS);
    } else {
        snprintf(cmd, sizeof(cmd), "ffmpeg -v quiet -i \"%s\" -map 0:a:0 -af \"%s\" -f s16le -acodec pcm_s16le -ar %d -ac %d -", 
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

// Parse a dynamics arc: "t1:g1,t2:g2,..." (seconds -> linear gain)
static int parse_arc(const char *s, ArcPoint *arc, int maxn) {
    int n = 0;
    char buf[1024];
    strncpy(buf, s, sizeof(buf));
    char *tok = strtok(buf, ",");
    while (tok && n < maxn) {
        char *colon = strchr(tok, ':');
        if (colon) {
            *colon = '\0';
            arc[n].t = atof(tok);
            arc[n].g = atof(colon + 1);
            if (arc[n].t >= 0) n++;
        }
        tok = strtok(NULL, ",");
    }
    return n;
}

static float track_raw_duration(const TrackSpec *t) {
    if (t->has_in && t->has_out) {
        float d = t->out_sec - t->in_sec;
        return d < 0 ? 0.1f : d;
    }
    double sd = source_duration_sec(t->filepath);
    if (sd <= 0) return -1.0f;
    float d = (float)sd - (t->has_in ? t->in_sec : 0.0f);
    if (t->has_out && t->out_sec < d) d = t->out_sec;
    return d;
}

// Print mixing-diagnostic warnings for overlapping tracks (stderr, non-fatal)
static void warn_clashes(const TrackSpec *tracks, int n,
                         const float *bpm, const char (*key)[32],
                         const Texture *tex, const float *dur, float target,
                         int bpm_mode, int keylock) {
    for (int i = 0; i < n; i++) {
        float tempo_i = (bpm_mode && target > 0 && bpm[i] > 0) ? target / bpm[i] : 1.0f;
        float di = dur[i] < 0 ? -1.0f : dur[i] / tempo_i;
        if (di < 0) continue;
        for (int j = i + 1; j < n; j++) {
            float tempo_j = (bpm_mode && target > 0 && bpm[j] > 0) ? target / bpm[j] : 1.0f;
            float dj = dur[j] < 0 ? -1.0f : dur[j] / tempo_j;
            float ai = tracks[i].has_at ? tracks[i].at_sec : 0.0f;
            float aj = tracks[j].has_at ? tracks[j].at_sec : 0.0f;
            if (!(ai < aj + dj && aj < ai + di)) continue;
            float toverlap = ai > aj ? ai : aj;
            if (!keylock && key[i][0] && key[j][0] && key[i][0] != '?' && key[j][0] != '?') {
                int d = camelot_dist(key[i], key[j]);
                if (d > 1)
                    fprintf(stderr, "warning: tracks %d & %d overlap at t=%.1fs; keys %s vs %s (camelot dist %d)\n",
                            i + 1, j + 1, toverlap, key[i], key[j], d);
            }
            if (!bpm_mode && bpm[i] > 0 && bpm[j] > 0) {
                float r = bpm[i] > bpm[j] ? bpm[i] / bpm[j] : bpm[j] / bpm[i];
                if (r > 1.15f)
                    fprintf(stderr, "warning: tracks %d & %d overlap at t=%.1fs; tempos %.0f vs %.0f (x%.2f) - off-grid risk, try --bpm --snap\n",
                            i + 1, j + 1, toverlap, bpm[i], bpm[j], r);
            }
            if (tex[i].rhythm > 0.55f && tex[j].rhythm > 0.55f)
                fprintf(stderr, "warning: tracks %d & %d overlap at t=%.1fs; both pulsed (rhythmicity %.2f & %.2f) - consider v-6db on one\n",
                        i + 1, j + 1, toverlap, tex[i].rhythm, tex[j].rhythm);
        }
    }
    // Auto-bed: motion/pulse layers with no ambient bed beneath them. The
    // build-up model wants a bed underneath rhythmic layers, so flag any
    // rhythmic track that never overlaps an ambient one.
    for (int i = 0; i < n; i++) {
        float ti = tex[i].rhythm;
        if (ti < 0.30f) continue;   // ambient or unknown: no bed needed
        float tempo_i = (bpm_mode && target > 0 && bpm[i] > 0) ? target / bpm[i] : 1.0f;
        float di = dur[i] < 0 ? -1.0f : dur[i] / tempo_i;
        if (di < 0) continue;
        float ai = tracks[i].has_at ? tracks[i].at_sec : 0.0f;
        int has_bed = 0;
        for (int j = 0; j < n && !has_bed; j++) {
            if (tex[j].rhythm >= 0.0f && tex[j].rhythm < 0.30f) {
                float tempo_j = (bpm_mode && target > 0 && bpm[j] > 0) ? target / bpm[j] : 1.0f;
                float dj = dur[j] < 0 ? -1.0f : dur[j] / tempo_j;
                if (dj < 0) continue;
                float aj = tracks[j].has_at ? tracks[j].at_sec : 0.0f;
                if (ai < aj + dj && aj < ai + di) has_bed = 1;
            }
        }
        if (!has_bed)
            fprintf(stderr, "warning: track %d (%s, rhythmicity %.2f) has no ambient bed under it at t=%.1fs - layer an ambient bed beneath for a build-up\n",
                    i + 1, texture_label(ti), ti, ai);
    }
}

static void tj_sh_quote(char *dst, size_t cap, const char *s) {
    size_t o = 0;
    if (o + 1 < cap) dst[o++] = '\'';
    for (const char *p = s; *p && o + 5 < cap; p++) {
        if (*p == '\'') {
            memcpy(dst + o, "'\\''", 4);
            o += 4;
        } else {
            dst[o++] = *p;
        }
    }
    if (o + 1 < cap) dst[o++] = '\'';
    dst[o] = '\0';
}

static void tj_resolve_abs(const char *cand, char *dst, size_t cap) {
    if (cap == 0) return;
    char resolved[PATH_MAX];
    const char *src = realpath(cand, resolved) ? resolved : cand;
    snprintf(dst, cap, "%.*s", (int)(cap - 1), src);
}

static void tj_resolve_waveform(char *dst, size_t cap) {
    const char *env = getenv("TJ_WAVEFORM");
    if (env && env[0] && access(env, X_OK) == 0) { tj_resolve_abs(env, dst, cap); return; }
    const char *home = getenv("HOME");
    if (home) {
        char cand[PATH_MAX];
        snprintf(cand, sizeof(cand), "%s/bin/waveform", home);
        if (access(cand, X_OK) == 0) { tj_resolve_abs(cand, dst, cap); return; }
        snprintf(cand, sizeof(cand), "%s/src/gram/waveform/waveform", home);
        if (access(cand, X_OK) == 0) { tj_resolve_abs(cand, dst, cap); return; }
    }
    if (access("/mnt/ssd/src/waveform/waveform", X_OK) == 0) {
        tj_resolve_abs("/mnt/ssd/src/waveform/waveform", dst, cap);
        return;
    }
    if (access("../waveform/waveform", X_OK) == 0) { tj_resolve_abs("../waveform/waveform", dst, cap); return; }
    snprintf(dst, cap, "waveform");
}

static void tj_make_waveform_path(const char *audio_path, char *dst, size_t cap) {
    char base[1024];
    snprintf(base, sizeof(base), "%s", audio_path);
    size_t l = strlen(base);
    if (l > 4 && (strcasecmp(base + l - 4, ".wav") == 0 || strcasecmp(base + l - 4, ".mp3") == 0))
        base[l - 4] = '\0';
    else if (l > 5 && strcasecmp(base + l - 5, ".flac") == 0)
        base[l - 5] = '\0';
    l = strlen(base);
    if (l > 7 && strcmp(base + l - 7, "_master") == 0) base[l - 7] = '\0';
    else if (l > 4 && strcmp(base + l - 4, "_mix") == 0) base[l - 4] = '\0';
    snprintf(dst, cap, "%s_waveform.mp4", base);
}

static int tj_render_waveform(const char *audio_in, const char *out_mp4) {
    if (!audio_in || access(audio_in, R_OK) != 0) {
        fprintf(stderr, "tj: waveform render cannot read '%s'\n", audio_in ? audio_in : "(null)");
        return 1;
    }
    char wfbin[1024], qbin[1200], qin[1200], qout[1200];
    tj_resolve_waveform(wfbin, sizeof(wfbin));
    tj_sh_quote(qbin, sizeof(qbin), wfbin);
    tj_sh_quote(qin, sizeof(qin), audio_in);
    tj_sh_quote(qout, sizeof(qout), out_mp4);

    char cmd[6144];
    printf("=== streaming synthetic waveform video (1920x1080@25 pipe -> %s) ===\n", out_mp4);
    fflush(stdout);
    snprintf(cmd, sizeof(cmd),
             "ffmpeg -nostdin -v error -i %s -ar 48000 -ac 2 -f s32le - "
             "| %s --raw2 - "
             "| ffmpeg -v error -y "
             "-f rawvideo -pix_fmt gray -s 1920x2 -r 25 -i - -i %s "
             "-vf 'scale=1920:1080:flags=neighbor,format=yuv420p' "
             "-c:v libx264 -preset ultrafast -crf 24 "
             "-x264-params 'keyint=1:scenecut=0:bframes=0:no-deblock=1:aq-mode=0:no-mbtree=1:rc-lookahead=0' "
             "-c:a aac -b:a 192k -shortest -movflags +faststart %s",
             qin, qbin, qin, qout);
    int rc = system(cmd);
    struct stat st_out;
    if (rc != 0 || stat(out_mp4, &st_out) != 0 || st_out.st_size < 1024) {
        fprintf(stderr, "tj: waveform render failed (check %s)\n", wfbin);
        return 1;
    }
    printf("Waveform video -> %s\n", out_mp4);
    return 0;
}

static double tj_parse_dur(const char *s) {
    if (!s || !*s) return 0.0;
    double total = 0.0;
    const char *p = s;
    int any = 0;
    while (*p) {
        char *end = NULL;
        double v = strtod(p, &end);
        if (end == p) return -1.0;
        any = 1;
        p = end;
        if (*p == 'h' || *p == 'H') { total += v * 3600.0; p++; }
        else if (strncmp(p, "min", 3) == 0) { total += v * 60.0; p += 3; }
        else if (*p == 'm' || *p == 'M') { total += v * 60.0; p++; }
        else if (*p == 's' || *p == 'S') { total += v; p++; }
        else if (*p == '\0') { total += v; }
        else return -1.0;
    }
    return any ? total : -1.0;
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
            Texture tex;
            memset(&tex, 0, sizeof(tex));
            tex.rhythm = -1.0f;
            analyze_track(argv[i], &bpm, key, sizeof(key), &tex);
            printf("%-64s %6.1f BPM  %-4s  d=%.2f/s pulse=%.2f steady=%.2f  %s\n",
                   argv[i], bpm, key, tex.density, tex.pulse, tex.steady,
                   texture_label(tex.rhythm));
        }
        return 0;
    }

    if (argc >= 2 && (strcmp(argv[1], "--waveform-only") == 0 || strcmp(argv[1], "waveform") == 0)) {
        if (argc < 3) {
            fprintf(stderr, "Usage: %s --waveform-only <audio.wav|flac|mp3> [out.mp4]\n", argv[0]);
            return 1;
        }
        char out_mp4[1100];
        if (argc >= 4) snprintf(out_mp4, sizeof(out_mp4), "%s", argv[3]);
        else tj_make_waveform_path(argv[2], out_mp4, sizeof(out_mp4));
        return tj_render_waveform(argv[2], out_mp4);
    }

    if (argc >= 2 && (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0)) {
        fprintf(stderr, "Usage:\n"
                "  %s \"<edl>\" [output.wav] [options]\n"
                "  %s --scsynth [output_prefix|output.wav] [sc options] [-AV]\n"
                "  %s --waveform-only <audio> [out.mp4]\n"
                "  %s analyze <file>...\n\n"
                "EDL mix options:\n"
                "  --bpm [<bpm>|auto]       tempo-match tracks to a target BPM (or median)\n"
                "  --snap                   snap in/out/at to the beat grid\n"
                "  --keylock [<key>]        pitch-shift all tracks to a shared Camelot key\n"
                "  --fade-in <sec>          fade-in duration (default 1.2s, --long 8s)\n"
                "  --fade-out <sec>         fade-out duration (default 15s, --long 24s)\n"
                "  --long                   longer default transitions (8s in / 24s out)\n"
                "  --arc <t:g,...>          master volume automation arc\n"
                "  --master [pop|subtle|space|<graph>]\n"
                "                           mastering pass (space = glue compression + reverb)\n"
                "  -AV, --waveform          add FullHD loudness-modulated waveform video (.mp4)\n"
                "  -A, --audio-only         audio only (disables -AV waveform video)\n\n"
                "SuperCollider NRT options (--scsynth):\n"
                "  --scsynth                synthesize 3-12 layered synths via scsynth -N\n"
                "                           with Glue Compander -> Shared FreeVerb2 master\n"
                "  --sc-style <style>       day | storm | drift | pulse | rupture (default day)\n"
                "  --sc-arc <arc>           arch | surge | plateau | waves | fracture\n"
                "  --sc-len <dur>           duration: 60, 90s, 15m, 60m, 1h (default 600s)\n"
                "  --sc-seed <N>            deterministic RNG seed\n"
                "  --sc-dense <1..6>        layer density bias (3..12 voices, default 3)\n"
                "  --sc-bpm <BPM>           override master BPM\n"
                "  --sc-palette <1..32>     curated sketch count ([0]=leitmotiv)\n"
                "  --sc-dir <DIR>           scsynth.wasm repo path (default ~/src/scsynth.wasm)\n"
                "  --sc-author <A>          all | kof | alex | joach\n"
                "  --sc-files <CSV>         comma-separated predefined synthdef IDs/paths\n"
                "  --sc-list <FILE>         newline-separated predefined synthdef list\n"
                "  -n, --dry-run            write _sc.edl only, no audio render\n",
                argv[0], argv[0], argv[0], argv[0]);
        return 0;
    }

    if (argc < 2) {
        fprintf(stderr, "Usage: %s \"<edl_string>\" [output.wav] [options] | %s --scsynth [options]\n", argv[0], argv[0]);
        return 1;
    }

    /* Detect --scsynth / scsynth standalone synthesis mode anywhere in argv */
    int scsynth_mode = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--scsynth") == 0 || (i == 1 && strcmp(argv[i], "scsynth") == 0) ||
            strcmp(argv[i], "--sc-arc") == 0 || strcmp(argv[i], "--sc-style") == 0 ||
            strcmp(argv[i], "--sc-files") == 0 || strcmp(argv[i], "--sc-list") == 0) {
            scsynth_mode = 1;
            break;
        }
    }

    if (scsynth_mode) {
        const char *sc_style = "day";
        const char *sc_arc = NULL;
        const char *sc_dir = NULL;
        const char *sc_author = "all";
        const char *sc_files = NULL;
        const char *sc_list = NULL;
        const char *out_arg = NULL;
        double sc_len = 600.0;
        double sc_bpm = 0.0;
        int sc_dense = 3;
        int sc_palette = 0;
        int dry_run = 0;
        int do_waveform = 0;
        uint64_t sc_seed = (uint64_t)time(NULL) ^ ((uint64_t)getpid() << 16);

        for (int i = 1; i < argc; i++) {
            const char *a = argv[i];
            if (strcmp(a, "--scsynth") == 0 || (i == 1 && strcmp(a, "scsynth") == 0)) {
                continue;
            } else if (strcmp(a, "--sc-style") == 0 && i + 1 < argc) {
                sc_style = argv[++i];
            } else if (strncmp(a, "--sc-style=", 11) == 0) {
                sc_style = a + 11;
            } else if (strcmp(a, "--sc-arc") == 0 && i + 1 < argc) {
                sc_arc = argv[++i];
            } else if (strncmp(a, "--sc-arc=", 9) == 0) {
                sc_arc = a + 9;
            } else if ((strcmp(a, "--sc-len") == 0 || strcmp(a, "--len") == 0) && i + 1 < argc) {
                double d = tj_parse_dur(argv[++i]);
                if (d > 0.0) sc_len = d;
            } else if (strncmp(a, "--sc-len=", 9) == 0) {
                double d = tj_parse_dur(a + 9);
                if (d > 0.0) sc_len = d;
            } else if ((strcmp(a, "--sc-seed") == 0 || strcmp(a, "--seed") == 0) && i + 1 < argc) {
                sc_seed = strtoull(argv[++i], NULL, 10);
            } else if ((strcmp(a, "--sc-dense") == 0 || strcmp(a, "--dense") == 0) && i + 1 < argc) {
                sc_dense = atoi(argv[++i]);
            } else if ((strcmp(a, "--sc-bpm") == 0 || strcmp(a, "--bpm") == 0) && i + 1 < argc) {
                sc_bpm = atof(argv[++i]);
            } else if (strcmp(a, "--sc-palette") == 0 && i + 1 < argc) {
                sc_palette = atoi(argv[++i]);
            } else if (strcmp(a, "--sc-dir") == 0 && i + 1 < argc) {
                sc_dir = argv[++i];
            } else if (strcmp(a, "--sc-author") == 0 && i + 1 < argc) {
                sc_author = argv[++i];
            } else if (strcmp(a, "--sc-files") == 0 && i + 1 < argc) {
                sc_files = argv[++i];
            } else if (strcmp(a, "--sc-list") == 0 && i + 1 < argc) {
                sc_list = argv[++i];
            } else if (strcmp(a, "-o") == 0 && i + 1 < argc) {
                out_arg = argv[++i];
            } else if (strcmp(a, "-n") == 0 || strcmp(a, "--dry-run") == 0) {
                dry_run = 1;
            } else if (strcmp(a, "-AV") == 0 || strcmp(a, "--waveform") == 0) {
                do_waveform = 1;
            } else if (strcmp(a, "-A") == 0 || strcmp(a, "--audio-only") == 0) {
                do_waveform = 0;
            } else if (a[0] != '-' && !out_arg) {
                out_arg = a;
            }
        }

        char prefix[600];
        if (out_arg && out_arg[0]) {
            snprintf(prefix, sizeof(prefix), "%s", out_arg);
            size_t l = strlen(prefix);
            if (l > 4 && strcasecmp(prefix + l - 4, ".wav") == 0) prefix[l - 4] = '\0';
        } else {
            int mins = (int)lround(sc_len / 60.0);
            if (mins < 1) mins = 1;
            snprintf(prefix, sizeof(prefix), "tj_sc_%03d_%dmins", next_take(), mins);
        }

        if (sc_render_mix(sc_style, sc_seed, sc_len, sc_dense, prefix, dry_run,
                          sc_dir, sc_author, sc_files, sc_list, sc_bpm,
                          sc_arc, sc_palette) != 0) {
            return 1;
        }
        if (!dry_run && do_waveform) {
            char wav_in[700], mp4_out[720];
            snprintf(wav_in, sizeof(wav_in), "%s_mix.wav", prefix);
            snprintf(mp4_out, sizeof(mp4_out), "%s_waveform.mp4", prefix);
            if (tj_render_waveform(wav_in, mp4_out) != 0) return 1;
        }
        return 0;
    }

    char edl_str[16384];
    snprintf(edl_str, sizeof(edl_str), "%s", argv[1]);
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
    int keylock = 0;
    char keylock_target[16] = "";
    float fade_in_default = FADE_IN_SECONDS;
    float fade_out_default = FADE_OUT_SECONDS;
    int fade_in_set = 0, fade_out_set = 0;
    int long_mode = 0;
    int do_waveform = 0;
    ArcPoint arc[MAX_ARC];
    int narc = 0;
    int master_mode = 0;
    char master_graph[4096] = "";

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
        } else if (strcmp(argv[i], "--keylock") == 0) {
            keylock = 1;
            if (i + 1 < argc && argv[i + 1][0]
                && (isalpha((unsigned char)argv[i + 1][0]) || isdigit((unsigned char)argv[i + 1][0]))) {
                strncpy(keylock_target, argv[++i], sizeof(keylock_target) - 1);
            }
        } else if (strncmp(argv[i], "--keylock=", 10) == 0) {
            keylock = 1;
            strncpy(keylock_target, argv[i] + 10, sizeof(keylock_target) - 1);
        } else if (strcmp(argv[i], "--fade-in") == 0 && i + 1 < argc) {
            fade_in_default = atof(argv[++i]);
            fade_in_set = 1;
        } else if (strncmp(argv[i], "--fade-in=", 10) == 0) {
            fade_in_default = atof(argv[i] + 10);
            fade_in_set = 1;
        } else if (strcmp(argv[i], "--fade-out") == 0 && i + 1 < argc) {
            fade_out_default = atof(argv[++i]);
            fade_out_set = 1;
        } else if (strncmp(argv[i], "--fade-out=", 11) == 0) {
            fade_out_default = atof(argv[i] + 11);
            fade_out_set = 1;
        } else if (strcmp(argv[i], "--long") == 0) {
            long_mode = 1;
        } else if (strcmp(argv[i], "-AV") == 0 || strcmp(argv[i], "--waveform") == 0) {
            do_waveform = 1;
        } else if (strcmp(argv[i], "-A") == 0 || strcmp(argv[i], "--audio-only") == 0) {
            do_waveform = 0;
        } else if (strcmp(argv[i], "--arc") == 0 && i + 1 < argc) {
            narc = parse_arc(argv[++i], arc, MAX_ARC);
        } else if (strncmp(argv[i], "--arc=", 6) == 0) {
            narc = parse_arc(argv[i] + 6, arc, MAX_ARC);
        } else if (strcmp(argv[i], "--master") == 0) {
            master_mode = 1;
            snprintf(master_graph, sizeof(master_graph),
                     "acompressor=threshold=-18dB:ratio=3:attack=20:release=250:makeup=1,"
                     "stereotools=base=0.2,alimiter=limit=0.7071");
            if (i + 1 < argc && argv[i + 1][0]) {
                if (strcmp(argv[i + 1], "pop") == 0) {
                    i++;
                } else if (strcmp(argv[i + 1], "subtle") == 0) {
                    i++;
                    snprintf(master_graph, sizeof(master_graph),
                             "acompressor=threshold=-12dB:ratio=2:attack=30:release=300,alimiter=limit=0.7071");
                } else if (strcmp(argv[i + 1], "space") == 0 || strcmp(argv[i + 1], "reverb") == 0) {
                    i++;
                    snprintf(master_graph, sizeof(master_graph),
                             "acompressor=threshold=-16dB:ratio=3.2:attack=18:release=220:makeup=1.4,"
                             "aecho=0.8:0.74:55|83|127:0.28|0.20|0.14,"
                             "stereotools=base=0.18,alimiter=limit=0.85");
                } else if (strchr(argv[i + 1], '=') || strchr(argv[i + 1], ',')) {
                    snprintf(master_graph, sizeof(master_graph), "%s", argv[++i]);
                }
            }
        } else if (strncmp(argv[i], "--master=", 9) == 0) {
            master_mode = 1;
            const char *arg = argv[i] + 9;
            if (strcmp(arg, "pop") == 0) {
                snprintf(master_graph, sizeof(master_graph),
                         "acompressor=threshold=-18dB:ratio=3:attack=20:release=250:makeup=1,"
                         "stereotools=base=0.2,alimiter=limit=0.7071");
            } else if (strcmp(arg, "subtle") == 0) {
                snprintf(master_graph, sizeof(master_graph),
                         "acompressor=threshold=-12dB:ratio=2:attack=30:release=300,alimiter=limit=0.7071");
            } else if (strcmp(arg, "space") == 0 || strcmp(arg, "reverb") == 0) {
                snprintf(master_graph, sizeof(master_graph),
                         "acompressor=threshold=-16dB:ratio=3.2:attack=18:release=220:makeup=1.4,"
                         "aecho=0.8:0.74:55|83|127:0.28|0.20|0.14,"
                         "stereotools=base=0.18,alimiter=limit=0.85");
            } else {
                snprintf(master_graph, sizeof(master_graph), "%s", arg);
            }
        }
    }
    if (long_mode) {
        if (!fade_in_set) fade_in_default = 8.0f;
        if (!fade_out_set) fade_out_default = 24.0f;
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
    Texture track_tex[MAX_TRACKS];
    for (int i = 0; i < MAX_TRACKS; i++) {
        memset(&track_tex[i], 0, sizeof(Texture));
        track_tex[i].rhythm = -1.0f;
    }
    float target = 0.0f;

    // Analyze all tracks (cached) — needed for key-lock, clash warnings, and tempo target
    float track_dur[MAX_TRACKS];
    for (int i = 0; i < track_count; i++) {
        analyze_track(tracks[i].filepath, &track_bpm[i], track_key[i], sizeof(track_key[i]), &track_tex[i]);
        track_dur[i] = track_raw_duration(&tracks[i]);
    }

    if (bpm_mode) {
        float valid[MAX_TRACKS];
        int nvalid = 0;
        for (int i = 0; i < track_count; i++) {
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

    // Key-lock: transpose every track to a shared key (opt-in)
    float pitch[MAX_TRACKS];
    for (int i = 0; i < track_count; i++) pitch[i] = 1.0f;
    char target_key[16] = "";
    if (keylock) {
        if (keylock_target[0] && strcasecmp(keylock_target, "auto") != 0) {
            strncpy(target_key, keylock_target, sizeof(target_key) - 1);
        } else {
            int best = -1, bestc = 0;
            for (int i = 0; i < track_count; i++) {
                if (!track_key[i][0] || track_key[i][0] == '?') continue;
                int c = 0;
                for (int j = 0; j < track_count; j++)
                    if (track_key[j][0] && strcmp(track_key[i], track_key[j]) == 0) c++;
                if (c > bestc) { bestc = c; best = i; }
            }
            if (best >= 0) strncpy(target_key, track_key[best], sizeof(target_key) - 1);
        }
        if (!target_key[0]) {
            fprintf(stderr, "Warning: --keylock requested but no usable keys detected.\n");
        } else {
            int tp = camelot_pitch(target_key);
            if (tp >= 0) {
                printf("Key-lock target: %s\n", target_key);
                for (int i = 0; i < track_count; i++) {
                    int sp = camelot_pitch(track_key[i]);
                    if (sp < 0) continue;
                    if (sp != tp) {
                        int delta = ((tp - sp) % 12 + 12) % 12;
                        if (delta > 6) delta -= 12;
                        pitch[i] = powf(2.0f, (float)delta / 12.0f);
                        printf("  transpose %s: %s -> %s (%+d st)\n", tracks[i].filepath,
                               track_key[i], target_key, delta);
                    }
                }
            }
        }
    }

    warn_clashes(tracks, track_count, track_bpm, track_key, track_tex, track_dur, target, bpm_mode, keylock);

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
        if (pitch[i] != 1.0f)
            printf("  pitch x%.4f (key-lock)\n", pitch[i]);
        track_buffers[i] = load_audio_slice(&tracks[i], &track_samples[i], tempo, pitch[i]);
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

    uint32_t fade_in_samples = (uint32_t)(TARGET_SAMPLE_RATE * TARGET_CHANNELS * fade_in_default);
    uint32_t fade_out_samples = (uint32_t)(TARGET_SAMPLE_RATE * TARGET_CHANNELS * fade_out_default);

    for (int i = 0; i < track_count; i++) {
        uint32_t offset_samples = tracks[i].has_at ? (uint32_t)(tracks[i].at_sec * TARGET_SAMPLE_RATE * TARGET_CHANNELS) : 0;
        uint32_t num_samps = track_samples[i];
        int16_t *src = track_buffers[i];
        float vol = tracks[i].vol;

        uint32_t fin = tracks[i].has_fin
            ? (uint32_t)(tracks[i].fin_sec * TARGET_SAMPLE_RATE * TARGET_CHANNELS)
            : fade_in_samples;
        uint32_t fout = tracks[i].has_fout
            ? (uint32_t)(tracks[i].fout_sec * TARGET_SAMPLE_RATE * TARGET_CHANNELS)
            : fade_out_samples;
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

    // Master dynamics arc: time -> gain automation over the whole timeline
    if (narc > 0) {
        int seg = 0;
        for (uint32_t i = 0; i + 1 < max_total_samples; i += TARGET_CHANNELS) {
            float t = (float)(i / TARGET_CHANNELS) / TARGET_SAMPLE_RATE;
            while (seg + 1 < narc && t > arc[seg + 1].t) seg++;
            float g;
            if (t <= arc[0].t) g = arc[0].g;
            else if (seg + 1 >= narc) g = arc[narc - 1].g;
            else {
                float span = arc[seg + 1].t - arc[seg].t;
                float f = span > 0 ? (t - arc[seg].t) / span : 0.0f;
                g = arc[seg].g + f * (arc[seg + 1].g - arc[seg].g);
            }
            out_buf[i] *= g;
            out_buf[i + 1] *= g;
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

    const char *final_audio = out_file;
    char master_out[1024] = "";
    if (master_mode && master_graph[0]) {
        snprintf(master_out, sizeof(master_out), "%s", out_file);
        size_t l = strlen(master_out);
        if (l > 4 && strcmp(master_out + l - 4, ".wav") == 0)
            snprintf(master_out + l - 4, sizeof(master_out) - (l - 4), "_master.wav");
        else
            snprintf(master_out + l, sizeof(master_out) - l, "_master.wav");
        char cmd[8192];
        snprintf(cmd, sizeof(cmd), "ffmpeg -nostdin -v warning -y -i \"%s\" -af \"%s\" -c:a pcm_s16le \"%s\"",
                 out_file, master_graph, master_out);
        if (system(cmd) == 0) {
            printf("Mastered -> %s\n", master_out);
            brickwall_limit(master_out, 0.7071f);
            final_audio = master_out;
        } else
            fprintf(stderr, "Mastering failed (check the filter graph): %s\n", master_graph);
    }

    int wf_rc = 0;
    if (do_waveform) {
        char wf_out[1100];
        tj_make_waveform_path(final_audio, wf_out, sizeof(wf_out));
        wf_rc = tj_render_waveform(final_audio, wf_out);
    }

    for (int i = 0; i < track_count; i++) {
        free(track_buffers[i]);
    }
    free(out_buf);
    return wf_rc;
}
