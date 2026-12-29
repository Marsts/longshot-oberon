/* (longshot) The game's sounds routed for the controller speaker, on the PS5.
   Upstream Longshot reads the player's Sound/Resource archives (.bars.zs: zstd frames made with the game's own dictionary, host/audio_source.c and host/zs.c) and
   maps each wave's checksum to a kind of sound (a "route"), which its controller-speaker mod names. Here the same patterns are built in. The archives are read
   in place from the title's game file (host/ps5/nup_romfs.c); no game data is in the build.
   chulinx's port for this fork (github.com/chulinx/longshot-oberon, branch feat/ps5-dualsense-speaker, 248b3f6), after upstream's.
   (2026-12-28, SPK1) The menu's Controller speaker row in place of the branch's keys in longshot_options.ini, off at first: with it off nothing here runs, no
   archive is read and no port is opened. */
#include "hos.h"
#include "audio_source.h"
#include "pad_speaker.h"
#include "ps5/nup_romfs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#define ZSTD_STATIC_LINKING_ONLY
#include <zstd.h>
#ifndef LONGSHOT_ENV_H
#include "../gpu/vk/compat/longshot_env.h"
#endif

void hos_audio_source_load(void);
void hos_audio_source_load_async(void);
int hos_audio_source_ready(void);
int hos_audio_source_of(uint64_t data, uint32_t *crc);
int hos_audio_source_trace(void);

/* ---- the kinds of sounds: what they are in the player's archives, and where they are heard with the row at "Controller" ---- */
#define GUIDE "Npc_Navi|Dm_Npc_Navi"
#define INTERFACE "UI_Static*"
typedef struct { int mode; const char *archive, *asset; int rumble; } RouteDef;
static const RouteDef route_def[] = {
    { HOS_PAD_SPEAKER_ONLY, GUIDE, "*SE_Navi_Lock*", 100 },                                  /* (targeting) */
    { HOS_PAD_SPEAKER_BOTH, GUIDE, "*SE_Navi_*", 100 },                                      /* (the guide's own sounds) */
    { HOS_PAD_SPEAKER_ONLY, "NV_*_Custom_Navi*", "*", 100 },                                 /* (and calls) */
    { HOS_PAD_SPEAKER_BOTH, "Ocarina", "*", 50 },
    { HOS_PAD_SPEAKER_ONLY, "Armor_Child_AgonyStone", "*", 100 },
    { HOS_PAD_SPEAKER_BOTH, "Fairy|RevivalFairy", "*", 100 },
    { HOS_PAD_SPEAKER_ONLY, "Obj_Rupee*|Obj_Heart*|DropItem|Obj_Token_Gold|Obj_MagicJar_*", "*", 100 },
    { HOS_PAD_SPEAKER_ONLY, INTERFACE, "*SE_UI_PickUp_*|*SE_Sys_HeartRecover*|*SE_Sys_KeySmallGet*|*SE_Sys_BossKeyGet*"
                                       "|*SE_Sys_PieceofHeart*|*SE_Sys_PeaceOfHeart*|*SE_Sys_HeartMax_Up*|*SE_Sys_MagicRecover*", 100 },
    { HOS_PAD_SPEAKER_ONLY, "Player", "*SE_Sys_HeartAlert*", 100 },
    { HOS_PAD_SPEAKER_ONLY, "Weapon_FishingRod|Weapon_Lure|Weapon_SinkingLure", "*", 100 },
    { HOS_PAD_SPEAKER_ONLY, "Animal_Fish_*", "*Bite*|*Hooking*", 100 },
    { HOS_PAD_SPEAKER_ONLY, "Weapon_Bottle_*", "*", 100 },
    { HOS_PAD_SPEAKER_BOTH, "Item_*|Weapon_Range_*", "*", 100 },                             /* (what is held and shot with) */
    { HOS_PAD_SPEAKER_ONLY, INTERFACE, "*SE_Sys_*|*SE_UI_*", 100 },                          /* (the menus) */
};
#define NROUTES ((int)(sizeof route_def / sizeof route_def[0]))

