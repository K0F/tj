/*
 * sc_render.h — Offline SuperCollider NRT (scsynth -N) multi-layer (3..12 voices)
 * dramaturgical composition engine for michacka using precompiled .scsyndef sketches
 * from ~/src/scsynth.wasm and dual-stage kof_dj_mixer.scsyndef (zero external samples).
 *
 * Features:
 *   - 3..12 simultaneously layered synths routed across 4 stereo stem buses:
 *       Bus A (10): LEAD/LEITMOTIV   (foreground, 0..-2 dB)
 *       Bus B (12): BODY/CORE        (midground, -3..-7 dB)
 *       Bus C (14): BED/UNDERCURRENT (warm foundation, -6..-12 dB)
 *       Bus D (16): GHOST/AIR        (distant whispers & dub halos, -11..-20 dB)
 *   - Per-synth long organic raised-cosine fade-ins/fade-outs + mid-phrase dynamic swells
 *     and cross-act overlapping tails (no hard block seams)
 *   - Curated per-track palette (up to 32 sketches, [0]=leitmotiv)
 *   - 5 dramaturgical arcs: arch, surge, plateau, waves, fracture
 *   - Dual-stage shared Master FX chain at mix output:
 *       Stage 1 (MIXER_NODE -> bus 20): 4x stem filter + stereo dub echo + tape drive + Glue Compander
 *       Stage 2 (MASTER_FX_NODE -> bus 0): Shared Master Reverb (FreeVerb2) + final glue Compander + Limiter
 *     followed by a natural reverb/dub tail into silence.
 */
#ifndef MICHACKA_SC_RENDER_H
#define MICHACKA_SC_RENDER_H

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    char id[128];
    char author[32];
    char def_path[1600];
    float tempo;
    float spread;
    float trim;
} ScSketch;

typedef struct {
    ScSketch *v;
    int n, cap;
} ScCatalog;

static void sc_catalog_free(ScCatalog *c)
{
    free(c->v);
    c->v = NULL;
    c->n = c->cap = 0;
}

static void sc_catalog_push(ScCatalog *c, const ScSketch *s)
{
    if (c->n >= c->cap) {
        c->cap = c->cap ? c->cap * 2 : 64;
        c->v = (ScSketch *)realloc(c->v, (size_t)c->cap * sizeof(ScSketch));
        if (!c->v) { fprintf(stderr, "michacka: OOM in sc_catalog_push\n"); exit(1); }
    }
    c->v[c->n++] = *s;
}

/* ---- Minimal binary OSC encoder for scsynth -N score files ---- */
typedef struct {
    uint8_t *data;
    size_t len, cap;
} OscBuf;

static void osc_init(OscBuf *b) { b->data = NULL; b->len = b->cap = 0; }
static void osc_free(OscBuf *b) { free(b->data); b->data = NULL; b->len = b->cap = 0; }

static void osc_grow(OscBuf *b, size_t need)
{
    if (b->len + need <= b->cap) return;
    size_t ncap = b->cap ? b->cap * 2 : 256;
    while (ncap < b->len + need) ncap *= 2;
    b->data = (uint8_t *)realloc(b->data, ncap);
    if (!b->data) { fprintf(stderr, "michacka: OOM in osc_grow\n"); exit(1); }
    b->cap = ncap;
}

static void osc_put_u32(OscBuf *b, uint32_t v)
{
    osc_grow(b, 4);
    b->data[b->len++] = (uint8_t)((v >> 24) & 0xFF);
    b->data[b->len++] = (uint8_t)((v >> 16) & 0xFF);
    b->data[b->len++] = (uint8_t)((v >>  8) & 0xFF);
    b->data[b->len++] = (uint8_t)(v & 0xFF);
}

static void osc_put_i32(OscBuf *b, int32_t v) { osc_put_u32(b, (uint32_t)v); }

static void osc_put_f32(OscBuf *b, float f)
{
    uint32_t u = 0;
    memcpy(&u, &f, 4);
    osc_put_u32(b, u);
}

static void osc_put_str(OscBuf *b, const char *s)
{
    size_t n = strlen(s) + 1;
    size_t pad = (4 - (n % 4)) % 4;
    osc_grow(b, n + pad);
    memcpy(b->data + b->len, s, n);
    b->len += n;
    for (size_t i = 0; i < pad; i++) b->data[b->len++] = 0;
}

static void osc_put_blob(OscBuf *b, const uint8_t *blob, size_t sz)
{
    size_t pad = (4 - (sz % 4)) % 4;
    osc_put_u32(b, (uint32_t)sz);
    osc_grow(b, sz + pad);
    memcpy(b->data + b->len, blob, sz);
    b->len += sz;
    for (size_t i = 0; i < pad; i++) b->data[b->len++] = 0;
}

typedef struct {
    double time_sec;
    int seq;
    uint8_t *msg;
    size_t msg_len;
} ScEvent;

typedef struct {
    ScEvent *v;
    int n, cap;
} ScScore;

static void sc_score_free(ScScore *sc)
{
    for (int i = 0; i < sc->n; i++) free(sc->v[i].msg);
    free(sc->v);
    sc->v = NULL;
    sc->n = sc->cap = 0;
}

static void sc_score_push(ScScore *sc, double t, const OscBuf *msg)
{
    if (sc->n >= sc->cap) {
        sc->cap = sc->cap ? sc->cap * 2 : 512;
        sc->v = (ScEvent *)realloc(sc->v, (size_t)sc->cap * sizeof(ScEvent));
        if (!sc->v) { fprintf(stderr, "michacka: OOM in sc_score_push\n"); exit(1); }
    }
    ScEvent *e = &sc->v[sc->n];
    e->time_sec = t < 0.0 ? 0.0 : t;
    e->seq = sc->n;
    e->msg = (uint8_t *)malloc(msg->len);
    if (!e->msg) { fprintf(stderr, "michacka: OOM in sc_score_push msg\n"); exit(1); }
    memcpy(e->msg, msg->data, msg->len);
    e->msg_len = msg->len;
    sc->n++;
}

static int cmp_sc_event(const void *a, const void *b)
{
    const ScEvent *ea = (const ScEvent *)a;
    const ScEvent *eb = (const ScEvent *)b;
    if (ea->time_sec < eb->time_sec) return -1;
    if (ea->time_sec > eb->time_sec) return  1;
    return (ea->seq > eb->seq) - (ea->seq < eb->seq);
}

static int sc_score_write_file(ScScore *sc, const char *path)
{
    qsort(sc->v, (size_t)sc->n, sizeof(ScEvent), cmp_sc_event);
    FILE *fp = fopen(path, "wb");
    if (!fp) return -1;

    int i = 0;
    while (i < sc->n) {
        double t = sc->v[i].time_sec;
        int j = i + 1;
        while (j < sc->n && fabs(sc->v[j].time_sec - t) < 1e-6) j++;

        OscBuf bundle;
        osc_init(&bundle);
        osc_grow(&bundle, 16);
        memcpy(bundle.data, "#bundle\0", 8);
        bundle.len = 8;
        uint32_t sec = (uint32_t)t;
        uint32_t frac = (uint32_t)((t - (double)sec) * 4294967296.0);
        osc_put_u32(&bundle, sec);
        osc_put_u32(&bundle, frac);

        for (int k = i; k < j; k++) {
            osc_put_u32(&bundle, (uint32_t)sc->v[k].msg_len);
            osc_grow(&bundle, sc->v[k].msg_len);
            memcpy(bundle.data + bundle.len, sc->v[k].msg, sc->v[k].msg_len);
            bundle.len += sc->v[k].msg_len;
        }

        uint8_t sz_be[4];
        uint32_t blen = (uint32_t)bundle.len;
        sz_be[0] = (uint8_t)((blen >> 24) & 0xFF);
        sz_be[1] = (uint8_t)((blen >> 16) & 0xFF);
        sz_be[2] = (uint8_t)((blen >>  8) & 0xFF);
        sz_be[3] = (uint8_t)(blen & 0xFF);

        int ok = (fwrite(sz_be, 1, 4, fp) == 4 &&
                  fwrite(bundle.data, 1, bundle.len, fp) == bundle.len);
        osc_free(&bundle);
        if (!ok) { fclose(fp); return -1; }
        i = j;
    }

    fclose(fp);
    return 0;
}

