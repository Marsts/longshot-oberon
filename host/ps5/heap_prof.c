/* (base PS5) The heap by caller: what holds the title heap, sampled.

   klog_6 (the first forest, the tree dungeon, the open field): the heap went from 0.9 GB at the start to 3.0 GB, and in the field it was the
   only thing that grew (guest pages flat at 6.66 GB): about 0.6-2 MB stayed behind for each pipeline compiled in play, against
   ~160 KB for each one the start read from the cache, ~96% of it in blocks still in use. What holds them is the question this
   answers.

   Every allocation the title makes goes through the platform heap's wraps (PS5_Vulkan tools/radv-link.sh: --wrap=malloc and
   its family; ps5platform/heap.h). ps5/tools/link.sh renames the platform's wraps ps5w_* (heap_wrap.o, out of
   libps5platform.a) and these stand in front of them: each passes the call on unchanged, and, one allocation in about every
   HOS_PS5_HEAP_PROF_KB (1024) KB a thread allocates, records who asked (the caller's stack, _Unwind_Backtrace, 10 frames) and
   keeps the pointer in a table, so that its free takes it out again. A sample stands for max(its size, the interval) bytes,
   so the live total per caller estimates what that caller holds now. Every HOS_PS5_HEAP_PROF_SEC (60) s klog gets the 12
   callers holding the most, their growth since the last report and what they allocated in all; the addresses are offsets
   into work/ps5/link/llvm-pie.elf, which ps5/tools/heap_sites.py turns into function names.
   HOS_PS5_HEAP_PROF=0: off (the wraps then cost a load and a branch). */
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unwind.h>

#include <ps5platform/heap.h>
#include <ps5platform/kernel.h>
#include <ps5platform/shm.h>

int sceKernelUsleep(unsigned microseconds);
void hos_ps5_klog_now(const char *fmt, ...);
uintptr_t hos_ps5_exe_base(void);

/* the platform's own wraps, renamed by ps5/tools/link.sh */
void *ps5w_malloc(size_t n);
void *ps5w_calloc(size_t count, size_t n);
void *ps5w_realloc(void *p, size_t n);
void ps5w_free(void *p);
int ps5w_posix_memalign(void **out, size_t alignment, size_t n);
void *ps5w_aligned_alloc(size_t alignment, size_t n);
void *ps5w_memalign(size_t alignment, size_t n);
size_t ps5w_malloc_usable_size(void *p);
void *ps5w_reallocf(void *p, size_t n);
void *ps5w_reallocarray(void *p, size_t count, size_t n);
ssize_t ps5w_getline(char **line, size_t *cap, FILE *f);
ssize_t ps5w_getdelim(char **line, size_t *cap, int delim, FILE *f);

/* (the renderer's own counts, added to each report: gpu/vk/vk_main.cpp) */
void (*hos_ps5_heap_extra)(void);

#define SLOT_BITS 16
#define SLOTS (1u << SLOT_BITS)
#define PROBE 24
#define SITES 4096
#define DEPTH 10
#define TOP 12
#define SLOT_TOMB ((uintptr_t)1)
#define SLOT_BUSY ((uintptr_t)2)
#define NO_SITE 0xffffffffu

static int prof_on;
static uint64_t interval = 1u << 20;
static int64_t live_samples;   /* (none: a free need not look) */
static uint64_t dropped_slots, dropped_sites, samples_all;

static uintptr_t slot_ptr[SLOTS];
static uint32_t slot_site[SLOTS];
static uint64_t slot_w[SLOTS];

struct site {
    uint64_t hash;
    uintptr_t pc[DEPTH];
    int64_t live;
    uint64_t made;
    uint32_t samples;
    uint8_t depth, used;
    uint64_t maxn;   /* (HF1) the largest request sampled for it */
};
static struct site sites[SITES];
static int64_t last_live[SITES];
static uint64_t last_made[SITES];   /* (HF1) */
/* (2026-11-26, HF1) every allocation by size class, not sampled: count and bytes since the last report (under 1 KB, 16 KB,
   256 KB, 4 MB, larger). The heap is dlmalloc mspaces that give back only an arena's free top and whole free segments, so
   blocks made and freed between long-lived ones leave holes held mapped: 46.log, 180 -> 480 MiB mapped but free */
#define CLASSES 5
static uint64_t class_n[CLASSES], class_bytes[CLASSES];
static inline int class_of(size_t n) { return n < 1024 ? 0 : n < (16u << 10) ? 1 : n < (256u << 10) ? 2 : n < (4u << 20) ? 3 : 4; }
static int site_lock;
static unsigned sites_n;

/* (no thread-local state here: on the console a __thread variable is emulated (__emutls_get_address), and its first use on a
   thread allocates, which re-entered these wraps without end (klog_7: the main thread's stack used up at the start). One
   countdown for the whole title, and one sample taken at a time: an allocation made while one is taken (the unwinder's own,
   or another thread's) is not sampled) */
static int64_t g_left = 1 << 20;
static int g_sampling;
static uint64_t g_rng = 0x9E3779B97F4A7C15ull;