static int wildcard(const char *p, const char *s) {
    if (!*p) return !*s;
    if (*p == '*') {
        while (*p == '*') p++;
        if (!*p) return 1;
        for (; *s; s++) if (wildcard(p, s)) return 1;
        return 0;
    }
    if (!*s) return 0;
    if (*p == '?' || *p == *s) return wildcard(p + 1, s + 1);
    return 0;
}
/* pattern: alternatives separated by '|', each matched whole ("*" any run, "?" one character) */
static int pat_match(const char *pat, const char *s) {
    char one[256];
    while (*pat) {
        const char *bar = strchr(pat, '|');
        const size_t n = bar ? (size_t)(bar - pat) : strlen(pat);
        if (n < sizeof one) {
            memcpy(one, pat, n), one[n] = 0;
            if (wildcard(one, s)) return 1;
        }
        if (!bar) break;
        pat = bar + 1;
    }
    return 0;
}

/* the route whose archive and asset patterns match (1 to NROUTES), regardless of its row's mode; 0 none */
int hos_ps5_route_of(const char *archive, const char *asset) {
    for (int i = 0; i < NROUTES; i++)
        if (pat_match(route_def[i].archive, archive) && pat_match(route_def[i].asset, asset)) return i + 1;
    return 0;
}
int hos_ps5_route_wants(const char *archive) {
    for (int i = 0; i < NROUTES; i++)
        if (pat_match(route_def[i].archive, archive)) return 1;
    return 0;
}
/* Where a route is heard now. The menu's Controller speaker: 1 as the table has it, 2 the TV plays all of them too */
int hos_ps5_route_mode(int route) {
    if (route < 1 || route > NROUTES) return HOS_PAD_SPEAKER_OFF;
    const int row = hos_pad_speaker_row();
    return !row ? HOS_PAD_SPEAKER_OFF : row >= 2 ? HOS_PAD_SPEAKER_BOTH : route_def[route - 1].mode;
}
int hos_ps5_route_rumble(int route) {
    if (route < 1 || route > NROUTES) return 100;
    return route_def[route - 1].rumble;
}

/* ---- the game's zstd dictionary (Pack/ZsDic.pack.zs: a SARC in a plain frame) and .zs files (host/zs.c upstream) ---- */
typedef struct { unsigned id; ZSTD_DDict *dict; char name[48]; } ZsDict;
static ZsDict zs_dicts[16];
static int zs_ndicts, zs_tried;

static uint32_t rd16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t rd32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint8_t *zs_decode(const uint8_t *z, size_t zn, size_t *n, size_t limit, const ZSTD_DDict *dict) {
    const unsigned long long raw = ZSTD_getFrameContentSize(z, zn);
    if (raw == ZSTD_CONTENTSIZE_ERROR || raw == ZSTD_CONTENTSIZE_UNKNOWN || raw > limit) return NULL;
    uint8_t *d = (uint8_t *)malloc((size_t)raw + 1);
    ZSTD_DCtx *ctx = d ? ZSTD_createDCtx() : NULL;
    size_t got = 0;
    if (ctx) got = dict ? ZSTD_decompress_usingDDict(ctx, d, (size_t)raw, z, zn, dict) : ZSTD_decompressDCtx(ctx, d, (size_t)raw, z, zn);
    if (ctx) ZSTD_freeDCtx(ctx);
    if (!ctx || ZSTD_isError(got) || got != raw) { free(d); return NULL; }
    d[raw] = 0;
    *n = (size_t)raw;
    return d;
}
static uint8_t *romfs_read(const char *rel, size_t *n, size_t limit) {
    char path[512];
    snprintf(path, sizeof path, "%s/%s", NUP_ROMFS_ROOT, rel);
    const int64_t h = nup_romfs_open_file(path);
    if (h < 0) return NULL;
    const uint64_t sz = nup_romfs_size(h);
    uint8_t *b = sz <= limit ? (uint8_t *)malloc((size_t)sz + 1) : NULL;
    if (b && nup_romfs_pread(h, b, (size_t)sz, 0) != (int64_t)sz) { free(b); b = NULL; }
    nup_romfs_close(h);
    if (b) b[sz] = 0, *n = (size_t)sz;
    return b;
}
static int zs_dicts_from_sarc(const uint8_t *p, size_t n) {
    if (n < 0x14 || memcmp(p, "SARC", 4) || rd16(p + 6) != 0xfeff) return 0;
    const size_t head = rd16(p + 4), data = rd32(p + 12);
    if (head + 12 > n || memcmp(p + head, "SFAT", 4) || data > n) return 0;
    const size_t count = rd16(p + head + 6), nodes = head + rd16(p + head + 4), names = nodes + count * 16 + 8;
    for (size_t i = 0; i < count && nodes + i * 16 + 16 <= n && zs_ndicts < (int)(sizeof zs_dicts / sizeof *zs_dicts); i++) {
        const uint8_t *e = p + nodes + i * 16;
        const uint32_t lo = rd32(e + 8), hi = rd32(e + 12);
        if (lo > hi || hi > n - data) continue;
        ZSTD_DDict *d = ZSTD_createDDict(p + data + lo, hi - lo);
        if (!d) continue;
        ZsDict *k = &zs_dicts[zs_ndicts++];
        *k = (ZsDict){ZSTD_getDictID_fromDict(p + data + lo, hi - lo), d, {0}};
        const size_t at = names + 4 * (size_t)(rd32(e + 4) & 0xffffff);
        if (at < n && memchr(p + at, 0, n - at) && strlen((const char *)p + at) < sizeof k->name)
            strcpy(k->name, (const char *)p + at);
    }
    return 1;
}
static void zs_dicts_read(void) {
    if (zs_tried) return;
    zs_tried = 1;
    size_t zn = 0, n = 0;
    uint8_t *z = romfs_read("Pack/ZsDic.pack.zs", &zn, 1u << 30), *p = z ? zs_decode(z, zn, &n, 64u << 20, NULL) : NULL;
    free(z);
    if (!p || !zs_dicts_from_sarc(p, n)) hos_log("audio: no zstd dictionaries (Pack/ZsDic.pack.zs)");
    else hos_log("audio: %d zstd dictionaries from Pack/ZsDic.pack.zs", zs_ndicts);
    free(p);
}
static uint8_t *zs_decode_named(const uint8_t *z, size_t zn, size_t *n, size_t limit, const char *named) {
    zs_dicts_read();
    const unsigned id = ZSTD_getDictID_fromFrame(z, zn);
    const ZSTD_DDict *dict = NULL;
    for (int i = 0; id && i < zs_ndicts; i++) if (zs_dicts[i].id == id) { dict = zs_dicts[i].dict; break; }
    if (dict) return zs_decode(z, zn, n, limit, dict);
    if (!id && named)
        for (int i = 0; i < zs_ndicts; i++) if (!strcmp(zs_dicts[i].name, named)) { dict = zs_dicts[i].dict; break; }
    return zs_decode(z, zn, n, limit, dict);
}