/* ---- OSC message builders ---- */
static void sc_emit_g_new(ScScore *sc, double t, int32_t gid, int32_t add_act, int32_t target)
{
    OscBuf m; osc_init(&m);
    osc_put_str(&m, "/g_new");
    osc_put_str(&m, ",iii");
    osc_put_i32(&m, gid);
    osc_put_i32(&m, add_act);
    osc_put_i32(&m, target);
    sc_score_push(sc, t, &m);
    osc_free(&m);
}

static int sc_emit_d_recv_file(ScScore *sc, double t, const char *def_path)
{
    FILE *fp = fopen(def_path, "rb");
    if (!fp) return -1;
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (sz <= 0 || sz > 8 * 1024 * 1024) { fclose(fp); return -1; }
    uint8_t *buf = (uint8_t *)malloc((size_t)sz);
    if (!buf) { fclose(fp); return -1; }
    if (fread(buf, 1, (size_t)sz, fp) != (size_t)sz) { free(buf); fclose(fp); return -1; }
    fclose(fp);

    OscBuf m; osc_init(&m);
    osc_put_str(&m, "/d_recv");
    osc_put_str(&m, ",b");
    osc_put_blob(&m, buf, (size_t)sz);
    sc_score_push(sc, t, &m);
    osc_free(&m);
    free(buf);
    return 0;
}

static void sc_emit_n_free(ScScore *sc, double t, int32_t node_id)
{
    OscBuf m; osc_init(&m);
    osc_put_str(&m, "/n_free");
    osc_put_str(&m, ",i");
    osc_put_i32(&m, node_id);
    sc_score_push(sc, t, &m);
    osc_free(&m);
}

static void sc_emit_n_set1f(ScScore *sc, double t, int32_t node_id, const char *param, float val)
{
    OscBuf m; osc_init(&m);
    osc_put_str(&m, "/n_set");
    osc_put_str(&m, ",isf");
    osc_put_i32(&m, node_id);
    osc_put_str(&m, param);
    osc_put_f32(&m, val);
    sc_score_push(sc, t, &m);
    osc_free(&m);
}

static void sc_emit_ramp1f(ScScore *sc, double t0, double t1, int32_t node_id,
                           const char *param, float v0, float v1)
{
    if (t1 <= t0 + 0.01) {
        sc_emit_n_set1f(sc, t0, node_id, param, v1);
        return;
    }
    double dur = t1 - t0;
    int steps = (int)ceil(dur / 0.075); /* ~75ms smooth raised-cosine control rate */
    if (steps < 2) steps = 2;
    if (steps > 160) steps = 160;
    for (int k = 0; k <= steps; k++) {
        double u = (double)k / (double)steps;
        float w = (float)(0.5 - 0.5 * cos(3.141592653589793 * u));
        sc_emit_n_set1f(sc, t0 + u * dur, node_id, param, v0 + (v1 - v0) * w);
    }
}

static void sc_emit_s_new_deck(ScScore *sc, double t, const char *def_name,
                               int32_t node_id, int32_t group_id,
                               int32_t bus, float tempo, float amp, float spread)
{
    OscBuf m; osc_init(&m);
    osc_put_str(&m, "/s_new");
    osc_put_str(&m, ",siiisisfsfsf");
    osc_put_str(&m, def_name);
    osc_put_i32(&m, node_id);
    osc_put_i32(&m, 0);
    osc_put_i32(&m, group_id);
    osc_put_str(&m, "out");    osc_put_i32(&m, bus);
    osc_put_str(&m, "tempo");  osc_put_f32(&m, tempo);
    osc_put_str(&m, "amp");    osc_put_f32(&m, amp);
    osc_put_str(&m, "spread"); osc_put_f32(&m, spread);
    sc_score_push(sc, t, &m);
    osc_free(&m);
}

static void sc_emit_s_new_mixer(ScScore *sc, double t, int32_t node_id, int32_t add_act,
                                int32_t group_id, int32_t out_bus,
                                const int32_t buses[4], const float gains[4],
                                const float flts[4], const float dubs[4],
                                float dub_time, float dub_fb, float rev_mix, float rev_room,
                                float m_flt, float m_drive, float comp_amt, float comp_thresh,
                                float master_gain)
{
    OscBuf m; osc_init(&m);
    osc_put_str(&m, "/s_new");
    osc_put_str(&m,
        ",siii"
        "si" "si" "si" "si" "si"
        "sf" "sf" "sf" "sf"
        "sf" "sf" "sf" "sf"
        "sf" "sf" "sf" "sf"
        "sf" "sf" "sf" "sf"
        "sf" "sf" "sf" "sf" "sf" "sf" "sf" "sf" "sf" "sf"
    );
    osc_put_str(&m, "kof_dj_mixer");
    osc_put_i32(&m, node_id);
    osc_put_i32(&m, add_act);
    osc_put_i32(&m, group_id);

    osc_put_str(&m, "out");  osc_put_i32(&m, out_bus);
    osc_put_str(&m, "bus0"); osc_put_i32(&m, buses[0]);
    osc_put_str(&m, "bus1"); osc_put_i32(&m, buses[1]);
    osc_put_str(&m, "bus2"); osc_put_i32(&m, buses[2]);
    osc_put_str(&m, "bus3"); osc_put_i32(&m, buses[3]);

    osc_put_str(&m, "gain0"); osc_put_f32(&m, gains[0]);
    osc_put_str(&m, "gain1"); osc_put_f32(&m, gains[1]);
    osc_put_str(&m, "gain2"); osc_put_f32(&m, gains[2]);
    osc_put_str(&m, "gain3"); osc_put_f32(&m, gains[3]);

    osc_put_str(&m, "flt0"); osc_put_f32(&m, flts[0]);
    osc_put_str(&m, "flt1"); osc_put_f32(&m, flts[1]);
    osc_put_str(&m, "flt2"); osc_put_f32(&m, flts[2]);
    osc_put_str(&m, "flt3"); osc_put_f32(&m, flts[3]);

    osc_put_str(&m, "dub0"); osc_put_f32(&m, dubs[0]);
    osc_put_str(&m, "dub1"); osc_put_f32(&m, dubs[1]);
    osc_put_str(&m, "dub2"); osc_put_f32(&m, dubs[2]);
    osc_put_str(&m, "dub3"); osc_put_f32(&m, dubs[3]);

    osc_put_str(&m, "xf0"); osc_put_f32(&m, 0.0f);
    osc_put_str(&m, "xf1"); osc_put_f32(&m, 0.0f);
    osc_put_str(&m, "xf2"); osc_put_f32(&m, 0.0f);
    osc_put_str(&m, "xf3"); osc_put_f32(&m, 0.0f);

    osc_put_str(&m, "xfade");      osc_put_f32(&m, 0.0f);
    osc_put_str(&m, "dubTime");    osc_put_f32(&m, dub_time);
    osc_put_str(&m, "dubFb");      osc_put_f32(&m, dub_fb);
    osc_put_str(&m, "revMix");     osc_put_f32(&m, rev_mix);
    osc_put_str(&m, "revRoom");    osc_put_f32(&m, rev_room);
    osc_put_str(&m, "mFlt");       osc_put_f32(&m, m_flt);
    osc_put_str(&m, "mDrive");     osc_put_f32(&m, m_drive);
    osc_put_str(&m, "compAmt");    osc_put_f32(&m, comp_amt);
    osc_put_str(&m, "compThresh"); osc_put_f32(&m, comp_thresh);
    osc_put_str(&m, "masterGain"); osc_put_f32(&m, master_gain);

    sc_score_push(sc, t, &m);
    osc_free(&m);
}