static uint32_t slot_of(const void *p) {
    return (uint32_t)((((uintptr_t)p >> 4) * 0x9E3779B97F4A7C15ull) >> (64 - SLOT_BITS));
}
/* the next interval, 0.5 to 1.5 of it (a fixed one would keep landing on the same allocations of a repeating pattern) */
static int64_t next_interval(void) {   /* (under g_sampling) */
    g_rng ^= g_rng << 13, g_rng ^= g_rng >> 7, g_rng ^= g_rng << 17;
    return (int64_t)(interval / 2 + g_rng % (interval + 1));
}

struct bt { uintptr_t *pc; int n, skip; };
static _Unwind_Reason_Code bt_frame(struct _Unwind_Context *c, void *arg) {
    struct bt *b = arg;
    const uintptr_t ip = (uintptr_t)_Unwind_GetIP(c);
    if (!ip) return _URC_END_OF_STACK;
    if (b->skip > 0) return b->skip--, _URC_NO_REASON;
    b->pc[b->n++] = ip;
    return b->n >= DEPTH ? _URC_END_OF_STACK : _URC_NO_REASON;
}
/* (skips itself, note_alloc and the wrap: the first frame is whoever called malloc, operator new, calloc...) */
static __attribute__((noinline)) int capture(uintptr_t *pc) {
    struct bt b = {pc, 0, 3};
    _Unwind_Backtrace(bt_frame, &b);
    return b.n;
}

static void lock_sites(void) {
    while (__atomic_exchange_n(&site_lock, 1, __ATOMIC_ACQUIRE)) sceKernelUsleep(0);
}
static void unlock_sites(void) { __atomic_store_n(&site_lock, 0, __ATOMIC_RELEASE); }

static uint32_t site_for(const uintptr_t *pc, int depth) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (int i = 0; i < depth; i++) h = (h ^ pc[i]) * 0x100000001b3ull;
    h ^= (uint64_t)depth;
    lock_sites();
    uint32_t at = (uint32_t)(h % SITES), found = NO_SITE;
    for (unsigned i = 0; i < SITES; i++, at = (at + 1) % SITES) {
        struct site *s = &sites[at];
        if (!s->used) {
            if (sites_n >= SITES * 3 / 4) break;   /* (full enough: further callers are counted as dropped) */
            s->hash = h, s->depth = (uint8_t)depth, s->used = 1;
            memcpy(s->pc, pc, sizeof *pc * (size_t)depth);
            sites_n++;
            found = at;
            break;
        }
        if (s->hash == h && s->depth == depth && !memcmp(s->pc, pc, sizeof *pc * (size_t)depth)) {
            found = at;
            break;
        }
    }
    unlock_sites();
    return found;
}