/* ---- the table and its loading ---- */
enum { AS_MAX_FILE = 64 << 20 };
static AudioSourceTable *as_table;
static SRWLOCK as_lock = SRWLOCK_INIT;
static volatile LONG as_ready, as_loading;
static volatile LONG64 as_generation;

static int as_on(void) { return !getenv("HOS_AUDIO_SOURCE") || env_on("HOS_AUDIO_SOURCE"); }

void hos_audio_source_load(void) {
    if (!as_on()) return;
    AudioSourceTable *table = (AudioSourceTable *)calloc(1, sizeof *table);
    if (!table) return;
    int files = 0, failed = 0, seen = 0, per[NROUTES + 1] = {0};
    int dir = 0; uint64_t dsize = 0;
    const int64_t node = nup_romfs_find(NUP_ROMFS_ROOT "/Sound/Resource", &dir, &dsize);
    if (node >= 0 && dir) {
        uint32_t cursor = 0;
        const char *name; size_t len; int is_dir; uint64_t size;
        while (nup_romfs_dir_next(node, &cursor, &name, &len, &is_dir, &size) && seen < 4096) {
            seen++;
            if (is_dir || len <= 8 || len >= 200 || memcmp(name + len - 8, ".bars.zs", 8)) continue;
            char archive[200];
            memcpy(archive, name, len - 8), archive[len - 8] = 0;
            if (!hos_ps5_route_wants(archive)) continue;
            char rel[256];
            snprintf(rel, sizeof rel, "Sound/Resource/%.*s", (int)len, name);
            size_t bn = 0;
            uint8_t *bars = romfs_read(rel, &bn, AS_MAX_FILE);
            uint8_t *raw = bars ? zs_decode_named(bars, bn, &bn, AS_MAX_FILE, "zs.zsdic") : NULL;
            free(bars);
            const int add = raw ? audio_source_add_bars(table, archive, raw, bn, hos_ps5_route_of) : -1;
            if (add < 0) {
                if (failed++ < 6)
                    hos_log("audio: %s is not read as a sound archive (%s): its sounds stay on the game's output", archive,
                            raw ? "its table" : "not unpacked");
            } else files++;
            free(raw);
        }
    }
    for (int i = 0; i < AUDIO_SOURCE_SLOTS; i++) if (table->cls[i] && table->cls[i] <= NROUTES) per[table->cls[i]]++;
    char line[512];
    int at = 0;
    for (int r = 1; r <= NROUTES && at < 440; r++)
        if (per[r]) at += snprintf(line + at, sizeof line - (size_t)at, "%s%d: %d", at ? ", " : "", r, per[r]);
    if (!at) strcpy(line, "none");
    hos_log("audio: %d sounds routed from %d archives (routes %s)%s", table->count, files, line,
            table->full ? "; the table is full, some are left out" : "");
    if (failed) hos_log("audio: %d sound archives failed to read", failed);
    AcquireSRWLockExclusive(&as_lock);
    AudioSourceTable *old = as_table;
    as_table = table;
    ReleaseSRWLockExclusive(&as_lock);
    free(old);
    InterlockedExchange64(&as_generation, 1);
    InterlockedExchange(&as_ready, 1);
}
static DWORD WINAPI as_load_thread(void *unused) {
    (void)unused;
    hos_audio_source_load();
    InterlockedExchange(&as_loading, 0);
    return 0;
}
void hos_audio_source_load_async(void) {
    if (!as_on()) return;
    if (as_ready) return;
    if (InterlockedCompareExchange(&as_loading, 1, 0)) return;
    HANDLE thread = CreateThread(NULL, 0, as_load_thread, NULL, 0, NULL);
    if (thread) CloseHandle(thread);
    else InterlockedExchange(&as_loading, 0);
}
int hos_audio_source_ready(void) { return InterlockedCompareExchange(&as_ready, 0, 0) != 0; }
int hos_audio_source_trace(void) { return env_on("HOS_AUDIO_SOURCE_TRACE"); }
static int as_route(uint32_t crc) {
    AcquireSRWLockShared(&as_lock);
    const int route = as_table ? audio_source_get(as_table, crc) : AUDIO_SOURCE_NONE;
    ReleaseSRWLockShared(&as_lock);
    return route;
}