/* ---- Lightweight JSON entry parser for scsynth.wasm/web/catalog.json ---- */
static int json_get_str(const char *obj, const char *end, const char *key, char *dst, size_t cap)
{
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(obj, pat);
    if (!p || p >= end) return 0;
    p += strlen(pat);
    while (p < end && (*p == ' ' || *p == '\t' || *p == ':' || *p == '\n' || *p == '\r')) p++;
    if (p >= end || *p != '"') return 0;
    p++;
    size_t o = 0;
    while (p < end && *p != '"' && o + 1 < cap) {
        if (*p == '\\' && p + 1 < end) p++;
        dst[o++] = *p++;
    }
    dst[o] = '\0';
    return o > 0;
}

static int json_get_float(const char *obj, const char *end, const char *key, float *out)
{
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(obj, pat);
    if (!p || p >= end) return 0;
    p += strlen(pat);
    while (p < end && (*p == ' ' || *p == '\t' || *p == ':' || *p == '\n' || *p == '\r')) p++;
    if (p >= end || (!isdigit((unsigned char)*p) && *p != '-' && *p != '+')) return 0;
    *out = (float)strtod(p, NULL);
    return 1;
}

static void sc_resolve_dir(char *dst, size_t cap, const char *override_dir)
{
    if (override_dir && override_dir[0]) {
        snprintf(dst, cap, "%s", override_dir);
        return;
    }
    const char *env = getenv("MICHACKA_SCSYNTH_DIR");
    if (env && env[0]) {
        snprintf(dst, cap, "%s", env);
        return;
    }
    const char *home = getenv("HOME");
    snprintf(dst, cap, "%s/src/scsynth.wasm", home ? home : ".");
}

static int sc_catalog_load(ScCatalog *cat, const char *sc_dir, const char *author_filter)
{
    memset(cat, 0, sizeof(*cat));
    char cpath[1200];
    snprintf(cpath, sizeof(cpath), "%s/web/catalog.json", sc_dir);
    FILE *fp = fopen(cpath, "rb");
    if (fp) {
        fseek(fp, 0, SEEK_END);
        long sz = ftell(fp);
        fseek(fp, 0, SEEK_SET);
        if (sz > 0 && sz < 32 * 1024 * 1024) {
            char *buf = (char *)malloc((size_t)sz + 1);
            if (buf && fread(buf, 1, (size_t)sz, fp) == (size_t)sz) {
                buf[sz] = '\0';
                const char *entries = strstr(buf, "\"entries\"");
                const char *p = entries ? entries : buf;
                while ((p = strchr(p, '{')) != NULL) {
                    const char *end = strchr(p, '}');
                    if (!end) break;
                    char id[128] = "", author[32] = "", status[32] = "ok";
                    if (json_get_str(p, end, "id", id, sizeof(id))) {
                        json_get_str(p, end, "author", author, sizeof(author));
                        json_get_str(p, end, "loudness_status", status, sizeof(status));
                        int status_ok = (strcmp(status, "ok") == 0);
                        int auth_ok = (!author_filter || !author_filter[0] ||
                                       strcmp(author_filter, "all") == 0 ||
                                       strcmp(author_filter, author) == 0);
                        if (status_ok && auth_ok && strcmp(id, "kof_dj_mixer") != 0) {
                            char dp[1500];
                            snprintf(dp, sizeof(dp), "%s/synthdefs/%s.scsyndef", sc_dir, id);
                            if (access(dp, R_OK) != 0)
                                snprintf(dp, sizeof(dp), "%s/web/synthdefs/%s.scsyndef", sc_dir, id);
                            if (access(dp, R_OK) == 0) {
                                ScSketch sk;
                                memset(&sk, 0, sizeof(sk));
                                snprintf(sk.id, sizeof(sk.id), "%s", id);
                                snprintf(sk.author, sizeof(sk.author), "%s", author[0] ? author : "kof");
                                snprintf(sk.def_path, sizeof(sk.def_path), "%s", dp);
                                sk.tempo = 1.5f;
                                sk.spread = 0.6f;
                                sk.trim = 1.0f;
                                json_get_float(p, end, "tempo", &sk.tempo);
                                json_get_float(p, end, "spread", &sk.spread);
                                json_get_float(p, end, "trim", &sk.trim);
                                if (sk.trim < 0.05f || sk.trim > 4.0f) sk.trim = 1.0f;
                                sc_catalog_push(cat, &sk);
                            }
                        }
                    }
                    p = end + 1;
                }
            }
            free(buf);
        }
        fclose(fp);
    }

    /* Fallback: scan synthdefs/ (.scsyndef files) directly if catalog.json was missing */
    if (cat->n == 0) {
        char sdir[1024];
        snprintf(sdir, sizeof(sdir), "%s/synthdefs", sc_dir);
        DIR *d = opendir(sdir);
        if (d) {
            struct dirent *de;
            while ((de = readdir(d)) != NULL) {
                size_t l = strlen(de->d_name);
                if (l > 9 && strcmp(de->d_name + l - 9, ".scsyndef") == 0) {
                    char id[128];
                    size_t idl = l - 9;
                    if (idl >= sizeof(id)) idl = sizeof(id) - 1;
                    memcpy(id, de->d_name, idl);
                    id[idl] = '\0';
                    if (strcmp(id, "kof_dj_mixer") == 0) continue;
                    ScSketch sk;
                    memset(&sk, 0, sizeof(sk));
                    snprintf(sk.id, sizeof(sk.id), "%s", id);
                    snprintf(sk.author, sizeof(sk.author), "sc");
                    snprintf(sk.def_path, sizeof(sk.def_path), "%s/%s", sdir, de->d_name);
                    sk.tempo = 1.5f; sk.spread = 0.6f; sk.trim = 1.0f;
                    sc_catalog_push(cat, &sk);
                }
            }
            closedir(d);
        }
    }
    return cat->n;
}

static void sc_add_predefined_token(ScCatalog *dst, const ScCatalog *full,
                                    const char *sc_dir, const char *tok)
{
    while (*tok && isspace((unsigned char)*tok)) tok++;
    char clean[1024];
    snprintf(clean, sizeof(clean), "%s", tok);
    size_t len = strlen(clean);
    while (len > 0 && isspace((unsigned char)clean[len - 1])) clean[--len] = '\0';
    if (len == 0 || clean[0] == '#') return;

    for (int i = 0; i < full->n; i++) {
        if (strcmp(full->v[i].id, clean) == 0) {
            sc_catalog_push(dst, &full->v[i]);
            return;
        }
    }

    char dp[1500];
    char id[128];
    if (access(clean, R_OK) == 0) {
        snprintf(dp, sizeof(dp), "%s", clean);
        const char *slash = strrchr(clean, '/');
        const char *base = slash ? slash + 1 : clean;
        snprintf(id, sizeof(id), "%s", base);
        char *dot = strstr(id, ".scsyndef");
        if (dot) *dot = '\0';
    } else {
        snprintf(dp, sizeof(dp), "%s/synthdefs/%s.scsyndef", sc_dir, clean);
        if (access(dp, R_OK) != 0) return;
        snprintf(id, sizeof(id), "%s", clean);
    }

    ScSketch sk;
    memset(&sk, 0, sizeof(sk));
    snprintf(sk.id, sizeof(sk.id), "%s", id);
    snprintf(sk.author, sizeof(sk.author), "user");
    snprintf(sk.def_path, sizeof(sk.def_path), "%s", dp);
    sk.tempo = 1.5f; sk.spread = 0.6f; sk.trim = 1.0f;
    sc_catalog_push(dst, &sk);
}