static int slot_put(void *p, uint32_t site, uint64_t w) {
    const uint32_t h = slot_of(p);
    for (uint32_t i = 0; i < PROBE; i++) {
        const uint32_t at = (h + i) & (SLOTS - 1);
        uintptr_t v = __atomic_load_n(&slot_ptr[at], __ATOMIC_ACQUIRE);
        if ((v == 0 || v == SLOT_TOMB) &&
            __atomic_compare_exchange_n(&slot_ptr[at], &v, SLOT_BUSY, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) {
            slot_site[at] = site, slot_w[at] = w;
            __atomic_store_n(&slot_ptr[at], (uintptr_t)p, __ATOMIC_RELEASE);
            return 1;
        }
    }
    return 0;
}

static __attribute__((noinline)) void note_alloc(void *p, size_t n) {
    if (!p || !__atomic_load_n(&prof_on, __ATOMIC_RELAXED)) return;
    {
        const int c = class_of(n);
        __atomic_fetch_add(&class_n[c], 1, __ATOMIC_RELAXED);
        __atomic_fetch_add(&class_bytes[c], (uint64_t)n, __ATOMIC_RELAXED);
    }
    if (__atomic_sub_fetch(&g_left, (int64_t)n, __ATOMIC_RELAXED) > 0) return;
    /* (a sample under way, on this thread (the unwinder's own allocation) or another: this one is not taken) */
    if (__atomic_exchange_n(&g_sampling, 1, __ATOMIC_ACQUIRE)) return;
    __atomic_store_n(&g_left, next_interval(), __ATOMIC_RELAXED);
    const uint64_t w = n >= interval ? n : interval;
    uintptr_t pc[DEPTH];
    const int depth = capture(pc);
    const uint32_t s = depth ? site_for(pc, depth) : NO_SITE;
    __atomic_fetch_add(&samples_all, 1, __ATOMIC_RELAXED);
    if (s == NO_SITE) {
        __atomic_fetch_add(&dropped_sites, 1, __ATOMIC_RELAXED);
    } else {
        __atomic_fetch_add(&sites[s].made, w, __ATOMIC_RELAXED);
        __atomic_fetch_add(&sites[s].samples, 1, __ATOMIC_RELAXED);
        {
            uint64_t m = __atomic_load_n(&sites[s].maxn, __ATOMIC_RELAXED);
            while (n > m && !__atomic_compare_exchange_n(&sites[s].maxn, &m, (uint64_t)n, 1, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {}
        }
        if (slot_put(p, s, w)) {
            __atomic_fetch_add(&sites[s].live, (int64_t)w, __ATOMIC_RELAXED);
            __atomic_fetch_add(&live_samples, 1, __ATOMIC_RELAXED);
        } else {
            __atomic_fetch_add(&dropped_slots, 1, __ATOMIC_RELAXED);
        }
    }
    __atomic_store_n(&g_sampling, 0, __ATOMIC_RELEASE);
}

static void note_free(void *p) {
    if (!p || !__atomic_load_n(&live_samples, __ATOMIC_RELAXED)) return;
    const uint32_t h = slot_of(p);
    for (uint32_t i = 0; i < PROBE; i++) {
        const uint32_t at = (h + i) & (SLOTS - 1);
        uintptr_t v = __atomic_load_n(&slot_ptr[at], __ATOMIC_ACQUIRE);
        if (v == 0) return;
        if (v != (uintptr_t)p) continue;
        if (__atomic_compare_exchange_n(&slot_ptr[at], &v, SLOT_TOMB, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) {
            __atomic_fetch_sub(&sites[slot_site[at]].live, (int64_t)slot_w[at], __ATOMIC_RELAXED);
            __atomic_fetch_sub(&live_samples, 1, __ATOMIC_RELAXED);
        }
        return;
    }
}

/* ---- (2026-12-17, BIGHEAP1) blocks of 16 KB to 1 MB in a heap of their own ----
   The platform heap is dlmalloc: it gives back an arena's free top and segments with nothing in them, so one small block that stays
   keeps the megabytes around it. The start reads and compiles 12,000 pipelines, 240,000 blocks of 16-256 KB (15 GB) made and freed
   between the small ones that stay: 377 MB were mapped with nothing in them before play began, and never came back (test23.log: 1298
   MB mapped, 920 in use, after an hour of areas 1884 and 1396). Those blocks come from here now: 2 MB chunks of direct memory, each
   cut into pages of 4 KB by a bitmap, the lowest chunk with room first; a chunk with nothing left in it goes back to the title's pool
   at the trim after next (every 10 s), at once when the memory guard asks. Anything refused here goes to the platform heap as before.
   On from hos_ps5_heap_big_start (the switches are read by then); a block's address says whose it is, so frees need no switch.
   HOS_PS5_BIG_HEAP=0: off */
#define BIG_RANGE ((uintptr_t)3 << 30)
#define BIG_CHUNK ((size_t)2 << 20)
#define BIG_PAGE ((size_t)4096)
#define BIG_CPAGES ((unsigned)(BIG_CHUNK / BIG_PAGE))
#define BIG_CHUNKS ((unsigned)(BIG_RANGE / BIG_CHUNK))
#define BIG_MIN ((size_t)16 << 10)
#define BIG_MAX ((size_t)1 << 20)
#define BIG_WORDS (BIG_CPAGES / 64)
#define BIG_SPARE 4u   /* (empty chunks kept for the next blocks) */
struct big_chunk {
    uint64_t used[BIG_WORDS];       /* (a bit a page) */
    uint16_t run[BIG_CPAGES];       /* (a block's pages, at its first) */
    int64_t phys;                   /* (-1: not mapped, -2: its range lost) */
    uint16_t free, fail;            /* (pages free; the fewest known not to fit since the last free in it) */
    uint8_t idle;                   /* (trims it was found empty at) */
};
static uintptr_t big_base;
static struct big_chunk *big_c;
static unsigned big_top;            /* (chunks ever mapped, the highest + 1) */
static int big_on;
static uint64_t big_mapped, big_in_use, big_refused, big_bad;
static pthread_mutex_t big_mu;

static inline int big_owns(const void *p) {
    const uintptr_t b = __atomic_load_n(&big_base, __ATOMIC_ACQUIRE);
    return b && (uintptr_t)p - b < BIG_RANGE;
}
/* n free pages in a row in a chunk: the first of them, or -1 */
static int big_find(const struct big_chunk *c, unsigned n) {
    unsigned at = 0;
    while (at + n <= BIG_CPAGES) {
        const uint64_t w = ~c->used[at / 64] >> (at % 64);   /* (free pages from here on, in this word) */
        if (!w) { at = (at / 64 + 1) * 64; continue; }
        at += (unsigned)__builtin_ctzll(w);
        unsigned k = 0;                                      /* (how far it stays free) */
        while (k < n && at + k < BIG_CPAGES) {
            const unsigned b = (at + k) % 64;
            const uint64_t u = c->used[(at + k) / 64] >> b;
            if (u) { k += (unsigned)__builtin_ctzll(u); break; }
            k += 64 - b;
        }
        if (k >= n && at + n <= BIG_CPAGES) return (int)at;
        at += k + 1;
    }
    return -1;
}
static void big_mark(struct big_chunk *c, unsigned at, unsigned n, int on) {
    while (n) {
        const unsigned b = at % 64, k = n < 64 - b ? n : 64 - b;
        const uint64_t m = (k == 64 ? ~0ull : ((1ull << k) - 1)) << b;
        if (on) c->used[at / 64] |= m;
        else c->used[at / 64] &= ~m;
        at += k, n -= k;
    }
}
extern uint64_t hos_ps5_direct_own;   /* (2026-12-28, ROOM1: host/ps5/win32_ps5.c, the title's own direct memory, counted as it is taken and given back) */
#define OWN(n) __atomic_fetch_add(&hos_ps5_direct_own, (uint64_t)(n), __ATOMIC_RELAXED)
static int big_map(unsigned i) {   /* (big_mu held) */
    struct big_chunk *c = &big_c[i];
    int64_t phys = 0;
    if (sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), BIG_CHUNK, BIG_CHUNK, PS5_KERNEL_DIRECT_TYPE_CPU, &phys) &&
        sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), BIG_CHUNK, 64u << 10, PS5_KERNEL_DIRECT_TYPE_CPU, &phys))
        return 0;
    void *const want = (void *)(big_base + (uintptr_t)i * BIG_CHUNK);
    void *at = want;
    if (sceKernelMapDirectMemory(&at, BIG_CHUNK, PS5_KERNEL_PROT_CPU_READ | PS5_KERNEL_PROT_CPU_WRITE, PS5_KERNEL_MAP_FIXED, phys,
                                 64u << 10) || at != want) {
        sceKernelReleaseDirectMemory(phys, BIG_CHUNK);
        return 0;
    }
    OWN(BIG_CHUNK);
    memset(c->used, 0, sizeof c->used);
    c->phys = phys, c->free = BIG_CPAGES, c->fail = BIG_CPAGES + 1, c->idle = 0;
    if (i >= big_top) big_top = i + 1;
    big_mapped += BIG_CHUNK;
    return 1;
}
static void *big_alloc(size_t bytes) {
    const unsigned n = (unsigned)((bytes + BIG_PAGE - 1) / BIG_PAGE);
    void *p = NULL;
    pthread_mutex_lock(&big_mu);
    int hole = -1;
    for (unsigned i = 0; i <= big_top && i < BIG_CHUNKS && !p; i++) {
        struct big_chunk *c = &big_c[i];
        if (c->phys < 0) {
            if (c->phys == -1 && hole < 0) hole = (int)i;
            continue;
        }
        if (c->free < n || c->fail <= n) continue;
        const int at = big_find(c, n);
        if (at < 0) { c->fail = (uint16_t)n; continue; }
        p = (void *)(big_base + (uintptr_t)i * BIG_CHUNK + (uintptr_t)at * BIG_PAGE);
        big_mark(c, (unsigned)at, n, 1), c->run[at] = (uint16_t)n, c->free -= (uint16_t)n, c->idle = 0;
    }
    if (!p && hole >= 0 && big_map((unsigned)hole)) {
        struct big_chunk *c = &big_c[hole];
        p = (void *)(big_base + (uintptr_t)hole * BIG_CHUNK);
        big_mark(c, 0, n, 1), c->run[0] = (uint16_t)n, c->free -= (uint16_t)n;
    }
    if (p) big_in_use += (uint64_t)n * BIG_PAGE;
    else big_refused++;
    pthread_mutex_unlock(&big_mu);
    return p;
}
/* a block's chunk and first page; its pages, 0 when the address is no block's */
static unsigned big_at(const void *p, struct big_chunk **c, unsigned *at) {
    const uintptr_t o = (uintptr_t)p - big_base;
    *c = &big_c[o / BIG_CHUNK], *at = (unsigned)(o % BIG_CHUNK / BIG_PAGE);
    return o % BIG_PAGE || (*c)->phys < 0 ? 0 : (*c)->run[*at];
}
static void big_free(void *p) {
    struct big_chunk *c;
    unsigned at;
    pthread_mutex_lock(&big_mu);
    const unsigned n = big_at(p, &c, &at);
    if (n) {
        big_mark(c, at, n, 0), c->run[at] = 0, c->free += (uint16_t)n, c->fail = BIG_CPAGES + 1;
        big_in_use -= (uint64_t)n * BIG_PAGE;
    } else big_bad++;
    pthread_mutex_unlock(&big_mu);
}
static size_t big_size(const void *p) {   /* (the caller's own block: nobody else changes its size) */
    struct big_chunk *c;
    unsigned at;
    return (size_t)big_at(p, &c, &at) * BIG_PAGE;
}
static inline int big_wants(size_t n) { return n >= BIG_MIN && n <= BIG_MAX && __atomic_load_n(&big_on, __ATOMIC_ACQUIRE); }
/* empty chunks back to the title's pool: those found empty at two trims, past BIG_SPARE; now: all of them */
void hos_ps5_heap_trim_all(int now) {
    ps5_heap_trim();
    if (!__atomic_load_n(&big_base, __ATOMIC_ACQUIRE)) return;
    unsigned spare = 0;
    for (unsigned i = 0; i < big_top; i++) {
        pthread_mutex_lock(&big_mu);   /* (a chunk at a time: an allocation waits for one unmapping at most) */
        struct big_chunk *c = &big_c[i];
        if (c->phys >= 0 && c->free == BIG_CPAGES && (now || (spare++ >= BIG_SPARE && ++c->idle >= 2))) {
            void *const want = (void *)(big_base + (uintptr_t)i * BIG_CHUNK);
            void *at = want;
            const int64_t phys = c->phys;
            if (sceKernelMunmap(want, BIG_CHUNK) == 0) {
                c->phys = sceKernelReserveVirtualRange(&at, BIG_CHUNK, PS5_KERNEL_MAP_FIXED, 64u << 10) == 0 && at == want ? -1 : -2;
                sceKernelReleaseDirectMemory(phys, BIG_CHUNK);
                OWN(-(int64_t)BIG_CHUNK);
                big_mapped -= BIG_CHUNK;
            }
        }
        pthread_mutex_unlock(&big_mu);
    }
}
static int seg_lines;   /* (HP2M, below) */
void hos_ps5_heap_big_start(void) {
    const char *l = getenv("HOS_PS5_HEAP_LINES");
    seg_lines = !(l && *l == '0');
    const char *e = getenv("HOS_PS5_BIG_HEAP");
    if (e && *e == '0') return;
    void *base = NULL;
    big_c = ps5w_calloc(BIG_CHUNKS, sizeof *big_c);
    if (!big_c || pthread_mutex_init(&big_mu, NULL) != 0 || ps5_vrange_reserve(BIG_RANGE, NULL, BIG_CHUNK, &base) != 0 || !base) {
        hos_ps5_klog_now("[ps5] large blocks' heap: off (its range not reserved)");
        return;
    }
    for (unsigned i = 0; i < BIG_CHUNKS; i++) big_c[i].phys = -1;
    __atomic_store_n(&big_base, (uintptr_t)base, __ATOMIC_RELEASE);
    __atomic_store_n(&big_on, 1, __ATOMIC_RELEASE);
    hos_ps5_klog_now("[ps5] large blocks' heap: on, 16 KB to 1 MB, apart from the small ones (BIGHEAP1, HOS_PS5_BIG_HEAP=0: off)");
}