/* ---- a wave buffer's asset (as upstream host/audio_source.c) ---- */
enum { KNOWN = 512 };
static struct { uint64_t data; uint32_t back, crc; } known[KNOWN];
static unsigned known_slot(uint64_t data) { return (unsigned)(((data >> 6) * 0x9E3779B97F4A7C15ull) >> 55) & (KNOWN - 1); }
static void known_channels(uint64_t data, size_t back, uint32_t crc) {
    const uint8_t *h = (const uint8_t *)GP(data - back);
    const unsigned channels = audio_source_u16(h + BWAV_CHANNELS);
    for (unsigned ch = 0; ch < channels; ch++) {
        const uint32_t off = audio_source_u32(h + BWAV_HEADER + ch * BWAV_CHANNEL + BWAV_CHANNEL_SAMPLES);
        if (off < BWAV_ALIGN * 2) continue;
        const uint64_t start = data - back + off;
        const unsigned s = known_slot(start);
        known[s].data = start, known[s].back = off, known[s].crc = crc;
    }
}
int hos_audio_source_of(uint64_t data, uint32_t *crc) {
    if (!hos_audio_source_ready() || !data) return -1;
    const unsigned slot = known_slot(data);
    const int no_header = known[slot].data == data && !known[slot].back;
    if (known[slot].data == data && known[slot].back) {
        const uint64_t at = data - known[slot].back;
        if (data >= known[slot].back && hos_mem_region(at, BWAV_HEADER)) {
            const uint8_t *h = (const uint8_t *)GP(at);
            if (audio_source_is_bwav(h, known[slot].back) && audio_source_u32(h + BWAV_CRC) == known[slot].crc) {
                *crc = known[slot].crc;
                return as_route(*crc);
            }
        }
        known[slot].data = 0;
    }
    size_t before = BWAV_FIRST_MAX;
    while (before >= BWAV_ALIGN * 2 && (data < before || !hos_mem_region(data - before, before))) before -= BWAV_ALIGN;
    size_t back = before >= BWAV_ALIGN * 2 ? audio_source_find_back((const uint8_t *)GP(data), before, crc) : 0;
    if (!back && !no_header) {
        before = BWAV_MAX_BEFORE;
        while (before >= BWAV_ALIGN * 2 && (data < before || !hos_mem_region(data - before, before))) before >>= 1;
        if (before >= BWAV_ALIGN * 2) back = audio_source_find_back((const uint8_t *)GP(data), before, crc);
        if (!back) known[slot].data = data, known[slot].back = 0;
    }
    if (!back) return -1;
    known_channels(data, back, *crc);
    return as_route(*crc);
}