/* ---- Dramaturgical Acts & Arc Definitions (3..12 stacked synth layers) ---- */
typedef struct {
    const char *name;
    double end_frac;      /* cumulative normalized position (0..1], last act = 1.0 */
    int target_layers;    /* simultaneous synth voices (3..12; 0 = dub/reverb void) */
    int use_leitmotiv;    /* 1 = layer 0 plays palette[0] (the piece's thematic motif) */
    float energy;         /* dynamic energy envelope 0.45..1.10 */
    float m_flt;          /* master bipolar filter (-0.45 warm LP .. +0.35 airy HP) */
    float rev_mix;        /* shared Stage-2 master reverb wetness (FreeVerb2) */
    float rev_room;       /* shared Stage-2 master reverb room size */
    float dub_fb;         /* Stage-1 stereo dub echo feedback */
    float m_drive;        /* Stage-1 tape saturation drive */
    float comp_amt;       /* Stage-1 bus glue compression depth (0..1) */
    float flt_swing;      /* per-stem filter sweep excursion */
    double fade_mul;      /* multiplier on style base fade duration */
} ScAct;

typedef struct {
    const char *name;
    int n_acts;
    ScAct acts[7];
} ScArcSpec;

static const ScArcSpec SC_ARCS[] = {
    {
        /* Symphonic 5-act klenba: 3-voice bloom -> 6-layer develop -> 4-layer breath -> 10-layer climax -> 4-layer coda */
        "arch", 5, {
            { "I.INTRO",     0.16,  3, 1, 0.72f, -0.20f, 0.38f, 0.84f, 0.44f, 1.08f, 0.62f, 0.14f, 1.35 },
            { "II.DEVELOP",  0.42,  6, 0, 0.88f, -0.04f, 0.30f, 0.78f, 0.50f, 1.20f, 0.70f, 0.22f, 1.15 },
            { "III.BREAK",   0.56,  4, 0, 0.64f,  0.22f, 0.50f, 0.90f, 0.64f, 1.06f, 0.60f, 0.30f, 1.30 },
            { "IV.CLIMAX",   0.83, 10, 1, 1.04f,  0.00f, 0.28f, 0.76f, 0.56f, 1.36f, 0.80f, 0.24f, 0.95 },
            { "V.CODA",      1.00,  4, 1, 0.66f, -0.28f, 0.54f, 0.93f, 0.50f, 1.05f, 0.64f, 0.12f, 1.65 },
        }
    },
    {
        /* Relentless multi-layer storm: 4 -> 7 -> 10 -> 3 crater -> 12 wall -> 4 tail */
        "surge", 6, {
            { "I.IGNITE",    0.14,  4, 1, 0.80f, -0.16f, 0.30f, 0.78f, 0.48f, 1.22f, 0.68f, 0.24f, 1.10 },
            { "II.BUILD",    0.30,  7, 0, 0.90f,  0.18f, 0.36f, 0.82f, 0.64f, 1.32f, 0.76f, 0.34f, 0.95 },
            { "III.DROP_1",  0.54, 10, 1, 1.04f,  0.00f, 0.26f, 0.74f, 0.54f, 1.44f, 0.82f, 0.28f, 0.70 },
            { "IV.CRATER",   0.66,  3, 0, 0.58f, -0.32f, 0.54f, 0.92f, 0.70f, 1.10f, 0.62f, 0.32f, 1.20 },
            { "V.DROP_2",    0.89, 12, 1, 1.08f,  0.03f, 0.30f, 0.78f, 0.62f, 1.50f, 0.86f, 0.36f, 0.65 },
            { "VI.TAIL",     1.00,  4, 1, 0.60f, -0.36f, 0.58f, 0.94f, 0.68f, 1.08f, 0.66f, 0.16f, 1.60 },
        }
    },
    {
        /* Deep tectonic drift: long overlapping drones, 3 -> 6 -> 9 -> 4 voices in cathedral space */
        "plateau", 4, {
            { "I.HORIZON",   0.24,  3, 1, 0.68f, -0.24f, 0.48f, 0.90f, 0.46f, 1.06f, 0.60f, 0.16f, 1.65 },
            { "II.SWELL",    0.58,  6, 0, 0.86f, -0.05f, 0.44f, 0.89f, 0.54f, 1.16f, 0.70f, 0.22f, 1.50 },
            { "III.ZENITH",  0.80,  9, 1, 0.94f,  0.00f, 0.42f, 0.88f, 0.58f, 1.22f, 0.76f, 0.20f, 1.40 },
            { "IV.DISSOLVE", 1.00,  4, 1, 0.62f, -0.32f, 0.58f, 0.95f, 0.52f, 1.04f, 0.64f, 0.12f, 1.85 },
        }
    },
    {
        /* Hypnotic polyrhythmic waves: 3 -> 6 -> 9 -> 3 strip -> 11 peak -> 4 outro */
        "waves", 6, {
            { "I.PULSE_IN",  0.14,  3, 1, 0.78f, -0.14f, 0.26f, 0.72f, 0.44f, 1.18f, 0.66f, 0.14f, 0.95 },
            { "II.GROOVE",   0.36,  6, 0, 0.92f,  0.00f, 0.24f, 0.70f, 0.50f, 1.30f, 0.74f, 0.20f, 0.85 },
            { "III.PEAK_1",  0.54,  9, 1, 1.02f,  0.02f, 0.24f, 0.72f, 0.54f, 1.38f, 0.80f, 0.22f, 0.75 },
            { "IV.STRIP",    0.66,  3, 0, 0.66f,  0.26f, 0.44f, 0.86f, 0.66f, 1.12f, 0.62f, 0.26f, 0.95 },
            { "V.PEAK_2",    0.88, 11, 1, 1.05f,  0.00f, 0.28f, 0.76f, 0.58f, 1.42f, 0.84f, 0.24f, 0.70 },
            { "VI.OUTRO",    1.00,  4, 1, 0.70f, -0.24f, 0.42f, 0.86f, 0.54f, 1.12f, 0.66f, 0.12f, 1.45 },
        }
    },
    {
        /* Rupture: stark 3-voice cluster <-> 9/12-voice blast <-> silent dub/reverb chasm */
        "fracture", 7, {
            { "I.SOLO",      0.16,  3, 1, 0.82f,  0.00f, 0.20f, 0.68f, 0.34f, 1.24f, 0.66f, 0.18f, 0.55 },
            { "II.SHOCK_1",  0.34,  9, 0, 1.04f,  0.05f, 0.30f, 0.80f, 0.66f, 1.48f, 0.82f, 0.38f, 0.45 },
            { "III.VOID_1",  0.40,  0, 0, 0.42f, -0.32f, 0.58f, 0.94f, 0.74f, 1.05f, 0.58f, 0.10f, 0.50 },
            { "IV.DUET",     0.60,  5, 1, 0.88f,  0.12f, 0.26f, 0.74f, 0.48f, 1.32f, 0.72f, 0.30f, 0.55 },
            { "V.SHOCK_2",   0.82, 12, 1, 1.08f,  0.00f, 0.34f, 0.84f, 0.70f, 1.54f, 0.86f, 0.42f, 0.40 },
            { "VI.VOID_2",   0.88,  0, 0, 0.42f,  0.28f, 0.62f, 0.95f, 0.76f, 1.05f, 0.58f, 0.10f, 0.45 },
            { "VII.CODA",    1.00,  3, 1, 0.74f, -0.20f, 0.46f, 0.90f, 0.58f, 1.18f, 0.66f, 0.20f, 1.25 },
        }
    }
};