/* ---- (2026-12-23, TURBO10 / HP2M) the platform heap's segments on 2 MB lines ----
   The platform heap asks for its memory 2 MB and its multiples at a time and put each piece 64 KB past the end of the last, from direct memory on a line of 64 KB: the
   processor's tables then hold it by its small pages. MP1 measured what that costs here: a look at a line nothing could guess takes 171 ns so and 146 on a line of
   2 MB (of 512 MB; 155 and 141 of 64 MB). In play that is 600 to 720 MB of the renderer's and the driver's own data. Each piece starts on a 2 MB line now, in the
   range and in memory both; nothing is larger than it was. The heap's own calls come here (ps5/tools/link.sh: --wrap); its range, its arenas and its blocks stay the
   platform's. HOS_PS5_HEAP_LINES=0: placed as before (from where the switches are read on) */
int ps5p_allocate_direct(size_t bytes, int64_t *phys);
void *__real_ps5p_heap_map(size_t bytes);
int __real_ps5p_heap_unmap(void *at, size_t bytes);
void __real_ps5_heap_stats(struct ps5_heap_stats *stats);
#define SEG_LINE ((uintptr_t)2 << 20)
#define SEG_UNIT ((uintptr_t)64 << 10)
#define SEGS 4096u
static struct heap_seg { uintptr_t at; size_t size; int64_t phys; } heap_seg[SEGS];   /* (by address) */
static unsigned seg_n, seg_whose;          /* (seg_whose: 0 not asked yet, 1 here, 2 the platform's: its range is not known) */
static uintptr_t seg_lo, seg_hi;
static size_t seg_mapped, seg_peak;
static int seg_lines = 1;
static pthread_mutex_t seg_mu = PTHREAD_MUTEX_INITIALIZER;
void *__wrap_ps5p_heap_map(size_t bytes) {
    void *const none = (void *)(intptr_t)-1;   /* (dlmalloc's MFAIL) */
    pthread_mutex_lock(&seg_mu);
    if (!seg_whose) {   /* (the first arena's first piece: the range is there and no arena is, so the platform's count takes no lock of theirs) */
        struct ps5_heap_stats st;
        memset(&st, 0, sizeof st);
        __real_ps5_heap_stats(&st);
        seg_lo = st.range_base, seg_hi = st.range_base + st.range_bytes;
        seg_whose = st.range_bytes && !st.segments ? 1 : 2;
    }
    if (seg_whose != 1) {
        pthread_mutex_unlock(&seg_mu);
        return __real_ps5p_heap_map(bytes);
    }
    void *made = none;
    bytes = (bytes + SEG_UNIT - 1) & ~(size_t)(SEG_UNIT - 1);
    if (bytes && seg_n < SEGS) {
        const uintptr_t line = seg_lines && bytes >= SEG_LINE ? SEG_LINE : SEG_UNIT;
        uintptr_t at = (seg_lo + line - 1) & ~(line - 1);
        unsigned i = 0;   /* (the first gap that holds it, a unit left free on each side) */
        for (; i < seg_n; i++) {
            if (heap_seg[i].at >= at + bytes + SEG_UNIT) break;
            const uintptr_t after = heap_seg[i].at + heap_seg[i].size + SEG_UNIT;
            if (after > at) at = (after + line - 1) & ~(line - 1);
        }
        int64_t phys = -1;
        if (at + bytes <= seg_hi && at + bytes > at &&
            ((line == SEG_LINE && sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), bytes, SEG_LINE, PS5_KERNEL_DIRECT_TYPE_CPU, &phys) == 0) ||
             ps5p_allocate_direct(bytes, &phys) == 0)) {
            void *to = (void *)at;
            if (sceKernelMapDirectMemory(&to, bytes, PS5_KERNEL_PROT_CPU_READ | PS5_KERNEL_PROT_CPU_WRITE, PS5_KERNEL_MAP_FIXED, phys, SEG_UNIT) == 0 &&
                to == (void *)at) {
                memmove(&heap_seg[i + 1], &heap_seg[i], (seg_n - i) * sizeof *heap_seg);
                heap_seg[i].at = at, heap_seg[i].size = bytes, heap_seg[i].phys = phys, seg_n++;
                seg_mapped += bytes, OWN(bytes);
                if (seg_mapped > seg_peak) seg_peak = seg_mapped;
                made = to;
            } else sceKernelReleaseDirectMemory(phys, bytes);
        }
    }
    pthread_mutex_unlock(&seg_mu);
    return made;
}
/* whole pieces only, one or some in a row that make up exactly these bytes, as the platform's: a part of one is kept (dlmalloc goes on with it) */
int __wrap_ps5p_heap_unmap(void *from, size_t bytes) {
    int r = -1;
    pthread_mutex_lock(&seg_mu);
    if (seg_whose != 1) {
        pthread_mutex_unlock(&seg_mu);
        return __real_ps5p_heap_unmap(from, bytes);
    }
    unsigned lo = 0, hi = seg_n;
    while (lo < hi) {
        const unsigned m = (lo + hi) / 2;
        if (heap_seg[m].at < (uintptr_t)from) lo = m + 1;
        else hi = m;
    }
    unsigned end = lo;
    size_t have = 0;
    while (end < seg_n && have < bytes && heap_seg[end].at == (uintptr_t)from + have) have += heap_seg[end++].size;
    if (bytes && end > lo && have == bytes) {
        for (unsigned i = lo; i < end; i++) {
            void *at = (void *)heap_seg[i].at;
            sceKernelMunmap(at, heap_seg[i].size);
            sceKernelReserveVirtualRange(&at, heap_seg[i].size, PS5_KERNEL_MAP_FIXED, 0x4000);
            sceKernelReleaseDirectMemory(heap_seg[i].phys, heap_seg[i].size);
            seg_mapped -= heap_seg[i].size, OWN(-(int64_t)heap_seg[i].size);
        }
        memmove(&heap_seg[lo], &heap_seg[end], (seg_n - end) * sizeof *heap_seg);
        seg_n -= end - lo;
        r = 0;
    }
    pthread_mutex_unlock(&seg_mu);
    return r;
}
void __wrap_ps5_heap_stats(struct ps5_heap_stats *st) {
    __real_ps5_heap_stats(st);
    if (__atomic_load_n(&seg_whose, __ATOMIC_RELAXED) == 1) st->mapped_bytes = seg_mapped, st->peak_bytes = seg_peak, st->segments = seg_n;
}
/* (how many of its pieces lie on a line in both, for the memory's report) */
unsigned hos_ps5_heap_on_lines(void) {
    unsigned n = 0;
    pthread_mutex_lock(&seg_mu);
    for (unsigned i = 0; i < seg_n; i++) n += heap_seg[i].size >= SEG_LINE && !((heap_seg[i].at ^ (uintptr_t)heap_seg[i].phys) & (SEG_LINE - 1));
    pthread_mutex_unlock(&seg_mu);
    return n;
}

