#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <ctype.h>

#define TARGET_SAMPLE_RATE 48000
#define TARGET_CHANNELS 2
#define MAX_TRACKS 32

typedef struct {
    char filepath[512];
    float in_sec;
    float out_sec;
    int has_in;
    int has_out;
    float at_sec;
    int has_at;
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

int write_wav(const char *filename, int16_t *data, uint32_t num_samples) {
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
    fwrite(data, sizeof(int16_t), num_samples, fp);
    fclose(fp);
    return 1;
}

// Parse a single EDL token like "in10out50 at2 input.mp3"
void parse_track_spec(const char *str, TrackSpec *spec) {
    memset(spec, 0, sizeof(TrackSpec));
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
        } else {
            // Remaining string is the file path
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

// Load and slice audio on-the-fly via FFmpeg pipe
int16_t* load_audio_slice(TrackSpec *spec, uint32_t *out_num_samples) {
    char cmd[2048];
    
    if (spec->has_in && spec->has_out) {
        float duration = spec->out_sec - spec->in_sec;
        if (duration < 0) duration = 0.1f;
        snprintf(cmd, sizeof(cmd), "ffmpeg -v quiet -ss %.3f -t %.3f -i \"%s\" -f s16le -acodec pcm_s16le -ar %d -ac %d -", 
                 spec->in_sec, duration, spec->filepath, TARGET_SAMPLE_RATE, TARGET_CHANNELS);
    } else if (spec->has_in) {
        snprintf(cmd, sizeof(cmd), "ffmpeg -v quiet -ss %.3f -i \"%s\" -f s16le -acodec pcm_s16le -ar %d -ac %d -", 
                 spec->in_sec, spec->filepath, TARGET_SAMPLE_RATE, TARGET_CHANNELS);
    } else {
        snprintf(cmd, sizeof(cmd), "ffmpeg -v quiet -i \"%s\" -f s16le -acodec pcm_s16le -ar %d -ac %d -", 
                 spec->filepath, TARGET_SAMPLE_RATE, TARGET_CHANNELS);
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
    if (argc < 3) {
        fprintf(stderr, "Usage: %s \"<edl_string>\" <output.wav>\n", argv[0]);
        fprintf(stderr, "Example: %s \"in10out50 input1.mp3, in5out25 at10 input2.flac\" final.wav\n", argv[0]);
        return 1;
    }

    char edl_str[2048];
    strncpy(edl_str, argv[1], sizeof(edl_str));
    const char *out_file = argv[2];

    TrackSpec tracks[MAX_TRACKS];
    int track_count = 0;

    // Split by comma for multi-track mixing overlays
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

    // Load all tracks and determine total timeline length
    int16_t *track_buffers[MAX_TRACKS];
    uint32_t track_samples[MAX_TRACKS];
    uint32_t max_total_samples = 0;

    for (int i = 0; i < track_count; i++) {
        printf("Processing [%d/%d]: %s\n", i + 1, track_count, tracks[i].filepath);
        track_buffers[i] = load_audio_slice(&tracks[i], &track_samples[i]);
        if (!track_buffers[i]) {
            fprintf(stderr, "Failed to load/slice track: %s\n", tracks[i].filepath);
            // Cleanup previous
            for (int j = 0; j < i; j++) free(track_buffers[j]);
            return 1;
        }

        uint32_t offset_samples = tracks[i].has_at ? (uint32_t)(tracks[i].at_sec * TARGET_SAMPLE_RATE * TARGET_CHANNELS) : 0;
        uint32_t total_end = offset_samples + track_samples[i];
        if (total_end > max_total_samples) {
            max_total_samples = total_end;
        }
    }

    // Allocate master timeline buffer
    int16_t *out_buf = calloc(max_total_samples, sizeof(int16_t));
    if (!out_buf) {
        fprintf(stderr, "Memory allocation failed for output timeline.\n");
        for (int i = 0; i < track_count; i++) free(track_buffers[i]);
        return 1;
    }

    // Mix tracks onto the timeline with crossfades/fades
    uint32_t fade_samples = TARGET_SAMPLE_RATE * TARGET_CHANNELS * 0.1f; // 100ms smooth boundary fade

    for (int i = 0; i < track_count; i++) {
        uint32_t offset_samples = tracks[i].has_at ? (uint32_t)(tracks[i].at_sec * TARGET_SAMPLE_RATE * TARGET_CHANNELS) : 0;
        uint32_t num_samps = track_samples[i];
        int16_t *src = track_buffers[i];

        uint32_t local_fade = fade_samples;
        if (local_fade > num_samps / 2) local_fade = num_samps / 4;

        for (uint32_t j = 0; j < num_samps; j++) {
            uint32_t timeline_idx = offset_samples + j;
            if (timeline_idx >= max_total_samples) break;

            float gain = 1.0f;
            if (j < local_fade) {
                gain = (float)j / local_fade; // Fade-in
            } else if (j > num_samps - local_fade) {
                gain = (float)(num_samps - j) / local_fade; // Fade-out
            }

            int16_t sample = (int16_t)(src[j] * gain);

            // Mix with 16-bit clamping to prevent digital clipping
            int32_t mixed = out_buf[timeline_idx] + sample;
            if (mixed > 32767) mixed = 32767;
            if (mixed < -32768) mixed = -32768;

            out_buf[timeline_idx] = (int16_t)mixed;
        }
    }

    // Write final output file
    if (write_wav(out_file, out_buf, max_total_samples)) {
        printf("Successfully rendered EDL -> %s (Length: %.2f seconds)\n", 
               out_file, (float)max_total_samples / (TARGET_SAMPLE_RATE * TARGET_CHANNELS));
    } else {
        fprintf(stderr, "Failed to write output WAV file.\n");
    }

    // Cleanup
    for (int i = 0; i < track_count; i++) {
        free(track_buffers[i]);
    }
    free(out_buf);
    return 0;
}