static const ScArcSpec *sc_find_arc(const char *arc_name, const char *style_name)
{
    if (arc_name && arc_name[0]) {
        for (size_t i = 0; i < sizeof(SC_ARCS) / sizeof(SC_ARCS[0]); i++) {
            if (strcmp(SC_ARCS[i].name, arc_name) == 0) return &SC_ARCS[i];
        }
    }
    if (strcmp(style_name, "storm") == 0)   return &SC_ARCS[1]; /* surge */
    if (strcmp(style_name, "drift") == 0)   return &SC_ARCS[2]; /* plateau */
    if (strcmp(style_name, "pulse") == 0)   return &SC_ARCS[3]; /* waves */
    if (strcmp(style_name, "rupture") == 0) return &SC_ARCS[4]; /* fracture */
    return &SC_ARCS[0]; /* arch (day) */
}

typedef struct {
    double bpm;
    double base_fade;
    float base_dub_send;
    int beat_lock;
    int def_palette;
} ScStyleBase;

static ScStyleBase sc_style_base(const char *style_name)
{
    if (strcmp(style_name, "storm") == 0)   return (ScStyleBase){ 134.0, 4.2, 0.24f, 0, 14 };
    if (strcmp(style_name, "drift") == 0)   return (ScStyleBase){  88.0, 9.5, 0.30f, 0, 11 };
    if (strcmp(style_name, "pulse") == 0)   return (ScStyleBase){ 126.0, 3.2, 0.22f, 1, 12 };
    if (strcmp(style_name, "rupture") == 0) return (ScStyleBase){ 118.0, 2.0, 0.28f, 0, 14 };
    return (ScStyleBase){ 110.0, 6.2, 0.20f, 0, 12 }; /* day */
}

static uint64_t sc_rng_next(uint64_t *s)
{
    uint64_t x = *s ? *s : 0x9E3779B97F4A7C15ULL;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    *s = x;
    return x * 0x2545F4914F6CDD1DULL;
}

static double sc_rng_range(uint64_t *s, double lo, double hi)
{
    double u = (double)(sc_rng_next(s) >> 11) * (1.0 / 9007199254740992.0);
    return lo + u * (hi - lo);
}