/* ---- the wraps every malloc, free, operator new and delete of the title reaches (PS5_Vulkan tools/radv-link.sh) ---- */
void *__wrap_malloc(size_t n) {
    void *p = big_wants(n) ? big_alloc(n) : NULL;   /* (BIGHEAP1) */
    if (!p) p = ps5w_malloc(n);
    note_alloc(p, n);
    return p;
}
void *__wrap_calloc(size_t count, size_t n) {
    void *p = NULL;
    size_t all;
    if (!__builtin_mul_overflow(count, n, &all) && big_wants(all) && (p = big_alloc(all))) memset(p, 0, all);
    if (!p) p = ps5w_calloc(count, n);
    note_alloc(p, count * n);
    return p;
}
/* (BIGHEAP1) a block of the large heap, or one of the platform's growing into it */
static void *moved_realloc(void *old, size_t n) {
    const int big = big_owns(old);
    if (!big && !(old && big_wants(n) && ps5_heap_owns(old))) {
        void *p = !old && big_wants(n) ? big_alloc(n) : NULL;
        return p ? p : ps5w_realloc(old, n);
    }
    const size_t had = big ? big_size(old) : ps5w_malloc_usable_size(old);
    if (big && !n) return big_free(old), NULL;
    if (big && n <= had && n > had / 2) return old;
    if (!big && n <= had) return ps5w_realloc(old, n);
    void *p = big_wants(n) ? big_alloc(n) : NULL;
    if (!p) {
        if (!big) return ps5w_realloc(old, n);
        if (!(p = ps5w_malloc(n))) return NULL;
    }
    memcpy(p, old, had < n ? had : n);
    if (big) big_free(old);
    else ps5w_free(old);
    return p;
}
void *__wrap_realloc(void *old, size_t n) {
    void *p = moved_realloc(old, n);
    if (p || !n) note_free(old);   /* (refused: the old block is still the caller's) */
    note_alloc(p, n);
    return p;
}
void __wrap_free(void *p) {
    note_free(p);
    if (big_owns(p)) return big_free(p);
    ps5w_free(p);
}
int __wrap_posix_memalign(void **out, size_t alignment, size_t n) {
    int r = 0;
    void *const b = alignment >= sizeof(void *) && alignment <= BIG_PAGE && !(alignment & (alignment - 1)) && big_wants(n) ? big_alloc(n) : NULL;
    if (b) *out = b;
    else r = ps5w_posix_memalign(out, alignment, n);
    if (!r) note_alloc(*out, n);
    return r;
}
void *__wrap_aligned_alloc(size_t alignment, size_t n) {
    void *p = alignment <= BIG_PAGE && big_wants(n) ? big_alloc(n) : NULL;
    if (!p) p = ps5w_aligned_alloc(alignment, n);
    note_alloc(p, n);
    return p;
}
void *__wrap_memalign(size_t alignment, size_t n) {
    void *p = alignment <= BIG_PAGE && big_wants(n) ? big_alloc(n) : NULL;
    if (!p) p = ps5w_memalign(alignment, n);
    note_alloc(p, n);
    return p;
}
size_t __wrap_malloc_usable_size(void *p) { return big_owns(p) ? big_size(p) : ps5w_malloc_usable_size(p); }
void *__wrap_reallocf(void *old, size_t n) {
    void *p = moved_realloc(old, n);
    if (!p && old && n) {   /* (refused: the old block goes all the same) */
        if (big_owns(old)) big_free(old);
        else ps5w_free(old);
    }
    note_free(old);   /* (refused, reallocf frees it all the same) */
    note_alloc(p, n);
    return p;
}
void *__wrap_reallocarray(void *old, size_t count, size_t n) {
    size_t all;
    void *p = __builtin_mul_overflow(count, n, &all) ? (errno = ENOMEM, (void *)NULL) : moved_realloc(old, all);
    if (p) note_free(old), note_alloc(p, count * n);
    return p;
}
/* (BIGHEAP1) the platform's getline grows the caller's buffer itself: one of the large heap's goes over to the platform's first */
static void line_home(char **line, size_t *cap) {
    if (!line || !*line || !big_owns(*line)) return;
    const size_t had = big_size(*line);
    char *p = ps5w_malloc(had);
    if (p) memcpy(p, *line, had);
    big_free(*line);
    *line = p, *cap = p ? had : 0;
}
ssize_t __wrap_getline(char **line, size_t *cap, FILE *f) {
    line_home(line, cap);
    char *old = line ? *line : NULL;
    const ssize_t r = ps5w_getline(line, cap, f);
    if (line && *line != old) note_free(old);
    return r;
}
ssize_t __wrap_getdelim(char **line, size_t *cap, int delim, FILE *f) {
    line_home(line, cap);
    char *old = line ? *line : NULL;
    const ssize_t r = ps5w_getdelim(line, cap, delim, f);
    if (line && *line != old) note_free(old);
    return r;
}

/* ---- the report ---- */
static void *heap_report(void *arg) {
    const unsigned sec = (unsigned)(uintptr_t)arg;
    const uintptr_t base = hos_ps5_exe_base();
    for (;;) {
        sceKernelUsleep(sec * 1000000u);
        struct ps5_heap_stats st;
        memset(&st, 0, sizeof st);
        ps5_heap_stats(&st);
        {   /* (who has the title's memory, one line a minute) */
            extern uint64_t radv_ps5_allocated_bytes;
            uint64_t hos_ps5_direct_room(void), hos_ps5_guest_committed(void);
            void hos_ps5_room_walk_cost(uint32_t *ranges, uint32_t *us, uint32_t *us_most);
            uint32_t ranges, us, us_most;
            hos_ps5_room_walk_cost(&ranges, &us, &us_most);
            hos_ps5_klog_now("[ps5] memory: %llu MiB free; the game's pages %llu, the driver's buffers %llu; heap %llu mapped, %llu in "
                             "use; large blocks' heap %llu mapped, %llu in use (%llu refused, %llu bad frees; BIGHEAP1); the walk over it %.1f ms, %.1f at most, %u ranges (ROOM2)",
                             (unsigned long long)(hos_ps5_direct_room() >> 20), (unsigned long long)(hos_ps5_guest_committed() >> 20),
                             (unsigned long long)(__atomic_load_n(&radv_ps5_allocated_bytes, __ATOMIC_RELAXED) >> 20),
                             (unsigned long long)(st.mapped_bytes >> 20), (unsigned long long)(st.in_use_bytes >> 20),
                             (unsigned long long)(big_mapped >> 20), (unsigned long long)(big_in_use >> 20),
                             (unsigned long long)big_refused, (unsigned long long)big_bad, us / 1e3, us_most / 1e3, ranges);
        }
        int64_t live[SITES], all = 0;
        for (unsigned i = 0; i < SITES; i++) {
            live[i] = sites[i].used ? __atomic_load_n(&sites[i].live, __ATOMIC_RELAXED) : 0;
            if (live[i] > 0) all += live[i];
        }
        hos_ps5_klog_now("[ps5] heap by caller: ~%lld MiB live in the samples (the heap's blocks in use %llu MiB, mapped %llu), "
                         "%u callers, %llu samples (%llu dropped); one every %llu KB",
                         (long long)(all >> 20), (unsigned long long)(st.in_use_bytes >> 20),
                         (unsigned long long)(st.mapped_bytes >> 20), sites_n,
                         (unsigned long long)__atomic_load_n(&samples_all, __ATOMIC_RELAXED),
                         (unsigned long long)(__atomic_load_n(&dropped_slots, __ATOMIC_RELAXED) +
                                              __atomic_load_n(&dropped_sites, __ATOMIC_RELAXED)),
                         (unsigned long long)(interval >> 10));
        int chosen[TOP], n = 0;
        for (; n < TOP; n++) {
            int best = -1;
            for (unsigned i = 0; i < SITES; i++) {
                if (live[i] <= 0) continue;
                int taken = 0;
                for (int k = 0; k < n; k++) taken |= chosen[k] == (int)i;
                if (!taken && (best < 0 || live[i] > live[best])) best = (int)i;
            }
            if (best < 0) break;
            chosen[n] = best;
        }
        for (int k = 0; k < n; k++) {
            const struct site *s = &sites[chosen[k]];
            char pcs[200];
            int m = 0;
            for (int i = 0; i < s->depth && m < (int)sizeof pcs - 20; i++)
                m += snprintf(pcs + m, sizeof pcs - (size_t)m, " %llx", (unsigned long long)(s->pc[i] - base));
            const int64_t grew = live[chosen[k]] - last_live[chosen[k]];
            hos_ps5_klog_now("[ps5] heap site %d: %lld MiB live (%+lld), %llu MiB made, %u samples:%s", k + 1,
                             (long long)(live[chosen[k]] >> 20), (long long)(grew / (1 << 20)),
                             (unsigned long long)(__atomic_load_n(&s->made, __ATOMIC_RELAXED) >> 20),
                             __atomic_load_n(&s->samples, __ATOMIC_RELAXED), pcs);
        }
        /* (HF1) what was made and freed again since the last report, by size class and by caller: the churn that fragments */
        {
            static const char *const names[CLASSES] = {"<1K", "<16K", "<256K", "<4M", ">=4M"};
            char line[400];
            int m = 0;
            for (int c = 0; c < CLASSES; c++) {
                const uint64_t cn = __atomic_exchange_n(&class_n[c], 0, __ATOMIC_RELAXED);
                const uint64_t cb = __atomic_exchange_n(&class_bytes[c], 0, __ATOMIC_RELAXED);
                m += snprintf(line + m, sizeof line - (size_t)m, "%s %s %llu (%llu MiB)", c ? ";" : "", names[c],
                              (unsigned long long)cn, (unsigned long long)(cb >> 20));
            }
            hos_ps5_klog_now("[ps5] heap churn: allocations since the last report by size:%s; mapped %llu MiB, in use %llu MiB, "
                             "free inside %llu MiB, %u segments, %u arenas", line, (unsigned long long)(st.mapped_bytes >> 20),
                             (unsigned long long)(st.in_use_bytes >> 20),
                             (unsigned long long)((st.mapped_bytes - st.in_use_bytes) >> 20), st.segments, st.arenas);
            int64_t freed[SITES];
            for (unsigned i = 0; i < SITES; i++) {
                if (!sites[i].used) { freed[i] = 0; continue; }
                const uint64_t made = __atomic_load_n(&sites[i].made, __ATOMIC_RELAXED);
                freed[i] = (int64_t)(made - last_made[i]) - (live[i] - last_live[i]);
                last_made[i] = made;
            }
            for (int k = 0; k < 10; k++) {
                int best = -1;
                for (unsigned i = 0; i < SITES; i++)
                    if (freed[i] > 0 && (best < 0 || freed[i] > freed[best])) best = (int)i;
                if (best < 0 || freed[best] < (4 << 20)) break;
                const struct site *s = &sites[best];
                char pcs[200];
                int q = 0;
                for (int i = 0; i < s->depth && q < (int)sizeof pcs - 20; i++)
                    q += snprintf(pcs + q, sizeof pcs - (size_t)q, " %llx", (unsigned long long)(s->pc[i] - base));
                hos_ps5_klog_now("[ps5] heap churn site %d: ~%lld MiB made and freed again, largest block %llu KB, %lld MiB live:%s", k + 1,
                                 (long long)(freed[best] >> 20), (unsigned long long)(__atomic_load_n(&s->maxn, __ATOMIC_RELAXED) >> 10),
                                 (long long)(live[best] >> 20), pcs);
                freed[best] = 0;
            }
        }
        for (unsigned i = 0; i < SITES; i++) last_live[i] = live[i];
        if (hos_ps5_heap_extra) hos_ps5_heap_extra();
    }
    return NULL;
}