static int sc_render_mix(const char *style_name, uint64_t seed, double total_sec,
                         int dense, const char *out_prefix, int dry_run,
                         const char *sc_dir_override, const char *author_filter,
                         const char *files_csv, const char *list_path,
                         double bpm_override, const char *arc_override,
                         int palette_override)
{
    char sc_dir[768];
    sc_resolve_dir(sc_dir, sizeof(sc_dir), sc_dir_override);

    char mixer_def[1024];
    snprintf(mixer_def, sizeof(mixer_def), "%s/synthdefs/kof_dj_mixer.scsyndef", sc_dir);
    if (access(mixer_def, R_OK) != 0)
        snprintf(mixer_def, sizeof(mixer_def), "%s/web/synthdefs/kof_dj_mixer.scsyndef", sc_dir);
    if (access(mixer_def, R_OK) != 0) {
        fprintf(stderr, "michacka: kof_dj_mixer.scsyndef not found in %s\n", sc_dir);
        return 1;
    }

    ScCatalog full = {0}, user_pool = {0}, palette = {0};
    sc_catalog_load(&full, sc_dir, author_filter);

    if (files_csv && files_csv[0]) {
        char *copy = strdup(files_csv);
        char *save = NULL;
        for (char *tok = strtok_r(copy, ",", &save); tok; tok = strtok_r(NULL, ",", &save))
            sc_add_predefined_token(&user_pool, &full, sc_dir, tok);
        free(copy);
    }
    if (list_path && list_path[0]) {
        FILE *lf = fopen(list_path, "r");
        if (!lf) {
            fprintf(stderr, "michacka: cannot open --sc-list %s: %s\n", list_path, strerror(errno));
            sc_catalog_free(&full); sc_catalog_free(&user_pool);
            return 1;
        }
        char line[1024];
        while (fgets(line, sizeof(line), lf))
            sc_add_predefined_token(&user_pool, &full, sc_dir, line);
        fclose(lf);
    }

    const ScCatalog *source_pool = (user_pool.n > 0) ? &user_pool : &full;
    if (source_pool->n == 0) {
        fprintf(stderr, "michacka: no compiled .scsyndef sketches found in %s\n", sc_dir);
        sc_catalog_free(&full); sc_catalog_free(&user_pool);
        return 1;
    }

    ScStyleBase sb = sc_style_base(style_name);
    const ScArcSpec *arc = sc_find_arc(arc_override, style_name);
    if (bpm_override > 20.0 && bpm_override < 300.0) sb.bpm = bpm_override;
    double base_hz = sb.bpm / 60.0;
    double bar_sec = (60.0 / sb.bpm) * 4.0;
    float dub_time = (float)((60.0 / sb.bpm) * 0.75);
    if (dub_time < 0.08f) dub_time = 0.08f;
    if (dub_time > 1.40f) dub_time = 1.40f;

    uint64_t rng = seed ^ 0x5C510742ULL;
    for (int k = 0; k < 6; k++) sc_rng_next(&rng);

    /* Curate a cohesive musical palette (Leitmotiv + Core + Body + Ghost textures) */
    int want_pal = (palette_override > 0) ? palette_override
                 : (user_pool.n > 0 ? user_pool.n : sb.def_palette);
    if (want_pal > source_pool->n) want_pal = source_pool->n;
    if (want_pal > 32) want_pal = 32;
    if (want_pal < 1) want_pal = 1;

    if (user_pool.n > 0 && palette_override <= 0) {
        for (int i = 0; i < want_pal; i++) sc_catalog_push(&palette, &source_pool->v[i]);
    } else {
        int *idxs = (int *)malloc((size_t)source_pool->n * sizeof(int));
        for (int i = 0; i < source_pool->n; i++) idxs[i] = i;
        for (int i = 0; i < want_pal; i++) {
            int j = i + (int)(sc_rng_next(&rng) % (uint64_t)(source_pool->n - i));
            int tmp = idxs[i]; idxs[i] = idxs[j]; idxs[j] = tmp;
            sc_catalog_push(&palette, &source_pool->v[idxs[i]]);
        }
        free(idxs);
    }

    /* Stretch transitions, phrases, overlaps and tail naturally for long-form works (>10m):
     *   <=10m -> 1.0x | 15m -> 1.2x | 30m -> 1.8x | 60m -> 3.0x */
    double long_scale = (total_sec > 600.0)
                      ? (1.0 + fmin(2.0, (total_sec - 600.0) / 1500.0))
                      : 1.0;

    /* Reserve a natural reverb + dub decay tail at the end of the piece */
    double tail_sec = (total_sec >= 24.0) ? fmin(6.0 * long_scale, total_sec * 0.11)
                    : ((total_sec >= 8.0) ? fmin(2.8, total_sec * 0.15) : fmin(1.0, total_sec * 0.16));
    double content_end = total_sec - tail_sec;
    if (content_end < 1.5) {
        content_end = total_sec - 0.3;
        tail_sec = 0.3;
    }

    ScScore score = {0};
    const int32_t SRC_GROUP      = 100;
    const int32_t MIX_GROUP      = 200;
    const int32_t MIXER_NODE     = 999; /* Stage 1: 4 stem buses -> Dub + Filter + Drive + Glue Compander -> bus 20 */
    const int32_t MASTER_FX_NODE = 998; /* Stage 2: bus 20 -> Shared Master Reverb (FreeVerb2) + Final Glue/Limiter -> bus 0 */
    const int32_t STEM_BUS[4]    = { 10, 12, 14, 16 };
    const int32_t STAGE2_BUS[4]  = { 20, 22, 24, 26 };
    const char *GAIN_P[4]        = { "gain0", "gain1", "gain2", "gain3" };
    const char *FLT_P[4]         = { "flt0",  "flt1",  "flt2",  "flt3"  };
    const char *DUB_P[4]         = { "dub0",  "dub1",  "dub2",  "dub3"  };
    const char *ROLE_TAG[4]      = { "A:LEAD ", "B:BODY ", "C:BED  ", "D:GHOST" };
    const float MULT_CHOICES[6]  = { 0.25f, 0.5f, 0.75f, 1.0f, 1.0f, 2.0f };

    sc_emit_g_new(&score, 0.0, SRC_GROUP, 0, 0);
    sc_emit_g_new(&score, 0.0, MIX_GROUP, 3, SRC_GROUP);
    if (sc_emit_d_recv_file(&score, 0.0, mixer_def) != 0) {
        fprintf(stderr, "michacka: failed to read %s\n", mixer_def);
        sc_score_free(&score); sc_catalog_free(&full); sc_catalog_free(&user_pool); sc_catalog_free(&palette);
        return 1;
    }

    /* Preload the entire curated palette at t=0.0 */
    for (int i = 0; i < palette.n; i++) {
        if (sc_emit_d_recv_file(&score, 0.0, palette.v[i].def_path) != 0) {
            fprintf(stderr, "michacka: warning: failed to load %s\n", palette.v[i].def_path);
        }
    }

    const ScAct *a0 = &arc->acts[0];
    const float init_gains[4] = { 0.96f, 0.90f, 0.88f, 0.86f };
    const float init_flts[4]  = { 0.00f, 0.00f, -0.10f, 0.14f };
    const float init_dubs[4]  = {
        sb.base_dub_send * 0.70f,
        sb.base_dub_send * 0.95f,
        sb.base_dub_send * 0.85f,
        sb.base_dub_send * 1.55f
    };
    const float s2_gains[4] = { 1.00f, 0.0f, 0.0f, 0.0f };
    const float s2_zeros[4] = { 0.0f,  0.0f, 0.0f, 0.0f };

    /* Stage 1 (MIXER_NODE, addToHead of MIX_GROUP): stem mix + dub + tape drive + primary glue compression -> bus 20 */
    sc_emit_s_new_mixer(&score, 0.01, MIXER_NODE, 0, MIX_GROUP, 20,
                        STEM_BUS, init_gains, init_flts, init_dubs,
                        dub_time, a0->dub_fb, 0.08f, 0.50f,
                        a0->m_flt, a0->m_drive, a0->comp_amt, 0.24f, 0.92f);

    /* Stage 2 (MASTER_FX_NODE, addToTail of MIX_GROUP): shared master reverb (FreeVerb2) + final mastering glue/limiter -> bus 0 */
    sc_emit_s_new_mixer(&score, 0.01, MASTER_FX_NODE, 1, MIX_GROUP, 0,
                        STAGE2_BUS, s2_gains, s2_zeros, s2_zeros,
                        dub_time, 0.0f, a0->rev_mix, a0->rev_room,
                        0.0f, 1.12f, 0.48f, 0.34f, 1.08f);

    char edl_path[700];
    snprintf(edl_path, sizeof(edl_path), "%s_sc.edl", out_prefix);
    FILE *edl_fp = fopen(edl_path, "w");
    if (edl_fp) {
        fprintf(edl_fp, "# michacka --scsynth | style=%s arc=%s seed=%llu bpm=%.1f dur=%.1fs (tail=%.1fs) palette=%d/%d\n",
                style_name, arc->name, (unsigned long long)seed, sb.bpm, total_sec, tail_sec,
                palette.n, source_pool->n);
        fprintf(edl_fp, "# master-chain: 3..12 layers -> 4 stems (LEAD/BODY/BED/GHOST) -> Stage1[Dub+Filter+Drive+Compander] -> Stage2[Shared FreeVerb2+Glue+Limiter]\n");
        fprintf(edl_fp, "# palette: [0:LEITMOTIV]=%s", palette.v[0].id);
        for (int i = 1; i < palette.n; i++) fprintf(edl_fp, ", [%d]=%s", i, palette.v[i].id);
        fprintf(edl_fp, "\n");
    }

    printf("=== michacka --scsynth ===\n");
    printf("style: %s | arc: %s (%d acts, 3..12 layers) | dur: %.1f s (tail %.1f s) | bpm: %.1f | palette: %d/%d | seed: %llu\n",
           style_name, arc->name, arc->n_acts, total_sec, tail_sec, sb.bpm,
           palette.n, source_pool->n, (unsigned long long)seed);
    printf("  leitmotiv: %s (%s) | master: Glue Compander -> Shared FreeVerb2 + Limiter\n",
           palette.v[0].id, palette.v[0].author);

    /* Track previous master FX & stem state for smooth act-to-act transitions */
    float cur_mflt = a0->m_flt, cur_rev = a0->rev_mix, cur_room = a0->rev_room;
    float cur_dubfb = a0->dub_fb, cur_drive = a0->m_drive, cur_comp = a0->comp_amt;
    float cur_stem_gain[4] = { init_gains[0], init_gains[1], init_gains[2], init_gains[3] };
    float cur_stem_flt[4]  = { init_flts[0],  init_flts[1],  init_flts[2],  init_flts[3]  };

    int32_t next_node = 1000;
    int total_slots = 0;
    int max_concurrent = 0;
    int last_layer_sk[12];
    for (int i = 0; i < 12; i++) last_layer_sk[i] = -1;

    /* Density bias from --dense (default 3 -> neutral; 1 -> -2; 5+ -> +2) */
    int layer_bias = (dense <= 1) ? -2 : ((dense == 2) ? -1 : ((dense == 4) ? 1 : ((dense >= 5) ? 2 : 0)));

    double prev_end = 0.0;
    for (int ai = 0; ai < arc->n_acts; ai++) {
        const ScAct *act = &arc->acts[ai];
        double t_start = prev_end;
        double t_end = (ai == arc->n_acts - 1) ? content_end : (act->end_frac * content_end);
        if (sb.beat_lock && ai < arc->n_acts - 1 && bar_sec > 0.5 && content_end > bar_sec * 4.0) {
            t_end = round(t_end / bar_sec) * bar_sec;
            if (t_end <= t_start + bar_sec) t_end = t_start + bar_sec;
            if (t_end > content_end - 0.5) t_end = content_end - 0.5;
        }
        prev_end = t_end;
        double act_dur = t_end - t_start;
        if (act_dur < 0.35) continue;

        int n_layers = act->target_layers;
        if (n_layers > 0) {
            n_layers += layer_bias;
            if (n_layers < 3) n_layers = (dense <= 1) ? 2 : 3;
            if (n_layers > 12) n_layers = 12;
        }
        if (n_layers > max_concurrent) max_concurrent = n_layers;

        /* Check whether the next act is a dramatic VOID (no cross-act spillover into voids) */
        int next_is_void = (ai + 1 < arc->n_acts && arc->acts[ai + 1].target_layers == 0);
        int is_last_act  = (ai == arc->n_acts - 1);

        /* Automate Stage-1 (Filter/Dub/Drive/Glue Compander) & Stage-2 (Shared Master Reverb) */
        double fx_ramp = act_dur * 0.40;
        if (fx_ramp > 6.0 * long_scale * 1.4) fx_ramp = 6.0 * long_scale * 1.4;
        if (fx_ramp < 0.25) fx_ramp = 0.25;
        if (ai > 0) {
            sc_emit_ramp1f(&score, t_start, t_start + fx_ramp, MIXER_NODE,     "mFlt",    cur_mflt,  act->m_flt);
            sc_emit_ramp1f(&score, t_start, t_start + fx_ramp, MIXER_NODE,     "dubFb",   cur_dubfb, act->dub_fb);
            sc_emit_ramp1f(&score, t_start, t_start + fx_ramp, MIXER_NODE,     "mDrive",  cur_drive, act->m_drive);
            sc_emit_ramp1f(&score, t_start, t_start + fx_ramp, MIXER_NODE,     "compAmt", cur_comp,  act->comp_amt);
            sc_emit_ramp1f(&score, t_start, t_start + fx_ramp, MASTER_FX_NODE, "revMix",  cur_rev,   act->rev_mix);
            sc_emit_ramp1f(&score, t_start, t_start + fx_ramp, MASTER_FX_NODE, "revRoom", cur_room,  act->rev_room);
            cur_mflt = act->m_flt; cur_dubfb = act->dub_fb; cur_drive = act->m_drive;
            cur_comp = act->comp_amt; cur_rev = act->rev_mix; cur_room = act->rev_room;
        }

        /* Gently breathe the 4 stereo stem buses across each act */
        float tgt_stem_gain[4], tgt_stem_flt[4];
        if (n_layers == 0) {
            for (int b = 0; b < 4; b++) {
                tgt_stem_gain[b] = 0.0f;
                tgt_stem_flt[b]  = cur_stem_flt[b];
            }
        } else {
            tgt_stem_gain[0] = 0.96f;
            tgt_stem_gain[1] = 0.88f + 0.08f * act->energy;
            tgt_stem_gain[2] = 0.86f + 0.06f * act->energy;
            tgt_stem_gain[3] = 0.80f + 0.14f * act->rev_mix;
            tgt_stem_flt[0]  = (float)sc_rng_range(&rng, -0.08, 0.08);
            tgt_stem_flt[1]  = (float)sc_rng_range(&rng, -act->flt_swing * 0.70, act->flt_swing * 0.70);
            tgt_stem_flt[2]  = (float)sc_rng_range(&rng, -0.24, -0.04);
            tgt_stem_flt[3]  = (float)sc_rng_range(&rng,  0.06,  0.26);
        }
        for (int b = 0; b < 4; b++) {
            double gramp = (n_layers == 0) ? fmin(act_dur * 0.25, 0.6) : fx_ramp;
            if (fabsf(tgt_stem_gain[b] - cur_stem_gain[b]) > 0.01f) {
                sc_emit_ramp1f(&score, t_start, t_start + gramp, MIXER_NODE, GAIN_P[b], cur_stem_gain[b], tgt_stem_gain[b]);
                cur_stem_gain[b] = tgt_stem_gain[b];
            }
            if (n_layers > 0) {
                sc_emit_ramp1f(&score, t_start, t_end, MIXER_NODE, FLT_P[b], cur_stem_flt[b], tgt_stem_flt[b]);
                cur_stem_flt[b] = tgt_stem_flt[b];
                float stem_dub = sb.base_dub_send * (b == 3 ? 1.65f : (b == 1 ? 1.05f : (b == 2 ? 0.85f : 0.70f)));
                stem_dub *= (float)sc_rng_range(&rng, 0.75, 1.30);
                if (stem_dub > 0.78f) stem_dub = 0.78f;
                sc_emit_n_set1f(&score, t_start, MIXER_NODE, DUB_P[b], stem_dub);
            }
        }

        if (edl_fp) {
            fprintf(edl_fp, "# ACT %-11s %06.2f..%06.2f  layers=%2d energy=%.2f mFlt=%+.2f comp=%.2f rev=%.2f(room=%.2f) dubFb=%.2f\n",
                    act->name, t_start, t_end, n_layers, act->energy,
                    act->m_flt, act->comp_amt, act->rev_mix, act->rev_room, act->dub_fb);
        }

        if (n_layers == 0) continue; /* Dramatic void: only shared dub & master reverb tails ring out */

        /* Polyphonic energy conservation: keeps 3..12 simultaneous voices wide & dynamic without slamming */
        float poly_norm = 1.0f / sqrtf(0.45f + 0.55f * (float)n_layers);

        /* Phrase lengths scale with longer organic fades and long-form duration */
        double max_phrase = sb.beat_lock ? (bar_sec * 12.0 * long_scale) : ((sb.base_fade * 4.5 + 14.0) * long_scale);
        if (max_phrase < 10.0) max_phrase = 10.0;

        /* Track which palette indices are already picked in this act to maximize harmonic variety */
        int used_in_act[32] = {0};

        for (int l = 0; l < n_layers; l++) {
            /* Assign each voice a musical stem bus & distinct dynamic tier:
             *   l=0 (and l=1 if >=8 layers): LEAD  (Bus A,  0..-2 dB)
             *   l=1..3:                      BODY  (Bus B, -3..-7 dB)
             *   l=4..6:                      BED   (Bus C, -6..-12 dB)
             *   l=7..11:                     GHOST (Bus D, -11..-20 dB)
             */
            int stem;
            double dyn_lo, dyn_hi, sp_lo, sp_hi;
            if (l == 0) {
                stem = 0; dyn_lo = 0.84; dyn_hi = 1.12; sp_lo = 0.35; sp_hi = 0.65;
            } else if (l <= 3) {
                stem = (l == 2 && n_layers >= 5) ? 2 : 1;
                dyn_lo = 0.46; dyn_hi = 0.78; sp_lo = 0.50; sp_hi = 0.82;
            } else if (l <= 6) {
                stem = (l == 5) ? 1 : 2;
                dyn_lo = 0.24; dyn_hi = 0.52; sp_lo = 0.68; sp_hi = 0.94;
            } else {
                stem = 3;
                dyn_lo = 0.10; dyn_hi = 0.28; sp_lo = 0.78; sp_hi = 1.00;
            }

            /* Stagger layer entries organically across the act so textures bloom & breathe */
            double max_stag = fmin(act_dur * 0.34, 7.5 * long_scale * 1.6);
            double stagger = (l == 0)
                           ? 0.0
                           : sc_rng_range(&rng, 0.12, max_stag > 0.2 ? max_stag : 0.2) *
                             ((double)l / (double)n_layers);
            double dt = t_start + stagger;
            if (dt < 0.05) dt = 0.05;

            /* Allow natural spillover past act boundaries into the next act (except before VOID or final tail) */
            double layer_limit = t_end;
            if (!is_last_act && !next_is_void) {
                double max_spill = fmin(sb.base_fade * act->fade_mul * 0.95 * long_scale, 14.0 * long_scale);
                double spill = sc_rng_range(&rng, fmin(1.5 * long_scale, max_spill * 0.4), max_spill > 0.6 ? max_spill : 0.6);
                layer_limit = fmin(content_end, t_end + spill);
            }

            while (dt < t_end - 0.5) {
                double rem = layer_limit - dt;
                double phrase = rem;
                if (rem > max_phrase * 1.35) {
                    phrase = sb.beat_lock
                           ? (bar_sec * (double)(4 + (int)(sc_rng_next(&rng) % 3) * 4))
                           : sc_rng_range(&rng, max_phrase * 0.60, max_phrase);
                    if (phrase > rem) phrase = rem;
                }
                if (phrase < 0.7) break;

                /* Select distinct sketch from curated palette */
                int pidx = 0;
                if (l == 0 && act->use_leitmotiv) {
                    pidx = 0;
                } else if (palette.n == 1) {
                    pidx = 0;
                } else {
                    int tries = 0;
                    int lo = (l >= 4 && palette.n > 4) ? 2 : 1;
                    do {
                        pidx = lo + (int)(sc_rng_next(&rng) % (uint64_t)(palette.n - lo));
                        tries++;
                    } while (tries < 12 && (used_in_act[pidx] || pidx == last_layer_sk[l]));
                    if (pidx == last_layer_sk[l] && palette.n > 2)
                        pidx = 1 + (pidx % (palette.n - 1));
                }
                used_in_act[pidx] = 1;
                last_layer_sk[l] = pidx;
                const ScSketch *sk = &palette.v[pidx];

                /* Tempo ratios: deeper beds often half-time (0.25..0.5x), ghosts half/double, lead locked */
                float mult;
                if (l == 0 && act->use_leitmotiv) {
                    mult = 1.0f;
                } else if (stem == 2) {
                    mult = (sc_rng_next(&rng) % 3 == 0) ? 0.25f : 0.5f;
                } else {
                    mult = MULT_CHOICES[sc_rng_next(&rng) % 6];
                }
                float tempo_hz = (float)(base_hz * mult);
                if (tempo_hz < 0.20f) tempo_hz = 0.20f;
                if (tempo_hz > 6.0f) tempo_hz = 6.0f;

                /* Per-layer dynamic amplitude (distinct foreground / body / bed / ghost levels) */
                float dyn = (float)sc_rng_range(&rng, dyn_lo, dyn_hi);
                float target_amp = 0.44f * sk->trim * poly_norm * act->energy * dyn;
                if (l == 0 && act->use_leitmotiv) target_amp *= 1.08f;
                if (target_amp < 0.025f) target_amp = 0.025f;
                if (target_amp > 0.62f)  target_amp = 0.62f;

                float spread = (float)sc_rng_range(&rng, sp_lo, sp_hi);

                /* Long organic fade-in and even slightly longer fade-out */
                double fi = sb.base_fade * act->fade_mul * long_scale * sc_rng_range(&rng, 0.70, 1.35);
                double fo = sb.base_fade * act->fade_mul * long_scale * sc_rng_range(&rng, 0.95, 1.70);
                if (fi > phrase * 0.44) fi = phrase * 0.44;
                if (fo > phrase * 0.48) fo = phrase * 0.48;
                if (fi < 0.12) fi = 0.12;
                if (fo < 0.15) fo = 0.15;

                /* Spawn synth silently (amp=0.0) and shape its own click-free amp envelope */
                int32_t nid = next_node++;
                sc_emit_s_new_deck(&score, dt, sk->id, nid, SRC_GROUP,
                                   STEM_BUS[stem], tempo_hz, 0.0f, spread);

                double t_fi_end  = dt + fi;
                double t_fo_beg  = dt + phrase - fo;
                sc_emit_ramp1f(&score, dt, t_fi_end, nid, "amp", 0.0f, target_amp);

                /* Mid-phrase dynamic breath (slow swell or ebb) on sustained phrases */
                float end_amp = target_amp;
                if (t_fo_beg - t_fi_end > 2.2) {
                    double t_mid = t_fi_end + (t_fo_beg - t_fi_end) * sc_rng_range(&rng, 0.35, 0.68);
                    float mid_amp = target_amp * (float)sc_rng_range(&rng, 0.42, 1.24);
                    if (mid_amp > 0.65f) mid_amp = 0.65f;
                    end_amp = target_amp * (float)sc_rng_range(&rng, 0.55, 1.15);
                    if (end_amp > 0.65f) end_amp = 0.65f;
                    sc_emit_ramp1f(&score, t_fi_end, t_mid, nid, "amp", target_amp, mid_amp);
                    sc_emit_ramp1f(&score, t_mid, t_fo_beg, nid, "amp", mid_amp, end_amp);
                }

                sc_emit_ramp1f(&score, t_fo_beg, dt + phrase, nid, "amp", end_amp, 0.0f);
                sc_emit_n_free(&score, dt + phrase + 0.08, nid);

                if (edl_fp) {
                    float db = 20.0f * log10f(dyn > 0.001f ? dyn : 0.001f);
                    fprintf(edl_fp, "  L%02d %s %06.2f..%06.2f fi=%.1fs fo=%.1fs %-26s [%2d]%s tempo=%.2fHz amp=%.3f(%+4.1fdB)\n",
                            l + 1, ROLE_TAG[stem], dt, dt + phrase, fi, fo, sk->id, pidx,
                            pidx == 0 ? "*" : " ", tempo_hz, target_amp, db);
                }
                total_slots++;

                /* If this phrase already reached the act's spillover limit, we're done for this layer */
                if (dt + phrase >= layer_limit - 0.1) break;

                /* Crossfade next phrase on the same layer cleanly (overlap by ~40% of fade-out) */
                double adv = phrase - fmin(fo * 0.42, 6.5 * long_scale);
                if (adv < 1.2) adv = phrase + 0.05;
                dt += adv;
                if (dt >= t_end - 1.5) break;
            }
        }
    }

    /* Let Stage-1 Dub & Stage-2 Shared Master Reverb ring out naturally over tail_sec,
     * gently opening the reverb halo before final smooth fade into silence. */
    sc_emit_ramp1f(&score, content_end, content_end + tail_sec * 0.45,
                   MASTER_FX_NODE, "revMix", cur_rev, fminf(cur_rev + 0.12f, 0.66f));
    double mf0 = total_sec - fmin(2.4 * long_scale, tail_sec * 0.55);
    if (mf0 < content_end) mf0 = content_end;
    sc_emit_ramp1f(&score, mf0, total_sec, MASTER_FX_NODE, "masterGain", 1.08f, 0.0f);
    sc_emit_n_free(&score, total_sec + 0.10, MIXER_NODE);
    sc_emit_n_free(&score, total_sec + 0.14, MASTER_FX_NODE);

    if (edl_fp) fclose(edl_fp);

    printf("  planned %d layered synth slots (up to %d concurrent) across %d acts -> %s\n",
           total_slots, max_concurrent, arc->n_acts, edl_path);

    if (dry_run) {
        sc_score_free(&score);
        sc_catalog_free(&full);
        sc_catalog_free(&user_pool);
        sc_catalog_free(&palette);
        printf("dry-run: scsynth EDL written, no audio rendered.\n");
        return 0;
    }

    char osc_path[256];
    snprintf(osc_path, sizeof(osc_path), "/dev/shm/michacka_sc_%ld.osc", (long)getpid());
    if (sc_score_write_file(&score, osc_path) != 0) {
        fprintf(stderr, "michacka: cannot write OSC score %s\n", osc_path);
        sc_score_free(&score); sc_catalog_free(&full); sc_catalog_free(&user_pool); sc_catalog_free(&palette);
        return 1;
    }
    sc_score_free(&score);
    sc_catalog_free(&full);
    sc_catalog_free(&user_pool);
    sc_catalog_free(&palette);

    char wav_path[700], cmd[4096];
    snprintf(wav_path, sizeof(wav_path), "%s_mix.wav", out_prefix);
    printf("=== rendering SuperCollider NRT mix (scsynth -N, 48kHz stereo, 256MB RT mem) ===\n");
    fflush(stdout);
    snprintf(cmd, sizeof(cmd),
             "scsynth -N '%s' _ '%s' 48000 WAV int16 -o 2 -i 0 -m 262144 -w 256 -n 2048 -u 0 >/dev/null",
             osc_path, wav_path);
    int rc = system(cmd);
    remove(osc_path);
    if (rc != 0) {
        fprintf(stderr, "michacka: scsynth -N render failed (exit %d)\n", rc);
        return 1;
    }

    char flac_path[700], mp3_path[700];
    snprintf(flac_path, sizeof(flac_path), "%s_mix.flac", out_prefix);
    snprintf(mp3_path, sizeof(mp3_path), "%s_mix.mp3", out_prefix);
    snprintf(cmd, sizeof(cmd),
             "(ffmpeg -v error -y -i '%s' -c:a flac '%s' & "
             "ffmpeg -v error -y -i '%s' -c:a libmp3lame -b:a 320k '%s' & wait)",
             wav_path, flac_path, wav_path, mp3_path);
    if (system(cmd) != 0) fprintf(stderr, "michacka: warning: flac/mp3 export failed\n");

    return 0;
}

#endif /* MICHACKA_SC_RENDER_H */