void hos_ps5_heap_prof_start(void) {
    const char *e = getenv("HOS_PS5_HEAP_PROF");
    if (e && *e == '0') return;
    {   /* (STATS0, 2026-12-16) nobody reads it while the log is quiet (HOS_KLOG=0, the shipped setting): no samples, no walk of the
           program records every minute. HOS_PS5_HEAP_PROF=1 keeps it on */
        extern volatile int hos_klog_quiet;
        if (hos_klog_quiet && !e) return;
    }
    const char *kb = getenv("HOS_PS5_HEAP_PROF_KB"), *sec = getenv("HOS_PS5_HEAP_PROF_SEC");
    if (kb && atoi(kb) >= 16) interval = (uint64_t)atoi(kb) << 10, g_left = (int64_t)interval;
    const unsigned every = sec && atoi(sec) >= 5 ? (unsigned)atoi(sec) : 60;
    pthread_t t;
    if (pthread_create(&t, NULL, heap_report, (void *)(uintptr_t)every) != 0) return;
    pthread_detach(t);
    __atomic_store_n(&prof_on, 1, __ATOMIC_RELEASE);
    hos_ps5_klog_now("[ps5] heap by caller: one allocation in every %llu KB sampled, the callers holding most reported every %u s "
                     "(HOS_PS5_HEAP_PROF=0: off; ps5/tools/heap_sites.py names them)", (unsigned long long)(interval >> 10), every);
}
