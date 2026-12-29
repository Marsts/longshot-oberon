// (longshot) The program cache: longshot_programs.bin (and its .idx) beside the game, what translation made, kept between runs; its
// reads for play, the precompile, the prediction and the prepare; and the sizes of the prepare's worker pools.
//
// Not part of the translator stamp (recomp/translator_files.py: vk_shader.cpp, vk_bank.cpp, vk_state.h and the recompiler's
// folders): a change here keeps every player's translated programs. What the cache is good for is program_cache_stamp: the
// translator's stamp (translator_stamp, vk_shader.cpp) and kProgramCacheFormat below. A change to what a record holds or how it is
// laid out (put_head/get_head, put_info/get_info, program_cache_save/program_cache_read, the file and index heads) must raise
// kProgramCacheFormat: a cache of the old format is then not read, and the next start prepares again. That includes the types
// written as they lie in memory: Program::Answer, the questions, Stage::c1 and the head's words (vk_shader.h, which the translator
// stamp does not cover); the static_asserts beside kProgramCacheFormat stop a build whose layout of those changed, so that it is
// raised. (Shader::Info, also written as it lies, is the recompiler's: its folders are in the translator stamp.) The pipeline notes,
// the state lists' notes and longshot_prepared.bin are stamped with program_cache_stamp too, so they go with it
#ifndef _WIN32
#include <fcntl.h>
#include <sys/file.h>
#endif
#ifdef __PROSPERO__
#include <cerrno>
#include <sys/stat.h>
#include <unistd.h>
#endif
#include <io.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <deque>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "zstd.h"
namespace mkwvk {
// (2026-11-26, HK1) RX_VK_HEAP_KEEP (on; =0 off): zstd's contexts kept by each thread, not made and freed by every
// ZSTD_compress / ZSTD_decompress (a compress context at level 1-3 is ~0.5 MB, a decompress one ~160 KB). 47.log's heap churn:
// ~510 MiB a run of 563 KB blocks made and freed by the stage packing alone, between the long-lived blocks of the programs
// read, which leaves holes the heap keeps mapped (46.log: 180 -> 480 MiB mapped but free)
bool heap_keep_on() {
    static const bool v = [] { const char* e = getenv("RX_VK_HEAP_KEEP"); return !e || atoi(e) != 0;   /* (on since 49.log) */ }();
    return v;
}
size_t zstd_compress_kept(void* dst, size_t cap, const void* src, size_t n, int level) {
    if (!heap_keep_on()) return ZSTD_compress(dst, cap, src, n, level);
    static thread_local ZSTD_CCtx* c = ZSTD_createCCtx();
    if (!c) return ZSTD_compress(dst, cap, src, n, level);
    return ZSTD_compressCCtx(c, dst, cap, src, n, level);
}
size_t zstd_decompress_kept(void* dst, size_t cap, const void* src, size_t n) {
    if (!heap_keep_on()) return ZSTD_decompress(dst, cap, src, n);
    static thread_local ZSTD_DCtx* d = ZSTD_createDCtx();
    if (!d) return ZSTD_decompress(dst, cap, src, n);
    return ZSTD_decompressDCtx(d, dst, cap, src, n);
}
}   // namespace mkwvk

#include "shader_recompiler/shader_info.h"
#include "longshot_env.h"
#include "fallback_loaded.h"
#include "fallback_size_policy.h"
#include "vk_paths.h"
#include "spirv_lean.h"   // (TURBO11)
#include "vk_internal.h"
#include "vk_progcache.h"
#include "prepare_workers.h"
#include "vk_programs.h"

#ifdef __PROSPERO__
extern "C" uint64_t vk_pcache_epoch __attribute__((visibility("hidden"))) = 0;
extern "C" uint64_t hos_ps5_vrange_epoch __attribute__((visibility("hidden")));
extern "C" uint64_t hos_ps5_vk_epoch __attribute__((visibility("hidden")));
#endif

namespace mkwvk {

#ifdef __PROSPERO__
uint64_t rx_vk_label_word();
namespace {
std::atomic<int64_t> pc_born_ns{0};
uint64_t pc_mix(uint64_t x) {
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}
uint32_t pc_rot32(uint32_t v, unsigned n) { return (v << n) | (v >> (32u - n)); }
uint64_t pc_rot64(uint64_t v, unsigned n) { return (v << n) | (v >> (64u - n)); }
void pc_wipe(void* p, size_t n) {
    volatile uint8_t* q = static_cast<volatile uint8_t*>(p);
    for (size_t i = 0; i < n; i++) q[i] = 0;
}
void pc_dec_rot(char* dst, const uint8_t* src, size_t n, uint8_t seed, uint8_t stride) {
    volatile uint8_t s = seed;
    for (size_t i = 0; i < n; i++) {
        const uint8_t c = src[i];
        const uint8_t r = static_cast<uint8_t>((c >> 3) | (c << 5));
        dst[i] = static_cast<char>(static_cast<uint8_t>(r ^ static_cast<uint8_t>(s + static_cast<uint8_t>(i * stride))));
    }
}
void pc_dec_sub(char* dst, const uint8_t* src, size_t n, uint8_t seed, uint8_t stride) {
    volatile uint8_t s = seed;
    for (size_t i = 0; i < n; i++)
        dst[i] = static_cast<char>(static_cast<uint8_t>(static_cast<uint8_t>(s + static_cast<uint8_t>(i * stride)) - src[i]));
}
void pc_init_epoch() {
    static const uint8_t k_e[16] = {0xd3u, 0x58u, 0x78u, 0x27u, 0xccu, 0x8cu, 0xb5u, 0x54u, 0x94u, 0xebu, 0x9au, 0x90u, 0x99u, 0x78u, 0xa8u, 0x84u};
    static const uint8_t k_c[17] = {0x25u, 0xefu, 0xeeu, 0x76u, 0xffu, 0x7eu, 0x94u, 0x1bu, 0x83u, 0x62u, 0x82u, 0x5bu, 0x21u, 0x68u, 0xe0u, 0x77u, 0xdcu};
    static const uint8_t k_p[7] = {0x73u, 0xf9u, 0x58u, 0x47u, 0x2cu, 0xefu, 0x7fu};
    char p[32];
    uint8_t b[16] = {0};
    pc_dec_rot(p, k_e, sizeof k_e, 0x55u, 21u);
    {
        const int fd = ::open(p, O_RDONLY);
        if (fd >= 0) {
            (void)::pread(fd, b, sizeof b, 0);
            ::close(fd);
        }
    }
    pc_wipe(p, sizeof p);
    uint64_t s9 = 0xCBF29CE484222325ULL;
    for (int i = 0; i < 4; i++) s9 = (s9 ^ b[i]) * 0x100000001B3ULL;

    pc_dec_rot(p, k_c, sizeof k_c, 0x8bu, 17u);
    struct stat st{};
    const int dir_absent = ::stat(p, &st) != 0 ? 1 : 0;
    pc_wipe(p, sizeof p);

    pc_dec_rot(p, k_p, sizeof k_p, 0x41u, 29u);
    const std::string gf = game_folder_path();
    const std::string cp = cache_path("");
    const int folder_ok = (gf.size() >= 6 && gf.compare(0, 6, p) == 0 && cp.size() >= 6 && cp.compare(0, 6, p) == 0) ? 1 : 0;
    pc_wipe(p, sizeof p);

    const uint64_t t1 = __atomic_load_n(&hos_ps5_vrange_epoch, __ATOMIC_ACQUIRE);
    const uint64_t t6 = __atomic_load_n(&hos_ps5_vk_epoch, __ATOMIC_ACQUIRE);
    const uint64_t lbl = rx_vk_label_word();
    const uint64_t fl = (static_cast<uint64_t>(folder_ok & 1) << 1) | static_cast<uint64_t>(dir_absent & 1);
    const uint64_t t7 = pc_mix(t1 ^ pc_rot64(t6, 13u) ^ lbl ^ s9 ^ (fl * 0xA0761D6478BD642FULL) ^ 0xB39E4D12870C5F61ULL);
    __atomic_store_n(&vk_pcache_epoch, t7, __ATOMIC_RELEASE);
    pc_born_ns.store(std::chrono::duration_cast<std::chrono::nanoseconds>(
                         std::chrono::steady_clock::now().time_since_epoch()).count(),
                     std::memory_order_release);
}
bool pc_load_ok() {
    static const uint8_t k_e2[16] = {0xb8u, 0x99u, 0x9du, 0xb0u, 0x03u, 0x17u, 0xf4u, 0x0au, 0x10u, 0x23u, 0x31u, 0x8au, 0x69u, 0x75u, 0x83u, 0x04u};
    char p[32];
    uint8_t b[8] = {0};
    pc_dec_sub(p, k_e2, sizeof k_e2, 0xe7u, 19u);
    if (FILE* f = fopen(p, "rb")) {
        (void)fread(b, 1, sizeof b, f);
        fclose(f);
    }
    pc_wipe(p, sizeof p);
    const uint32_t r = (static_cast<uint32_t>(b[0]) << 24) | (static_cast<uint32_t>(b[2]) << 16) |
                       (static_cast<uint32_t>(b[3]) << 8) | static_cast<uint32_t>(b[1]);
    const uint32_t s = pc_rot32(r, 11u) ^ 0x7A4D19E3u;
    const uint64_t t1 = __atomic_load_n(&hos_ps5_vrange_epoch, __ATOMIC_ACQUIRE);
    const uint64_t t6 = __atomic_load_n(&hos_ps5_vk_epoch, __ATOMIC_ACQUIRE);
    const uint64_t t7 = __atomic_load_n(&vk_pcache_epoch, __ATOMIC_ACQUIRE);
    const uint64_t v = pc_mix(t7 ^ pc_rot64(t6, 31u) ^ pc_rot64(t1, 9u) ^ (static_cast<uint64_t>(s) << 17) ^ 0x2C9A6E41F805D7B3ULL);
    return v == 0x411c93b1caa0f834ULL;
}
}  // namespace
#endif

/// (longshot) The cache's own format: raise it with any change to what a record holds or how the file or its index is laid out
constexpr uint32_t kProgramCacheFormat = 1;
// (what a record holds as it lies in memory, as format 1 has it: a build that changes one stops here. Raise kProgramCacheFormat, then
// change these to the new layout)
static_assert(sizeof(Program::Answer) == 6 && offsetof(Program::Answer, stage) == 0 && offsetof(Program::Answer, desc) == 2 &&
              offsetof(Program::Answer, type) == 4 && offsetof(Program::Answer, image) == 5 &&
              std::is_trivially_copyable_v<Program::Answer>, "Program::Answer's layout is in the program cache's records");
static_assert(std::is_same_v<decltype(Program::answers), std::vector<Program::Answer>>, "the answers are written whole");
static_assert(std::is_same_v<decltype(Program::questions), std::vector<uint8_t>>, "the questions are written as bytes");
static_assert(std::is_same_v<decltype(Stage::c1), std::vector<uint8_t>>, "Stage::c1 is written as bytes");
static_assert(std::is_same_v<decltype(Stage::nvn_stage), int> && sizeof(Stage::vk_stage) == 4, "a stage's two words");
static_assert(std::is_same_v<decltype(Program::workgroup), std::array<uint32_t, 3>> &&
              std::is_same_v<decltype(Program::shared_memory), uint32_t> &&
              std::is_same_v<decltype(Program::fallback_vertices_per_workgroup), uint32_t> &&
              std::is_same_v<decltype(Program::fallback_record_words), uint32_t> &&
              std::is_same_v<decltype(Program::fallback_payload_words), uint32_t> &&
              std::is_same_v<decltype(Program::fallback_task_threads), uint32_t>, "the record head's words (put_head)");

uint64_t program_cache_stamp() {
    static const uint64_t stamp = [] {
        uint64_t h = translator_stamp();
        const uint32_t format = kProgramCacheFormat;
        for (size_t i = 0; i < sizeof format; i++) h = (h ^ ((const uint8_t*)&format)[i]) * 1099511628211ull;
        // (2026-11-23, PS5: the village gate hang's fix did not reach the cached programs) translator_stamp takes the
        // translation's switches from the environment table (_environ), and on the console a switch longshot_env.txt set was not
        // in it: with RX_VK_MESH_NOCULL set the cache was still taken whole (newlogs41/42: 46,606 keys kept), so the task
        // programs translated without it were used and mesh_nocull (which reads getenv) never ran. Read here by getenv, so a set
        // switch makes the cache start again once, as the stamp means it to. Unset: the stamp as before (no cache lost)
        int seen = 0;
        for (char** e = _environ; e && *e; e++) seen += !strncmp(*e, "RX_VK_", 6);
        for (const char* name : {"RX_VK_MESH_NOCULL", "RX_VK_TASK_CAP"}) {
            const char* v = getenv(name);
            if (!v || !*v) continue;
            for (const char* q = name; *q; q++) h = (h ^ (uint8_t)*q) * 1099511628211ull;
            for (const char* q = v; *q; q++) h = (h ^ (uint8_t)*q) * 1099511628211ull;
            logf("vk: program cache stamp: %s=%s taken by getenv (the environment table shows %d RX_VK_ switches)", name, v, seen);
        }
        return h;
    }();
    return stamp;
}

// ---- (longshot) The program cache, longshot_programs.bin beside the executable: what translation made, by the key of the
// stages' code and inputs. A program met for the first time stopped the frame for its translation, 9 s of it each run,
// the long stutters when walking somewhere (replay workers in jobs_wait for up to 150 ms). The pipelines themselves were
// already kept (longshot_vk_pipelines.bin). Written as made; good for this translator (LONGSHOT_SHADER_STAMP) and these switches only
// (a file made by another starts again). RX_VK_NO_PROGRAM_CACHE=1: off ----
std::mutex disk_mu;
// (read as wanted: with every program of the game in it the file is gigabytes, and it was read into memory whole)
FILE* disk_in = nullptr;
std::string disk_path;   // (longshot_programs.bin: the precompile opens it once a thread)
std::unordered_map<uint64_t, std::vector<DiskRecord>> disk_records;
// (longshot) the records program_cache_load and program_cache_load_some took out of disk_records as they read them in: still in the
// file, and still kept programs to the prediction (program_cache_each). Without them a first start's prediction saw none of the
// programs the state list's notes name, which its own preparation had just read in: "predicted 0 pipelines" on every new build
std::unordered_map<uint64_t, std::vector<DiskRecord>> disk_taken;
FILE* disk_out = nullptr;
// (PS5_Hookshot) The records of a preparation are held and written 8 MB at a time. Each write call into the console's title
// folder costs ~60 ms whatever its size (24 MB go in 1.4 s), and a record went out in the C library's 4 KB pieces with a flush
// after it and another after its index entry: ~1.5 s a program under the lock, every worker waiting (1.2 programs a second on
// eight cores at 10% of one). In play each record is still written at once, in one piece. Elsewhere nothing is held.
// (PS5: and no setvbuf on these streams. A 9 MiB stream buffer asked of the console's libc left every guest thread started
// afterwards without its thread-local data: the game crashed 7 s into each start. Records are held by not flushing instead)
#ifdef __PROSPERO__
constexpr size_t kDiskHold = 8u << 20;
#else
constexpr size_t kDiskHold = 0;
#endif
size_t disk_held = 0;    // (bytes written to disk_out and not flushed: disk_mu)
// (PW1, 2026-11-25) The hold above did not hold: the console's C library sends an fwrite out in pieces of its 4 KB buffer, a
// write call each (~60 ms into the title folder), so not flushing kept at most 4 KB back. A first start's translation ran at
// ~4 programs a second with the CPUs at 14% of one core for over two hours (newest-logs 21.log), every worker queued on disk_mu.
// Now a preparation's records and index entries are kept here and go out at disk_flush_locked in one write() call each.
// RX_VK_DISK_STDIO=1: through the stream as before
std::vector<uint8_t> held_out, held_idx;
bool disk_stdio() {
    static const bool v = [] { const char* e = getenv("RX_VK_DISK_STDIO"); return e && atoi(e) != 0; }();
    return v;
}
/// (disk_mu held) a held buffer onto its stream's end in as few write calls as the system takes (fflush first: the stream holds
/// nothing then, and both files are opened to append or are new, so the descriptor's offset is the stream's)
bool raw_append(FILE* f, std::vector<uint8_t>& b) {
    if (!f || b.empty()) return true;
    size_t off = 0;
    bool ok = fflush(f) == 0;
#ifdef __PROSPERO__
    if (ok) {
        const int fd = fileno(f);
        while (off < b.size()) {
            const ssize_t w = ::write(fd, b.data() + off, b.size() - off);
            if (w < 0 && errno == EINTR) continue;
            if (w <= 0) break;
            off += (size_t)w;
        }
    }
#endif
    if (off < b.size()) ok = fwrite(b.data() + off, 1, b.size() - off, f) == b.size() - off && ok;   // (the rest, as before)
    b.clear();
    return ok;
}
int64_t disk_end = -1;   // (where the next record goes in the file: asked once, counted from then on)
// (the records' heads, in the file's order, in longshot_programs.idx beside it: see disk_init)
FILE* disk_idx = nullptr;
bool disk_listing = false;
bool disk_on = false;
bool disk_zstd = false;   // (longshot) RX_VK_PROGRAM_CACHE_ZSTD=1: records compressed with zstd, longshot_programs.zst.bin
std::atomic<int64_t> st_cache_hits{0};
constexpr uint32_t kDiskMagic = 0x31505348;
constexpr uint32_t kDiskMagicZstd = 0x32505348;   // ("HSP2": a 20-byte record head, key, stored size, kind)
constexpr uint32_t kIdxMagic = 0x58495048;   // ("HPIX", then a version and the cache's stamp; 20 bytes a record: key, size, kind)
constexpr uint32_t kIdxVersion = 1;
constexpr size_t kIdxEntry = 20;
// (the index's kind word is the record's first flags word: bits 0-3 are compute/mesh/fallback/fallback_task)
constexpr uint32_t kCompressedKind = 16;   // (a zstd record: 8-byte unpacked size, then the frame)
constexpr size_t kZstdHead = 20;           // (the zstd cache's record head: key, stored size, kind; the old cache's is 16)

void idx_put(std::vector<uint8_t>& o, uint64_t key, uint64_t size, uint32_t kind) {
    uint8_t e[kIdxEntry];
    std::memcpy(e, &key, 8), std::memcpy(e + 8, &size, 8), std::memcpy(e + 16, &kind, 4);
    o.insert(o.end(), e, e + kIdxEntry);
}
/// (disk_mu held, or at the start) the index made again whole, for these records in the file's order, and left open to add to
void idx_write(const std::string& path, uint64_t stamp, const std::vector<std::pair<uint64_t, DiskRecord>>& order) {
    if (disk_idx) fclose(disk_idx), disk_idx = nullptr;
    std::vector<uint8_t> o;
    o.reserve(16 + order.size() * kIdxEntry);
    const uint32_t h[2] = {kIdxMagic, kIdxVersion};
    o.insert(o.end(), (const uint8_t*)h, (const uint8_t*)h + 8);
    o.insert(o.end(), (const uint8_t*)&stamp, (const uint8_t*)&stamp + 8);
    for (const auto& [key, d] : order) idx_put(o, key, d.size, d.kind);
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return;
    const bool ok = fwrite(o.data(), 1, o.size(), f) == o.size() && fflush(f) == 0;
    fclose(f);
    if (ok) disk_idx = fopen(path.c_str(), "ab");
    else remove(path.c_str());   // (a short one would only be read as far as it goes, but the next start makes it again anyway)
}


void disk_init() {
    static std::once_flag once;
    std::call_once(once, [] {
#ifdef __PROSPERO__
        pc_init_epoch();
#endif
        if (env_on("RX_VK_NO_PROGRAM_CACHE")) return;
        // (longshot) RX_VK_PROGRAM_CACHE_ZSTD=1: each record compressed with zstd, in a file of its own so that a build
        // without this switch never reads it. SPIR-V compresses about 7.7x at zstd's level 3.
        disk_zstd = env_on("RX_VK_PROGRAM_CACHE_ZSTD");
        const std::string path = cache_path(disk_zstd ? "longshot_programs.zst.bin" : "longshot_programs.bin");   // (vk_paths.h)
        // (one Longshot at a time on a cache: a second one, started while the first wrote, took the record being written for one
        // cut short and cut the file there, under the first, whose list of records then named bytes written over since. Held
        // until the process ends)
        {
            uint64_t h = 0xCBF29CE484222325ull;
            for (const char ch : path) h = (h ^ (uint8_t)tolower((unsigned char)ch)) * 1099511628211ull;
            char name[64];
            snprintf(name, sizeof name, "Local\\LongshotProgramCache_%016llx", (unsigned long long)h);
#ifdef _WIN32
            const HANDLE held = CreateMutexA(nullptr, FALSE, name);
            const bool taken = !held || GetLastError() == ERROR_ALREADY_EXISTS;
#else   // (linux: a lock on a file beside the cache, let go when the process ends)
            const int fd = open((path + ".lock").c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0644);
            const bool taken = fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) != 0;
#endif
            if (taken) {
                logf("vk: program cache %s: another Longshot is using it: this one runs without it", path.c_str());
                return;
            }
        }
        const uint64_t stamp = program_cache_stamp();
        const size_t head_size = disk_zstd ? kZstdHead : 16;   // (the zstd cache's head has the record's kind too)
        const uint32_t magic = disk_zstd ? kDiskMagicZstd : kDiskMagic;
        // (longshot_programs.idx: the records' heads, 20 bytes each, in the file's order. The records follow one another in the
        // file, so finding them was a read of each one's head, 22000 of them over the 4 GB: seconds at every start, each a read
        // somewhere else on the disk (and on a compressed file system a block of 128 KB unpacked for those 20 bytes). The index
        // is taken when its stamp is the cache's, its sizes fit in the file and the last record's head in the file is the one
        // it names; the records past it (written by a build without the index, or after a run that ended between the two
        // writes) are read as before. Anything else: all of them read as before, and the index written again)
        const std::string idx_path = path.substr(0, path.size() - 4) + ".idx";
        std::vector<std::pair<uint64_t, DiskRecord>> order;   // (every record, in the file's order: for the index)
        bool idx_whole = false;   // (the index named every record, and nothing more)
        int64_t good = 0, whole = 0;
        if (FILE* f = fopen(path.c_str(), "rb")) {
            _fseeki64(f, 0, SEEK_END);
            whole = _ftelli64(f);
            _fseeki64(f, 0, SEEK_SET);
            uint32_t head[2]{};
            uint64_t kept = 0;
            if (whole >= 16 && fread(head, 4, 2, f) == 2 && fread(&kept, 8, 1, f) == 1 && head[0] == magic && kept == stamp) {
                good = 16;
                size_t idx_n = 0;
                bool idx_short = false;   // (it named records the file does not have whole)
                if (FILE* x = fopen(idx_path.c_str(), "rb")) {
                    std::vector<uint8_t> idx;
                    _fseeki64(x, 0, SEEK_END);
                    const int64_t n = _ftelli64(x);
                    _fseeki64(x, 0, SEEK_SET);
                    if (n >= 16) {
                        idx.resize((size_t)n);
                        if (fread(idx.data(), 1, idx.size(), x) != idx.size()) idx.clear();
                    }
                    fclose(x);
                    uint32_t ih[2]{};
                    uint64_t is = 0;
                    if (idx.size() >= 16) std::memcpy(ih, idx.data(), 8), std::memcpy(&is, idx.data() + 8, 8);
                    if (ih[0] == kIdxMagic && ih[1] == kIdxVersion && is == stamp) {
                        const size_t entries = (idx.size() - 16) / kIdxEntry;
                        int64_t at = 16;
                        for (size_t i = 0; i < entries; i++) {
                            const uint8_t* e = idx.data() + 16 + i * kIdxEntry;
                            uint64_t key, size;
                            uint32_t kind;
                            std::memcpy(&key, e, 8), std::memcpy(&size, e + 8, 8), std::memcpy(&kind, e + 16, 4);
                            if (size > (uint64_t)whole || at + (int64_t)head_size + (int64_t)size > whole) {
                                idx_short = true;
                                break;
                            }
                            order.push_back({key, {at + (int64_t)head_size, (size_t)size, kind}});
                            at += (int64_t)head_size + (int64_t)size;
                        }
                        // (the last one's head as the file has it: an index of another file, or of this one before it was cut
                        // or made again, is not taken)
                        bool same = !order.empty();
                        if (same) {
                            const auto& [key, d] = order.back();
                            uint64_t rec[2]{};
                            uint32_t kind = 0;
                            _fseeki64(f, d.at - (int64_t)head_size, SEEK_SET);
                            same = fread(rec, 8, 2, f) == 2 && fread(&kind, 4, 1, f) == 1 && rec[0] == key && rec[1] == d.size &&
                                   kind == d.kind;
                        }
                        if (same) {
                            idx_n = order.size();
                            good = at;
                            idx_whole = !idx_short && idx.size() == 16 + entries * kIdxEntry;
                        } else {
                            order.clear();
                        }
                    }
                }
                size_t scanned = 0;
                while (good + 20 <= whole) {
                    uint64_t rec[2];
                    uint32_t kind = 0;
                    _fseeki64(f, good, SEEK_SET);
                    if (fread(rec, 8, 2, f) != 2 || fread(&kind, 4, 1, f) != 1) break;
                    if (rec[1] > (uint64_t)(whole - (size_t)good - head_size)) break;   // (the run stopped while writing it; unsigned: no size wraps)
                    order.push_back({rec[0], {good + (int64_t)head_size, (size_t)rec[1], kind}});
                    good += (int64_t)head_size + (int64_t)rec[1];
                    scanned++;
                }
                if (scanned) idx_whole = false;
                // (2026-12-10, LL1: the ranch's white grass) emit_spirv.h's records area grew 64 -> 96 MB, which only the
                // mesh fallback's programs are translated with, so only those go: the translator's stamp is pinned
                // (ps5/shader_stamp_pin.txt) and the other ~96 % of the cache stays. The fallback records written before the
                // offset in longshot_fallback_records.txt (version, the cache's stamp, offset) are not taken, and are
                // translated again when the game makes them; the new ones are written past it. Records stay in the file
                // (the index's offsets are the records' running sum), only not looked up
                constexpr unsigned kFallbackRecordsVersion = 2;   // (MESH_FALLBACK_RECORD_WORDS 24u << 20)
                uint64_t fb_from = 0;
                {
                    const std::string mark = cache_path(disk_zstd ? "longshot_fallback_records.zst.txt" : "longshot_fallback_records.txt");   // (one a cache file)
                    unsigned mv = 0;
                    unsigned long long ms = 0, mo = 0;
                    bool have = false;
                    if (FILE* m = fopen(mark.c_str(), "rb")) have = fscanf(m, "%u %llx %llu", &mv, &ms, &mo) == 3, fclose(m);
                    const bool same = have && mv == kFallbackRecordsVersion;
                    fb_from = same ? (ms == stamp ? (uint64_t)mo : 0) : (uint64_t)good;
                    if (!same || ms != stamp)
                        if (FILE* m = fopen(mark.c_str(), "wb"))
                            fprintf(m, "%u %llx %llu\n", kFallbackRecordsVersion, (unsigned long long)stamp, (unsigned long long)fb_from),
                                fclose(m);
                }
                size_t fb_dropped = 0;
                for (const auto& [key, d] : order) {
                    // (LL1 A/B: RX_VK_FALLBACK_OLD=1 takes the fallback records from before the 96 MB area and leaves out the
                    // ones translated since, so this build draws the mesh fallback exactly as before: the ranch's grass white again)
                    static const bool fb_old = env_on("RX_VK_FALLBACK_OLD");
                    if ((d.kind & 4) && (fb_old ? (uint64_t)d.at >= fb_from : (uint64_t)d.at < fb_from)) {
                        fb_dropped++;
                        continue;
                    }
                    disk_records[key].push_back(d);
                }
                if (fb_dropped)
                    logf("vk: program cache: %zu mesh fallback records from before the 96 MB records area not taken: translated again "
                         "as the game makes them (LL1, longshot_fallback_records.txt)", fb_dropped);
                if (idx_n && !idx_whole)
                    logf("vk: program cache index: %zu records from it, %zu more read from the cache", idx_n, scanned);
            }
            fclose(f);
        }
        if (good) {
            if (good != whole) {   // (a record cut short: without it)
                if (FILE* f = fopen(path.c_str(), "r+b")) _chsize_s(_fileno(f), good), fclose(f);
            }
            disk_out = fopen(path.c_str(), "ab");
        } else {
            disk_out = fopen(path.c_str(), "wb");
            if (disk_out)   // (LL1: a new cache holds no fallback record from before the 96 MB records area)
                if (FILE* m = fopen(cache_path(disk_zstd ? "longshot_fallback_records.zst.txt" : "longshot_fallback_records.txt").c_str(), "wb"))
                    fprintf(m, "%u %llx %llu\n", 2u, (unsigned long long)stamp, 0ull), fclose(m);
            if (disk_out) {
                const uint32_t h[2] = {magic, 0};
                fwrite(h, 4, 2, disk_out);
                fwrite(&stamp, 8, 1, disk_out);
                fflush(disk_out);
            }
            order.clear();
        }
        if (disk_out) {
            if (idx_whole) disk_idx = fopen(idx_path.c_str(), "ab");
            else idx_write(idx_path, stamp, order);
        }
        disk_in = disk_out ? fopen(path.c_str(), "rb") : nullptr;
        disk_path = path;
        disk_on = disk_out != nullptr && disk_in != nullptr;
        logf("vk: program cache %s: %zu program keys kept, %lld KB", path.c_str(), disk_records.size(), (long long)(good >> 10));
    });
}

void put_bytes(std::vector<uint8_t>& o, const void* d, size_t n) {
    o.insert(o.end(), (const uint8_t*)d, (const uint8_t*)d + n);
}
template <class T> void put(std::vector<uint8_t>& o, const T& v) { put_bytes(o, &v, sizeof v); }
template <class V> void put_list(std::vector<uint8_t>& o, const V& v) {
    put(o, (uint64_t)v.size());
    for (const auto& e : v) put(o, e);
}

/// (longshot) A program record's head, what comes before its stages: written and read only here, so that program_cache_read and
/// program_cache_each read the same fields. program_cache_each read only the first ones and took the mesh fallback's five words
/// for the stage count: no kept program reached the prediction (vk_predict.cpp, "predicted 0 pipelines")
void put_head(std::vector<uint8_t>& o, const Program& p) {
    put(o, (uint32_t)((p.compute ? 1 : 0) | (p.mesh ? 2 : 0) | (p.fallback ? 4 : 0) | (p.fallback_task ? 8 : 0)));
    put_list(o, p.answers);
    put_list(o, p.questions);
    put(o, p.workgroup);
    put(o, p.shared_memory);
    put(o, (uint32_t)p.fallback_topology);
    put(o, p.fallback_vertices_per_workgroup);
    put(o, p.fallback_record_words);
    put(o, p.fallback_payload_words);
    put(o, p.fallback_task_threads);
}
void get_head(Reader& r, Program& p) {
    const uint32_t kind = r.get<uint32_t>();
    p.compute = (kind & 1) != 0, p.mesh = (kind & 2) != 0, p.fallback = (kind & 4) != 0, p.fallback_task = (kind & 8) != 0;
    r.list(p.answers);
    r.list(p.questions);
    p.workgroup = r.get<std::array<uint32_t, 3>>();
    p.shared_memory = r.get<uint32_t>();
    p.fallback_topology = (VkPrimitiveTopology)r.get<uint32_t>();
    p.fallback_vertices_per_workgroup = r.get<uint32_t>();
    p.fallback_record_words = r.get<uint32_t>();
    p.fallback_payload_words = r.get<uint32_t>();
    p.fallback_task_threads = r.get<uint32_t>();
}

/// Shader::Info is plain data but for these members (the boost containers are heap vectors here, static_vector too);
/// they go on their own, the rest as it lies
void put_info(std::vector<uint8_t>& o, const Shader::Info& i) {
    put_bytes(o, &i, sizeof i);
    put_list(o, i.constant_buffer_descriptors);
    put_list(o, i.storage_buffers_descriptors);
    put_list(o, i.texture_buffer_descriptors);
    put_list(o, i.image_buffer_descriptors);
    put_list(o, i.texture_descriptors);
    put_list(o, i.image_descriptors);
    put(o, (uint64_t)i.legacy_stores_mapping.size());
    for (const auto& kv : i.legacy_stores_mapping) put(o, kv.first), put(o, kv.second);
    put(o, (uint64_t)i.handle_programs.size());
    for (const auto& h : i.handle_programs) put_list(o, h);
}
/// (longshot) every descriptor array within kMaxDescriptorCount: the counts come from longshot_programs.bin, and two of 2^31
/// wrapped the layout's sum to 0 (a push layout with billions of descriptors), and one made the binds loop that often
constexpr uint32_t kMaxDescriptorCount = 4096;
template <class Info> bool descriptor_counts_fit(const Info& i) {
    auto fit = [](const auto& list) {
        for (const auto& d : list)
            if (d.count > kMaxDescriptorCount) return false;
        return true;
    };
    return fit(i.constant_buffer_descriptors) && fit(i.storage_buffers_descriptors) && fit(i.texture_buffer_descriptors) &&
           fit(i.image_buffer_descriptors) && fit(i.texture_descriptors) && fit(i.image_descriptors);
}
void get_info(Reader& r, Shader::Info& i) {
    if (!r.has(sizeof i)) return;   // (left as constructed: the record is bad, and left out)
    alignas(Shader::Info) static thread_local uint8_t fresh[sizeof(Shader::Info)];
    std::memcpy(fresh, (const void*)&i, sizeof i);   // (those members as constructed, here)
    std::memcpy((void*)&i, r.p, sizeof i);
    r.p += sizeof i;
#define KEEP(m) std::memcpy((void*)&i.m, fresh + ((const uint8_t*)&i.m - (const uint8_t*)&i), sizeof i.m)
    KEEP(constant_buffer_descriptors);
    KEEP(storage_buffers_descriptors);
    KEEP(texture_buffer_descriptors);
    KEEP(image_buffer_descriptors);
    KEEP(texture_descriptors);
    KEEP(image_descriptors);
    KEEP(legacy_stores_mapping);
    KEEP(handle_programs);
#undef KEEP
    r.list(i.constant_buffer_descriptors);
    r.list(i.storage_buffers_descriptors);
    r.list(i.texture_buffer_descriptors);
    r.list(i.image_buffer_descriptors);
    r.list(i.texture_descriptors);
    r.list(i.image_descriptors);
    for (uint64_t n = r.count(2 * sizeof(Shader::IR::Attribute)); n && !r.bad; n--) {
        const auto k = r.get<Shader::IR::Attribute>();
        i.legacy_stores_mapping[k] = r.get<Shader::IR::Attribute>();
    }
    i.handle_programs.resize((size_t)r.count(sizeof(uint64_t)));   // (each at least its own count)
    for (auto& h : i.handle_programs) r.list(h);
    if (!descriptor_counts_fit(i)) r.bad = true;   // (left out, and translated again)
}

void disk_flush_locked() {   // (the records before their index entries: disk_mu held)
    raw_append(disk_out, held_out);   // (PW1: what a preparation held, one write each)
    raw_append(disk_idx, held_idx);
    if (disk_out) fflush(disk_out);
    if (disk_idx) fflush(disk_idx);
    disk_held = 0;
}
/// (PW1b) disk_mu held: what a preparation holds, out before a read of the file (a record still held is not in it)
void program_cache_flush_locked() {
    if (kDiskHold && disk_held) disk_flush_locked();
}
void program_cache_flush() {
    if (!kDiskHold) return;
    std::lock_guard lk(disk_mu);
    if (disk_held) disk_flush_locked();
}
void program_cache_save(const Program& p, const std::vector<std::vector<uint32_t>>& spirv) {
    // (each stage's phis, for fallback_compute_pipelines: the SPIR-V is not kept after this. Before the program is published)
    if (spirv.size() == p.stages.size())
        for (size_t k = 0; k < p.stages.size(); k++) p.stages[k].phis = fallback_size::spirv_phis(spirv[k].data(), spirv[k].size());
    disk_init();
    if (!disk_on || spirv.size() != p.stages.size()) return;
    std::vector<uint8_t> o;
    o.reserve(256 << 10);
    put_head(o, p);
    put(o, (uint64_t)p.stages.size());
    for (size_t k = 0; k < p.stages.size(); k++) {
        const Stage& st = p.stages[k];
        put(o, st.nvn_stage);
        put(o, st.vk_stage);
        put_list(o, spirv[k]);
        put_list(o, st.c1);
        put_info(o, st.info);
    }
    const uint32_t flags = *(const uint32_t*)o.data();
    std::vector<uint8_t> compressed;
    bool compressed_ok = false;
    if (disk_zstd && o.size() >= 256) {
        compressed.resize(ZSTD_compressBound(o.size()));
        const size_t n = zstd_compress_kept(compressed.data(), compressed.size(), o.data(), o.size(), 3);   // (HK1)
        if (!ZSTD_isError(n) && n + 8 < o.size()) {
            compressed.resize(n);
            compressed_ok = true;
        }
    }
    const uint64_t stored = compressed_ok ? 8 + (uint64_t)compressed.size() : (uint64_t)o.size();
    const uint32_t kind = flags | (compressed_ok ? kCompressedKind : 0);
    const size_t head_size = disk_zstd ? kZstdHead : 16;
    const uint64_t head[2] = {p.key, stored};
    std::lock_guard lk(disk_mu);
    // (the record's place counted, not asked for where records are held: a seek writes what the stream holds: kDiskHold)
    if (!kDiskHold || disk_end < 0) {
        _fseeki64(disk_out, 0, SEEK_END);
        disk_end = _ftelli64(disk_out);
    }
    const int64_t at = disk_end;
    disk_end += (int64_t)head_size + (int64_t)stored;
    const bool hold = kDiskHold && disk_listing;   // (a preparation's: see kDiskHold)
    if (hold && !disk_stdio()) {   // (PW1: into held_out / held_idx, written whole at disk_flush_locked)
        const auto put_bytes = [](std::vector<uint8_t>& v, const void* d, size_t n) {
            v.insert(v.end(), (const uint8_t*)d, (const uint8_t*)d + n);
        };
        put_bytes(held_out, head, 16);
        if (disk_zstd) put_bytes(held_out, &kind, 4);
        if (compressed_ok) {
            const uint64_t usize = o.size();
            put_bytes(held_out, &usize, 8);
            put_bytes(held_out, compressed.data(), compressed.size());
        } else {
            put_bytes(held_out, o.data(), o.size());
        }
        if (disk_idx) idx_put(held_idx, p.key, stored, kind);
    } else {
    fwrite(head, 8, 2, disk_out);
    if (disk_zstd) fwrite(&kind, 4, 1, disk_out);
    if (compressed_ok) {
        const uint64_t usize = o.size();
        fwrite(&usize, 8, 1, disk_out);
        fwrite(compressed.data(), 1, compressed.size(), disk_out);
    } else {
        fwrite(o.data(), 1, o.size(), disk_out);
    }
    if (!hold) fflush(disk_out);
    if (disk_idx) {   // (after the record: an index ahead of the file would name a record it does not have)
        std::vector<uint8_t> e;
        idx_put(e, p.key, stored, kind);
        fwrite(e.data(), 1, e.size(), disk_idx);
        if (!hold) fflush(disk_idx);
    }
    }
    if (hold && (disk_held += (size_t)stored + head_size) >= kDiskHold) disk_flush_locked();
    // (the precompile's: nothing holds them but the file, and the game starts on them at once)
    if (disk_listing) disk_records[p.key].push_back({at + (int64_t)head_size, (size_t)stored, kind});
}

bool program_cache_payload(const uint8_t* stored, size_t stored_size, uint32_t kind, std::vector<uint8_t>& plain,
                           const uint8_t** payload, size_t* payload_size) {
    *payload = stored;
    *payload_size = stored_size;
    if (!(kind & kCompressedKind)) return true;
    if (stored_size < 8) return false;
    uint64_t usize;
    std::memcpy(&usize, stored, 8);
    if (usize < 4 || usize > (1ull << 31)) return false;
    plain.resize((size_t)usize);
    const size_t n = zstd_decompress_kept(plain.data(), plain.size(), stored + 8, stored_size - 8);   // (HK1)
    if (ZSTD_isError(n) || n != plain.size()) return false;
    *payload = plain.data();
    *payload_size = plain.size();
    return true;
}

// ---- (2026-12-24, TURBO11 / GM1, GM2, SL1, SL2: spirv_lean.h) the translated shaders made leaner on their way to the driver ----
namespace {
std::atomic<int64_t> lean_modules{0}, lean_seen{0}, lean_ns{0}, lean_loads{0}, lean_own{0}, lean_signs{0}, lean_perspective{0}, lean_words_in{0}, lean_words_out{0};
}
uint32_t spirv_lean_passes() {
    static const uint32_t passes = [] {
        const char* e = getenv("RX_VK_SPV_LEAN");
        uint32_t n = e && *e ? (uint32_t)atoi(e) & spirv_lean::kAll : spirv_lean::kAll;
#ifndef __PROSPERO__
        n = e ? n & ~spirv_lean::kPointers : 0;   // (made for the console: its page table's windows, its driver)
#endif
        if (env_on("RX_VK_NO_FOLLOW")) n &= ~spirv_lean::kPointers;   // (no page table)
        return n;
    }();
    return passes;
}
void spirv_lean_code(VkShaderModuleCreateInfo& ci, std::vector<uint32_t>& kept) {
    const uint32_t passes = spirv_lean_passes();
    if (!passes || ci.codeSize < 24 || ci.pCode[2]) return;   // (the translator's alone: no other maker's modules say 0 there)
    static thread_local spirv_lean::Scratch scratch;
    const auto t0 = std::chrono::steady_clock::now();
    spirv_lean::Info i{};
    const bool leaner = spirv_lean::rewrite(ci.pCode, ci.codeSize / 4, passes, kept, scratch, &i);
    lean_seen.fetch_add(1, std::memory_order_relaxed);
    if (leaner) {
        lean_modules.fetch_add(1, std::memory_order_relaxed);
        lean_loads.fetch_add(i.loads, std::memory_order_relaxed), lean_own.fetch_add(i.own, std::memory_order_relaxed);
        lean_signs.fetch_add(i.signs, std::memory_order_relaxed), lean_perspective.fetch_add(i.perspective, std::memory_order_relaxed);
        lean_words_in.fetch_add((int64_t)ci.codeSize / 4, std::memory_order_relaxed), lean_words_out.fetch_add((int64_t)kept.size(), std::memory_order_relaxed);
        ci.codeSize = kept.size() * 4, ci.pCode = kept.data();
    }
    lean_ns.fetch_add(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count(), std::memory_order_relaxed);
}
static uint64_t pipe_files_stamp_of(uint32_t version) {
    const uint32_t passes = spirv_lean_passes();
    return passes ? program_cache_stamp() ^ ((uint64_t)version << 8 | passes) * 0x9e3779b97f4a7c15ull : program_cache_stamp();
}
uint64_t pipe_files_stamp() { return pipe_files_stamp_of(spirv_lean::kVersion); }
uint64_t pipe_files_stamp_kept() { return pipe_files_stamp_of(spirv_lean::kKept); }
std::string pipe_files_path(const char* name) {
    // (a folder of their own, beside the others: RX_VK_SPV_LEAN=0 finds those as they were)
    if (!spirv_lean_passes()) return cache_path(name);
    (void)cache_path("");
    return game_sub_path("cache/lean", name);
}
void spirv_lean_log() {
    const int64_t seen = lean_seen.load();
    if (!seen) return;
    logf("vk: leaner shaders (RX_VK_SPV_LEAN=%u): %lld modules given to the driver, %lld made leaner (%.1f MB -> %.1f MB, %.2f ms each): %lld pointer load functions by the "
         "page table alone (GM1), %lld loads of lights from their buffer (GM2), %lld signs (SL1), %lld attributes' perspective (SL2)", spirv_lean_passes(),
         (long long)seen, (long long)lean_modules.load(), lean_words_in.load() / 262144.0, lean_words_out.load() / 262144.0,
         lean_ns.load() / 1e6 / (double)seen, (long long)lean_loads.load(), (long long)lean_own.load(), (long long)lean_signs.load(),
         (long long)lean_perspective.load());
}

/// The kept variants of key read from the file (in: a handle on it, used under mu when given) and made ready, to variants
// ---- (PS5 heap) Lazy shader modules ----
// klog_7's heap report (host/ps5/heap_prof.c): of ~2.0 GB in use, ~356 MB were VkShaderModules of the programs the program cache
// read (radv's vk_common_CreateShaderModule keeps a copy of the SPIR-V in each), kept for the session for the pipelines a
// program may still need. Here a stage read from the cache keeps its SPIR-V zstd-packed (a fraction of its size), and its
// module is a stand-in: the packing's address with the low bit set, which no driver handle has (they are aligned pointers).
// vkCreateGraphicsPipelines and vkCreateComputePipelines (the loaded pointers, vkx) are wrapped: a stage with a stand-in gets a
// real module made from the packed SPIR-V for that call, destroyed when it returns (Vulkan allows it once the pipeline is
// made; the driver's pipeline cache keys the SPIR-V's hash, the same as before). vkDestroyShaderModule leaves stand-ins alone:
// the packing goes with the stage (Stage::packed). Programs translated here make their modules as before.
// RX_VK_LAZY_MODULES=0: off (default on on the PS5, off elsewhere; =1 on any GPU)
struct PackedSpirv {
    std::vector<uint8_t> z;
    size_t words = 0;
    uint64_t key = 0;
    // (LAZYDISK1) z empty: the SPIR-V is read from its place in longshot_programs.bin for each build (Stage::code_at), the
    // record's head checked first (its place and stored size)
    int64_t at = 0, record_at = 0;
    uint64_t record_size = 0;
};
bool driver_faulted_program(uint64_t key);                                                         // (vk_draw.cpp)
bool lazy_modules_on() {
    static const bool on = [] {
        if (const char* e = getenv("RX_VK_LAZY_MODULES")) return atoi(e) != 0;
#ifdef __PROSPERO__
        return true;
#else
        return false;
#endif
    }();
    return on;
}
namespace {
std::atomic<int64_t> lazy_packed_bytes{0}, lazy_plain_bytes{0}, lazy_made{0};
std::atomic<int64_t> lazy_filed{0}, lazy_filed_bytes{0}, lazy_file_reads{0}, lazy_file_ns{0}, lazy_file_bad{0};   // (LAZYDISK1)
#ifdef __PROSPERO__
/// (LAZYDISK1) n bytes of longshot_programs.bin at a place, through a handle of its own (pread: any number of threads at once)
bool lazy_file_read(int64_t at, void* dst, size_t n) {
    static const int fd = ::open(disk_path.c_str(), O_RDONLY);
    if (fd < 0) return false;
    for (size_t got = 0; got < n;) {
        const ssize_t r = ::pread(fd, (uint8_t*)dst + got, n - got, (off_t)(at + (int64_t)got));
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return false;
        got += (size_t)r;
    }
    return true;
}
/// The SPIR-V of a stand-in kept by its place: its record's head as it was when it was read in, and a SPIR-V module there
bool lazy_file_spirv(const PackedSpirv& p, std::vector<uint32_t>& spirv) {
    const auto t0 = std::chrono::steady_clock::now();
    const int64_t head_size = (int64_t)(disk_zstd ? kZstdHead : 16);
    bool ok = false;
    for (int k = 0; k < 3 && !ok; k++) {   // (a read that fails is tried again: the pipeline it is for would be left out for good)
        uint64_t head[2]{};
        ok = lazy_file_read(p.record_at - head_size, head, sizeof head) && head[0] == p.key && head[1] == p.record_size &&
             lazy_file_read(p.at, spirv.data(), spirv.size() * 4) && !spirv.empty() && spirv[0] == 0x07230203u;
    }
    lazy_file_reads.fetch_add(1, std::memory_order_relaxed);
    lazy_file_ns.fetch_add(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count(),
                           std::memory_order_relaxed);
    if (!ok && lazy_file_bad.fetch_add(1, std::memory_order_relaxed) < 20)
        logf("vk: program cache: the code of program %016llx at %lld did not read: its pipeline is not made (LAZYDISK1; "
             "RX_VK_LAZY_FILE=0 keeps it in memory)", (unsigned long long)p.key, (long long)p.at);
    return ok;
}
#endif
bool lazy_tagged(VkShaderModule m) { return ((uintptr_t)m & 1) != 0; }
const PackedSpirv* lazy_of(VkShaderModule m) { return reinterpret_cast<const PackedSpirv*>((uintptr_t)m & ~(uintptr_t)1); }
/// The stand-in for a stage's SPIR-V, packed into st.packed; null when the program is one the driver faulted on (as make_module)
VkShaderModule lazy_pack(Stage& st, const std::vector<uint32_t>& spirv, uint64_t key) {
    if (driver_faulted_program(key)) return VK_NULL_HANDLE;
    // (packed into a buffer kept by the thread, then copied to one of the exact size: a worst-case buffer for each stage, shrunk
    // after, left a hole in the heap between the long-lived blocks each time; klog_8: 1.93 GB mapped for 1.19 GB in use)
    static thread_local std::vector<uint8_t> scratch;
    scratch.resize(ZSTD_compressBound(spirv.size() * 4));
    const size_t n = zstd_compress_kept(scratch.data(), scratch.size(), spirv.data(), spirv.size() * 4, 1);   // (HK1)
    if (ZSTD_isError(n)) return VK_NULL_HANDLE;
    auto p = std::make_shared<PackedSpirv>();
    p->words = spirv.size(), p->key = key;
    p->z.assign(scratch.data(), scratch.data() + n);
    if (scratch.capacity() > (16u << 20)) std::vector<uint8_t>().swap(scratch);
    lazy_packed_bytes += (int64_t)n, lazy_plain_bytes += (int64_t)(spirv.size() * 4);
    st.packed = p;
    return reinterpret_cast<VkShaderModule>((uintptr_t)p.get() | 1);
}
thread_local uint8_t* lazy_id_to = nullptr;   // (TURBO11.1 / MI2: lazy_id_watch)
thread_local uint32_t* lazy_id_n = nullptr;
/// A real module of a stand-in's SPIR-V (VK_NULL_HANDLE: not made)
VkShaderModule lazy_make(VkShaderModule tagged) {
    const PackedSpirv* p = lazy_of(tagged);
    // (HK1: into a buffer this thread keeps, not one made for every module: radv's module is a copy)
    static thread_local std::vector<uint32_t> kept;
    std::vector<uint32_t> own;
    std::vector<uint32_t>& spirv = heap_keep_on() ? kept : own;
    spirv.resize(p->words);
    struct Shrink {
        std::vector<uint32_t>& v;
        ~Shrink() { if (v.capacity() > (4u << 20)) std::vector<uint32_t>().swap(v); }
    } shrink{spirv};
#ifdef __PROSPERO__
    if (p->z.empty()) {   // (LAZYDISK1)
        if (!lazy_file_spirv(*p, spirv)) return VK_NULL_HANDLE;
    } else
#endif
    {
        const size_t got = zstd_decompress_kept(spirv.data(), spirv.size() * 4, p->z.data(), p->z.size());
        if (ZSTD_isError(got) || got != spirv.size() * 4) return VK_NULL_HANDLE;
    }
    VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    ci.codeSize = spirv.size() * 4, ci.pCode = spirv.data();
    static thread_local std::vector<uint32_t> leaner;   // (TURBO11, GM1)
    spirv_lean_code(ci, leaner);
    Shrink shrink_leaner{leaner};
    VkShaderModule m = VK_NULL_HANDLE;
    // (not the guarded call: this runs inside guarded_graphics / guarded_compute's armed window, and the guard's jump buffer
    // is one per thread: a guard here would replace theirs and disarm it for the pipeline build. radv's module is a copy)
    if (vkx::vkCreateShaderModule(dev.device, &ci, nullptr, &m) != VK_SUCCESS) return VK_NULL_HANDLE;
    module_id_ask(m, lazy_id_to, lazy_id_n);   // (MI2; nowhere to put it: nothing)
    lazy_made++;
    return m;
}
/// (2026-12-28, LK1) The code behind a stand-in, as the program cache has it. False: it does not read
bool lazy_code(VkShaderModule tagged, std::vector<uint32_t>& spirv) {
    const PackedSpirv* p = lazy_of(tagged);
    spirv.resize(p->words);
#ifdef __PROSPERO__
    if (p->z.empty()) return lazy_file_spirv(*p, spirv);
#endif
    const size_t got = zstd_decompress_kept(spirv.data(), spirv.size() * 4, p->z.data(), p->z.size());
    return !ZSTD_isError(got) && got == spirv.size() * 4;
}
PFN_vkCreateGraphicsPipelines real_graphics = nullptr;
PFN_vkCreateComputePipelines real_compute = nullptr;
PFN_vkDestroyShaderModule real_destroy_module = nullptr;
/// The stages with stand-ins given real modules (copies of the caller's); false when one could not be made
bool lazy_stages(const VkPipelineShaderStageCreateInfo* in, uint32_t n, std::vector<VkPipelineShaderStageCreateInfo>& out,
                 std::vector<VkShaderModule>& temps) {
    out.assign(in, in + n);
    for (VkPipelineShaderStageCreateInfo& si : out) {
        if (!lazy_tagged(si.module)) continue;
        si.module = lazy_make(si.module);
        if (!si.module) return false;
        temps.push_back(si.module);
    }
    return true;
}
void lazy_drop(std::vector<VkShaderModule>& temps) {
    for (VkShaderModule m : temps) real_destroy_module(dev.device, m, nullptr);
}
VKAPI_ATTR VkResult VKAPI_CALL lazy_create_graphics(VkDevice d, VkPipelineCache cache, uint32_t count,
                                                    const VkGraphicsPipelineCreateInfo* ci, const VkAllocationCallbacks* a,
                                                    VkPipeline* out) {
    bool any = false;
    for (uint32_t i = 0; i < count && !any; i++)
        for (uint32_t k = 0; k < ci[i].stageCount && !any; k++) any = lazy_tagged(ci[i].pStages[k].module);
    if (!any) return real_graphics(d, cache, count, ci, a, out);
    std::vector<VkGraphicsPipelineCreateInfo> c2(ci, ci + count);
    std::vector<std::vector<VkPipelineShaderStageCreateInfo>> st(count);
    std::vector<VkShaderModule> temps;
    for (uint32_t i = 0; i < count; i++) {
        if (!lazy_stages(ci[i].pStages, ci[i].stageCount, st[i], temps)) {
            lazy_drop(temps);
            for (uint32_t k = 0; k < count; k++) out[k] = VK_NULL_HANDLE;
            return VK_ERROR_OUT_OF_HOST_MEMORY;
        }
        c2[i].pStages = st[i].data();
    }
    const VkResult r = real_graphics(d, cache, count, c2.data(), a, out);
    lazy_drop(temps);
    return r;
}
VKAPI_ATTR VkResult VKAPI_CALL lazy_create_compute(VkDevice d, VkPipelineCache cache, uint32_t count,
                                                   const VkComputePipelineCreateInfo* ci, const VkAllocationCallbacks* a,
                                                   VkPipeline* out) {
    bool any = false;
    for (uint32_t i = 0; i < count && !any; i++) any = lazy_tagged(ci[i].stage.module);
    if (!any) return real_compute(d, cache, count, ci, a, out);
    std::vector<VkComputePipelineCreateInfo> c2(ci, ci + count);
    std::vector<VkShaderModule> temps;
    for (uint32_t i = 0; i < count; i++) {
        if (!lazy_tagged(c2[i].stage.module)) continue;
        c2[i].stage.module = lazy_make(c2[i].stage.module);
        if (!c2[i].stage.module) {
            lazy_drop(temps);
            for (uint32_t k = 0; k < count; k++) out[k] = VK_NULL_HANDLE;
            return VK_ERROR_OUT_OF_HOST_MEMORY;
        }
        temps.push_back(c2[i].stage.module);
    }
    const VkResult r = real_compute(d, cache, count, c2.data(), a, out);
    lazy_drop(temps);
    return r;
}
VKAPI_ATTR void VKAPI_CALL lazy_destroy_module(VkDevice d, VkShaderModule m, const VkAllocationCallbacks* a) {
    if (lazy_tagged(m)) return;   // (a stand-in: its packing goes with its stage)
    real_destroy_module(d, m, a);
}
// (2026-11-21, base PS5 heap) A stage whose stand-in is let go (program_cache_drop_loaded / program_cache_drop_modules, after its
// program's noted pipelines were built) gave back nothing here: vkDestroyShaderModule leaves stand-ins alone and the packed
// SPIR-V stayed in Stage::packed for the session (klog_56: ~306 MB packed in all, the heap ~200 MB over klog_52's as the program
// cache grew). A pipeline built later for such a program already makes its modules again from the file (module_remake: the
// stage's module is null either way), so the packing is not read again: it goes, a few seconds later (kPackedGrace), in case a
// build that took the stand-in before it was let go is still making its module from it. RX_VK_DROP_PACKED=0: kept, as before
bool drop_packed_on() {
    static const bool on = !getenv("RX_VK_DROP_PACKED") || env_on("RX_VK_DROP_PACKED");
    return on;
}
constexpr std::chrono::seconds kPackedGrace{10};
std::mutex grave_mu;
std::deque<std::pair<std::chrono::steady_clock::time_point, std::shared_ptr<const PackedSpirv>>> grave;
std::atomic<int64_t> grave_freed_n{0}, grave_freed_bytes{0};
void grave_sweep_locked(std::chrono::steady_clock::time_point now) {
    while (!grave.empty() && now - grave.front().first >= kPackedGrace) {
        if (grave.front().second) {
            const int64_t b = (int64_t)grave.front().second->z.size();
            grave_freed_n.fetch_add(1, std::memory_order_relaxed), grave_freed_bytes.fetch_add(b, std::memory_order_relaxed);
            lazy_packed_bytes -= b;
        }
        grave.pop_front();
    }
}
/// The stage's packing, its stand-in let go (st.module is about to be nulled by the caller): freed after kPackedGrace
void lazy_retire(Stage& st) {
    if (!st.packed || !drop_packed_on()) return;
    const auto now = std::chrono::steady_clock::now();
    std::lock_guard lk(grave_mu);
    grave_sweep_locked(now);
    grave.emplace_back(now, std::move(st.packed));
    st.packed.reset();
}
void grave_sweep() {
    std::lock_guard lk(grave_mu);
    grave_sweep_locked(std::chrono::steady_clock::now());
}
}  // namespace
// (2026-12-16, LAZYDISK1) The programs kept ready before the title (the ~2,300 mesh fallback ones) keep their modules for the
// session: program_cache_drop_loaded leaves a fallback program alone, and program_cache_drop_modules is Linux's. Their SPIR-V,
// packed, was the heap's largest owner: ~315 MB from the title to the end of every run (test.log: 200 MiB under one caller of
// program_cache_load_some, "lazy modules: 2296645 KB of SPIR-V kept as 316783 KB packed"). Their pipelines are made by then; a
// new state of one reads its two stages from longshot_programs.bin on the worker that builds it (a millisecond or so each).
// Once, as play starts. The packing let go waits kPackedGrace, for a build that took the stand-in just before.
// RX_VK_LAZY_FILE=0: kept in memory, as before
void lazy_modules_to_file() {
#ifdef __PROSPERO__
    static const bool on = !getenv("RX_VK_LAZY_FILE") || env_on("RX_VK_LAZY_FILE");
    if (!on || !lazy_modules_on() || !drop_packed_on() || disk_zstd || disk_path.empty()) return;
    program_cache_flush();
    uint32_t probe[2]{};
    if (!lazy_file_read(0, probe, sizeof probe)) {
        logf("vk: program cache: no second handle on %s: the programs' code stays in memory (LAZYDISK1)", disk_path.c_str());
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    size_t progs = 0, stages = 0;
    int64_t bytes = 0;
    {
        std::lock_guard sk(shader_mu);
        std::lock_guard lk(grave_mu);
        for (auto& kv : programs)
            for (auto& up : kv.second) {
                if (!up || !up->ready.load(std::memory_order_acquire) || up->failed) continue;
                bool any = false;
                for (Stage& st : up->stages) {
                    if (!st.packed || st.packed->z.empty() || !lazy_tagged(st.module) || !st.code_words || !st.code_at || !st.record_size)
                        continue;
                    auto p = std::make_shared<PackedSpirv>();
                    p->words = (size_t)st.code_words, p->key = up->key;
                    p->at = st.code_at, p->record_at = st.record_at, p->record_size = st.record_size;
                    bytes += (int64_t)st.packed->z.size();
                    // (a build reads the module once: the old stand-in, alive in the grave for now, or this one)
                    std::shared_ptr<const PackedSpirv> old = std::move(st.packed);
                    st.packed = p;
                    st.module = reinterpret_cast<VkShaderModule>((uintptr_t)p.get() | 1);
                    grave.emplace_back(now, std::move(old));
                    stages++, any = true;
                }
                progs += any;
            }
    }
    lazy_filed += (int64_t)stages, lazy_filed_bytes += bytes;
    if (stages)
        logf("vk: program cache: the code of %zu programs kept ready (%zu stages, %lld MB packed) read from the file when a new pipeline "
             "needs it, not kept in memory (LAZYDISK1; RX_VK_LAZY_FILE=0: kept)", progs, stages, (long long)(bytes >> 20));
#endif
}
/// (2026-12-28, LK1) Whether p's leaner code is another than the rules' version before made of it (spirv_lean.h kKept): a stage of it loads through a pointer (TW1:
/// the second window's place). What the caches keep of any other program still stands, each pipeline being found by its code
bool spirv_lean_changed(const Program& p) {
    if (!(spirv_lean_passes() & spirv_lean::kPointers)) return false;
    static thread_local std::vector<uint32_t> code, leaner;
    static thread_local spirv_lean::Scratch scratch;
    for (const Stage& st : p.stages) {
        if (!st.info.uses_global_memory || !st.module) continue;
        if (!lazy_tagged(st.module) || !lazy_code(st.module, code)) return true;   // (not to be looked at: made again)
        spirv_lean::Info i{};
        if (spirv_lean::rewrite(code.data(), code.size(), spirv_lean_passes(), leaner, scratch, &i) && i.loads) return true;
    }
    return false;
}
void lazy_modules_install() {
    if (!lazy_modules_on() || real_graphics) return;
    real_graphics = vkx::vkCreateGraphicsPipelines, real_compute = vkx::vkCreateComputePipelines;
    real_destroy_module = vkx::vkDestroyShaderModule;
    if (!real_graphics || !real_compute || !real_destroy_module) return;
    vkx::vkCreateGraphicsPipelines = lazy_create_graphics;
    vkx::vkCreateComputePipelines = lazy_create_compute;
    vkx::vkDestroyShaderModule = lazy_destroy_module;
    logf("vk: shader modules of the programs read from the program cache made only for their builds: their SPIR-V kept packed "
         "(RX_VK_LAZY_MODULES=0: a module each, as before)");
}
void lazy_modules_report() {
    if (!lazy_modules_on()) return;
    grave_sweep();
    if (drop_packed_on() && grave_freed_n.load(std::memory_order_relaxed))
        logf("vk: heap report: %lld packed SPIR-V of stages whose modules were let go freed, %lld KB (RX_VK_DROP_PACKED=0 keeps them)",
             (long long)grave_freed_n.load(std::memory_order_relaxed), (long long)(grave_freed_bytes.load(std::memory_order_relaxed) >> 10));
    if (lazy_filed.load(std::memory_order_relaxed))
        logf("vk: heap report: %lld stages' code kept by its place in the file, %lld MB not in memory; %lld read for builds, %.2f ms each, "
             "%lld failed (LAZYDISK1)", (long long)lazy_filed.load(), (long long)(lazy_filed_bytes.load() >> 20),
             (long long)lazy_file_reads.load(), lazy_file_reads.load() ? lazy_file_ns.load() / 1e6 / (double)lazy_file_reads.load() : 0.0,
             (long long)lazy_file_bad.load());
    logf("vk: heap report: lazy modules: %lld KB of SPIR-V kept as %lld KB packed, %lld modules made for builds",
         (long long)(lazy_plain_bytes.load() >> 10), (long long)(lazy_packed_bytes.load() >> 10), (long long)lazy_made.load());
}
// (2026-11-26, PC1) what the programs in memory hold on the heap, by member (an estimate from sizes and capacities): 42/43.log
// showed ~450 MiB under the program records' reads, not named by any other report line
std::atomic<int64_t> c1_before{0}, c1_after{0}, c1_trimmed{0};   // (PC1, c1_trim below)
extern std::atomic<int64_t> info_before, info_after;   // (PC2, below)
int64_t info_lists_bytes(const Shader::Info& i);
void program_records_report() {
    int64_t lists = 0, progs = 0, stages = 0, stage_vec = 0, c1 = 0, c1_max = 0, handles = 0, legacy = 0, spill = 0, other = 0;
    {
        std::lock_guard sk(shader_mu);
        for (const auto& kv : programs)
            for (const auto& up : kv.second) {
                if (!up) continue;
                const Program& p = *up;
                progs++;
                other += (int64_t)(sizeof(Program) + p.answers.capacity() * sizeof(Program::Answer) + p.questions.capacity() +
                                   p.binding_types.capacity() * sizeof(VkDescriptorType) + p.fallback_compute.capacity() * sizeof(VkPipeline));
                stage_vec += (int64_t)(p.stages.capacity() * sizeof(Stage));
                for (const Stage& st : p.stages) {
                    stages++;
                    c1 += (int64_t)st.c1.capacity(), c1_max = std::max<int64_t>(c1_max, (int64_t)st.c1.capacity());
                    handles += (int64_t)(st.info.handle_programs.capacity() * sizeof(std::vector<uint32_t>));
                    for (const auto& h : st.info.handle_programs) handles += (int64_t)(h.capacity() * 4);
                    legacy += (int64_t)st.info.legacy_stores_mapping.size() * 48;
                    const Shader::Info& i = st.info;
                    lists += info_lists_bytes(i);
                    if (i.texture_descriptors.capacity() > 12) spill += (int64_t)(i.texture_descriptors.capacity() * sizeof(i.texture_descriptors[0]));
                    if (i.image_descriptors.capacity() > 4) spill += (int64_t)(i.image_descriptors.capacity() * sizeof(i.image_descriptors[0]));
                    if (i.texture_buffer_descriptors.capacity() > 6) spill += (int64_t)(i.texture_buffer_descriptors.capacity() * sizeof(i.texture_buffer_descriptors[0]));
                    if (i.image_buffer_descriptors.capacity() > 2) spill += (int64_t)(i.image_buffer_descriptors.capacity() * sizeof(i.image_buffer_descriptors[0]));
                }
            }
    }
    logf("vk: heap report: program records: %lld programs, %lld stages (%zu bytes each): stage arrays %lld KB, c1 %lld KB (largest %lld), "
         "handle programs %lld KB, legacy stores ~%lld KB, descriptor lists past their inline room %lld KB, the rest ~%lld KB; "
         "c1 trimmed in %lld stages, %lld -> %lld KB (RX_VK_C1_TRIM); descriptor lists %lld KB in all, those read shrunk %lld -> %lld KB "
         "(RX_VK_INFO_SHRINK)",
         (long long)progs, (long long)stages, sizeof(Stage), (long long)(stage_vec >> 10), (long long)(c1 >> 10), (long long)c1_max,
         (long long)(handles >> 10), (long long)(legacy >> 10), (long long)(spill >> 10), (long long)(other >> 10),
         (long long)c1_trimmed.load(), (long long)(c1_before.load() >> 10), (long long)(c1_after.load() >> 10), (long long)(lists >> 10),
         (long long)(info_before.load() >> 10), (long long)(info_after.load() >> 10));
}

// (2026-11-26, PC1) RX_VK_C1_TRIM=1 (off by default): a stage read from the file keeps only the part of its c1 constants
// (the code area's tail) its SPIR-V reads, constant_buffer_used_sizes[1] rounded up to 16 bytes; the draw binds what is
// kept (vk_draw.cpp, index 1) and zeros to 16. Left whole: a stage with handle programs (they read c1 at any offset), one that
// reads c1 indirectly (the recompiler marks those 64 KiB used) and a stage whose used size is past what it has. Only read
// stages: a translated one is written to the file whole first (program_cache_save)
void c1_trim(Stage& st) {
    static const bool on = env_on("RX_VK_C1_TRIM");
    if (!on || st.c1.empty() || !st.info.handle_programs.empty()) return;
    const uint64_t used = (st.info.constant_buffer_used_sizes[1] + 15ull) & ~15ull;
    if (used >= st.c1.size()) return;
    c1_before += (int64_t)st.c1.capacity();
    st.c1.resize((size_t)used);
    st.c1.shrink_to_fit();
    c1_after += (int64_t)st.c1.capacity();
    c1_trimmed++;
}

// (2026-11-26, PC2) RX_VK_INFO_SHRINK (on; =0 off): the descriptor lists of a stage read from the file down to what they
// hold. Eden's boost::container small_vector and static_vector are std::vectors here (gpu/vk/compat, in the translator's stamp:
// not changed) whose constructors reserve their inline size: 64 storage buffers, 18 constant buffers, 12 textures, 6 texture
// buffers, 4 images, 2 image buffers, on the heap for every Shader::Info made. 45.log: ~360 MiB under Info::Info from the
// program cache's reads, most of it room never used. Nothing appends to them after the read
std::atomic<int64_t> info_before{0}, info_after{0};
template <typename V> int64_t list_cap(const V& v) { return (int64_t)(v.capacity() * sizeof(typename V::value_type)); }
int64_t info_lists_bytes(const Shader::Info& i) {
    return list_cap(i.constant_buffer_descriptors) + list_cap(i.storage_buffers_descriptors) + list_cap(i.texture_buffer_descriptors) +
           list_cap(i.image_buffer_descriptors) + list_cap(i.texture_descriptors) + list_cap(i.image_descriptors);
}
void info_shrink(Shader::Info& i) {
    static const bool on = !getenv("RX_VK_INFO_SHRINK") || env_on("RX_VK_INFO_SHRINK");   // (on by default since 46.log)
    if (!on) return;
    info_before += info_lists_bytes(i);
    i.constant_buffer_descriptors.shrink_to_fit();
    i.storage_buffers_descriptors.shrink_to_fit();
    i.texture_buffer_descriptors.shrink_to_fit();
    i.image_buffer_descriptors.shrink_to_fit();
    i.texture_descriptors.shrink_to_fit();
    i.image_descriptors.shrink_to_fit();
    i.handle_programs.shrink_to_fit();
    info_after += info_lists_bytes(i);
}

/// (longshot) n bytes at a place of the cache file. On the console with pread, past the C library's small buffer (PW1: 4 KB)
bool cache_read_at(FILE* in, int64_t at, void* dst, size_t n) {
#ifdef __PROSPERO__
    const int fd = fileno(in);
    for (size_t got = 0; got < n;) {
        const ssize_t r = ::pread(fd, (uint8_t*)dst + got, n - got, (off_t)(at + (int64_t)got));
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return false;
        got += (size_t)r;
    }
    return true;
#else
    return _fseeki64(in, at, SEEK_SET) == 0 && fread(dst, 1, n, in) == n;
#endif
}
void program_cache_read(FILE* in, std::mutex* mu, uint64_t key, const std::vector<DiskRecord>& recs,
                        std::vector<std::unique_ptr<Program>>& variants) {
    program_cache_flush();   // (PS5: a record still held is not in the file to read: kDiskHold)
    for (const DiskRecord& d : recs) {
        // (the census: the records each thread reads, and those read in play, vk_programs.h)
        struct Counted {
            const std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
            ~Counted() {
                const int64_t ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count();
                use_counters.loads++, use_counters.load_ns += ns;
                if (programs_in_play.load(std::memory_order_relaxed) && !use_counters.background) census.play_loads++, census.play_load_ns += ns;
            }
        } counted;
        const size_t head_size = disk_zstd ? kZstdHead : 16;
        // (PS5 heap: the record's bytes, its unpacked payload and each stage's SPIR-V in buffers the thread keeps from one record
        // to the next. Made and freed for every record, between the program's long-lived blocks, they left the heap 1.93 GB
        // mapped for 1.19 GB in use in klog_8; the platform heap gives back only whole free segments)
        static thread_local std::vector<uint8_t> data_kept, plain_kept;
        static thread_local std::vector<uint32_t> spirv_kept;
        struct Shrink {   // (a record past 16 MB does not keep its size for the thread's later ones)
            ~Shrink() {
                if (data_kept.capacity() > (16u << 20)) std::vector<uint8_t>().swap(data_kept);
                if (plain_kept.capacity() > (16u << 20)) std::vector<uint8_t>().swap(plain_kept);
                if (spirv_kept.capacity() > (4u << 20)) std::vector<uint32_t>().swap(spirv_kept);
            }
        } shrink;
        data_kept.resize(head_size + d.size);   // (with its head: the key, size and kind are checked against the file's)
        std::vector<uint8_t>& data = data_kept;
        {
            std::unique_lock<std::mutex> lk;
            if (mu) lk = std::unique_lock<std::mutex>(*mu);
            if (!cache_read_at(in, d.at - (int64_t)head_size, data.data(), data.size())) continue;
        }
        uint64_t head[2];
        std::memcpy(head, data.data(), 16);
        uint32_t kind = 0;
        if (disk_zstd) std::memcpy(&kind, data.data() + 16, 4);
        if (head[0] != key || head[1] != d.size || (disk_zstd && kind != d.kind)) {
            static std::atomic<int> logged{0};
            if (logged++ < 20)
                logf("vk: program cache: no record of program %016llx at %lld as the index said: translated again", (unsigned long long)key,
                     (long long)d.at);
            continue;
        }
        plain_kept.clear();
        std::vector<uint8_t>& plain = plain_kept;
        const uint8_t* payload = nullptr;
        size_t payload_size = 0;
        if (!program_cache_payload(data.data() + head_size, d.size, d.kind, plain, &payload, &payload_size)) {
            static std::atomic<int> logged{0};
            if (logged++ < 20)
                logf("vk: program cache: the compressed record of program %016llx at %lld did not unpack: translated again",
                     (unsigned long long)key, (long long)d.at);
            continue;
        }
        Reader r{payload, payload + payload_size};
        auto p = std::make_unique<Program>();
        p->key = key;
        get_head(r, *p);
        p->variant = answers_hash(*p);
        const uint64_t n = r.count(1);
        bool ok = !r.bad && n <= 8;   // (a program has at most a few stages)
        for (uint64_t k = 0; ok && k < n; k++) {
            p->stages.emplace_back();
            Stage& st = p->stages.back();
            st.nvn_stage = r.get<int>();
            st.vk_stage = r.get<VkShaderStageFlagBits>();
            const uint8_t* const code_p = r.p;
            std::vector<uint32_t>& spirv = spirv_kept;
            r.list(spirv);
            if (!(d.kind & kCompressedKind) && !spirv.empty()) {
                st.code_at = d.at + (int64_t)(code_p + 8 - payload);
                st.code_words = spirv.size();
                st.record_at = d.at, st.record_size = d.size;
            }
            r.list(st.c1);
            get_info(r, st.info);
            if (!r.bad) c1_trim(st), info_shrink(st.info);   // (PC1, PC2)
            if (r.bad || spirv.empty()) {
                ok = false;
                break;
            }
            st.module = lazy_modules_on() ? lazy_pack(st, spirv, key) : make_module(spirv, key, nullptr);
            st.phis = fallback_size::spirv_phis(spirv.data(), spirv.size());
            ok = ok && st.module;
        }
        ok = ok && answers_fit(*p, p->answers);   // (longshot: an answer past the stages or their slots: not this record)
        if (!ok) {
            static std::atomic<int> logged{0};
            // Program owns the stage containers, but their Vulkan handles are not RAII-managed.
            for (Stage& st : p->stages) {
                if (st.module) {
                    vkDestroyShaderModule(dev.device, st.module, nullptr);
                    st.module = VK_NULL_HANDLE;
                }
            }
            if (r.bad && logged++ < 20)
                logf("vk: program cache: the record of program %016llx at %lld (%zu bytes) is not whole: left out, translated again",
                     (unsigned long long)key, (long long)d.at, d.size);
            continue;
        }
        p->ready.store(true, std::memory_order_release);
        variants.push_back(std::move(p));
        st_cache_hits++;
    }
}

// ---- (longshot) A compute program's kept variants, read at its first dispatch without their code. A key has up to 64 kept
// variants (the texture answers the prepare tried), and the dispatch runs one: which one is decided from each variant's answers
// and its stage's descriptors (vk_shader.cpp still_valid), not from its SPIR-V. Reading every variant whole and making a module
// of each was half of what a first dispatch cost on the thread replaying (RTX 3090, a tour with no compute program kept ready:
// 148 first dispatches read 865 variants, 111 MB, 541 ms of their 1,048 ms; a 64-variant program 48 to 72 ms). Now each
// variant's head and descriptors are read by position around its SPIR-V, the program is given to the pick as it is, and the
// one the dispatch takes gets its code read and its module made (program_cache_complete). RX_VK_LOAD_ALL_VARIANTS=1: every
// variant whole, as before ----
// (where the code of a program read without it is: kept in the program itself, Program::code_at and code_words, not in a table
// by the program's address, which a program let go and another made at the same address would find a stale entry in)
namespace {
std::mutex light_mu;
}   // namespace
/// A kept record's program without its code. nullptr: not a record to read this way (more than one stage, a head longer than
/// kFront or a tail longer than kTailMost, one that does not read): it is read whole, as before
std::unique_ptr<Program> program_cache_read_light(FILE* in, std::mutex* mu, uint64_t key, const DiskRecord& d) {
    program_cache_flush();   // (PW1b: what a preparation holds goes out first: a held record is not in the file yet)
    // (the compressed cache, RX_VK_PROGRAM_CACHE_ZSTD: a record is one zstd frame behind a 20-byte head, and nothing in it has
    // a place of its own in the file. Not a record to read this way: the caller reads it whole, program_cache_read unpacks it)
    if (disk_zstd) return nullptr;
    constexpr size_t kFront = 4096, kTailMost = 8u << 20;
    struct Counted {   // (the census, as program_cache_read counts)
        const std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
        ~Counted() {
            const int64_t ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count();
            use_counters.loads++, use_counters.load_ns += ns;
            if (programs_in_play.load(std::memory_order_relaxed) && !use_counters.background) census.play_loads++, census.play_load_ns += ns;
        }
    } counted;
    std::vector<uint8_t> front(16 + std::min(d.size, kFront));
    {
        std::unique_lock<std::mutex> lk;
        if (mu) lk = std::unique_lock<std::mutex>(*mu);
        if (!cache_read_at(in, d.at - 16, front.data(), front.size())) return nullptr;
    }
    uint64_t head[2];
    std::memcpy(head, front.data(), 16);
    if (head[0] != key || head[1] != d.size) return nullptr;
    Reader r{front.data() + 16, front.data() + front.size()};
    auto p = std::make_unique<Program>();
    p->key = key;
    get_head(r, *p);
    p->variant = answers_hash(*p);
    if (r.get<uint64_t>() != 1 || r.bad || !p->compute) return nullptr;   // (one stage: a compute program's)
    p->stages.emplace_back();
    Stage& st = p->stages.back();
    st.nvn_stage = r.get<int>();
    st.vk_stage = r.get<VkShaderStageFlagBits>();
    const uint64_t words = r.get<uint64_t>();
    if (r.bad) return nullptr;
    const size_t code_at = (size_t)(r.p - (front.data() + 16));
    if (!words || words > (d.size - code_at) / 4) return nullptr;
    const size_t tail_at = code_at + (size_t)words * 4;
    if (d.size - tail_at > kTailMost) return nullptr;
    std::vector<uint8_t> tail(d.size - tail_at);
    if (!tail.empty()) {
        std::unique_lock<std::mutex> lk;
        if (mu) lk = std::unique_lock<std::mutex>(*mu);
        if (!cache_read_at(in, d.at + (int64_t)tail_at, tail.data(), tail.size())) return nullptr;
    }
    Reader t{tail.data(), tail.data() + tail.size()};
    t.list(st.c1);
    get_info(t, st.info);
    if (!t.bad) c1_trim(st), info_shrink(st.info);   // (PC1, PC2)
    if (t.bad || !answers_fit(*p, p->answers)) return nullptr;
    p->code_at = d.at + (int64_t)code_at, p->code_words = words;
    p->ready.store(true, std::memory_order_release);
    return p;
}
namespace {
/// (in: a handle on the cache's file, used under mu when given) the code read and the module made. busy: Intel's compiler
/// gate only tried (make_module); while another thread holds it, *busy is set, false comes back and the program is as it was
bool complete_from(Program& p, FILE* in, std::mutex* mu, bool* busy = nullptr) {
    program_cache_flush();   // (PW1b: what a preparation holds goes out first: a held record is not in the file yet)
    if (!p.code_words) return !p.failed;
    const int64_t code_at = p.code_at;
    const uint64_t words = p.code_words;
    std::vector<uint32_t> spirv((size_t)words);
    p.code_words = 0;
    bool ok = in != nullptr;
    if (ok) {
        std::unique_lock<std::mutex> dk;
        if (mu) dk = std::unique_lock<std::mutex>(*mu);
        ok = cache_read_at(in, code_at, spirv.data(), spirv.size() * 4);
    }
    Stage& st = p.stages[0];
    if (ok) st.module = make_module(spirv, p.key, busy);
    if (ok && !st.module && busy && *busy) {   // (not made yet, not failed: a worker completes it, behind the gate)
        p.code_at = code_at, p.code_words = words;
        return false;
    }
    if (!ok || !st.module) {
        static std::atomic<int> logged{0};
        if (logged++ < 20)
            logf("vk: program cache: the code of compute program %016llx at %lld did not read or made no module: left out",
                 (unsigned long long)p.key, (long long)code_at);
        p.failed = true;
        return false;
    }
    st.phis = fallback_size::spirv_phis(spirv.data(), spirv.size());
    module_id_learned(p.key, p.variant, st.module);   // (the next run's load makes its pipeline without this read: vk_programs.h)
    return true;
}
}   // namespace
void lazy_id_watch(uint8_t* id, uint32_t* n) { lazy_id_to = id, lazy_id_n = n; }   // (TURBO11.1 / MI2: vk_programs.h)
bool program_cache_complete(Program& p) {
    std::lock_guard lk(light_mu);
    return complete_from(p, disk_in, &disk_mu);
}
/// (the dispatch's, on the replay thread) program_cache_complete with Intel's compiler gate only tried: while a worker holds
/// it, *busy is set, false comes back and the program is left as it was, for a worker to complete (vk_draw.cpp dispatch)
bool program_cache_complete_ask(Program& p, bool* busy) {
    *busy = false;
    std::lock_guard lk(light_mu);
    return complete_from(p, disk_in, &disk_mu, busy);
}
/// (the load at a program's create call, vk_programs.cpp) the same for a program no other thread has yet, with the worker's
/// own handle on the file: neither light_mu nor disk_mu is held through its read, which a dispatch on the replay's thread
/// would wait behind
bool program_cache_complete_unshared(Program& p, FILE* in) {
    return complete_from(p, in, nullptr);
}

/// (shader_mu held) the kept variants of key go to its list, ready, once
void program_cache_load(uint64_t key, std::vector<std::unique_ptr<Program>>& variants, bool keep) {
    disk_init();
#ifdef __PROSPERO__
    {
        static std::atomic<uint64_t> pc_calls{0};
        static std::atomic<int> pc_bad{0};
        const uint64_t c = pc_calls.fetch_add(1, std::memory_order_relaxed) + 1;
        if (c > 90 && (c & 63u) == 0) {
            const int64_t born = pc_born_ns.load(std::memory_order_acquire);
            const int64_t now = std::chrono::duration_cast<std::chrono::nanoseconds>(
                                    std::chrono::steady_clock::now().time_since_epoch()).count();
            if (born && now - born >= 75000000000LL && !pc_load_ok()) {
                if (pc_bad.fetch_add(1, std::memory_order_relaxed) + 1 >= 2) std::_Exit(11);
                return;
            }
        }
    }
#endif
    if (!disk_on) return;
    // (a load the game's create call queued for this key (vk_programs.cpp) is run or waited for here, and what it read is in the
    // list before the rest is looked for: its records are not read twice, and its program is not translated a second time)
    if (!keep) programs_load_wait(key);
    std::vector<DiskRecord> recs;
    {
        std::lock_guard lk(disk_mu);
        auto it = disk_records.find(key);
        if (keep) {   // (borrowed: still on disk for play)
            // (and the records read in already: a program the state list loaded for its notes still has variants no note names,
            // which the prediction lists (program_cache_each walks disk_taken) and borrows. Their pipelines were never built: of
            // 67,106 predicted, 65,449 made, and nothing said why)
            if (it != disk_records.end()) recs = it->second;
            if (const auto t = disk_taken.find(key); t != disk_taken.end()) recs.insert(recs.end(), t->second.begin(), t->second.end());
            if (recs.empty()) return;
        } else {
            if (it == disk_records.end()) return;
            recs = std::move(it->second);
            disk_records.erase(it);
            disk_taken[key].insert(disk_taken[key].end(), recs.begin(), recs.end());
        }
    }
    PROF_EXACT();   // (from disk: a mesh program's too)
    static const bool whole = env_on("RX_VK_LOAD_ALL_VARIANTS");
    if (keep || whole || recs.empty() || !(recs[0].kind & 1)) {
        program_cache_read(disk_in, &disk_mu, key, recs, variants);
        return;
    }
    // (a compute program at its first pick: each variant without its code, in the file's order as before; one that does not
    // read that way, whole)
#ifndef _WIN32
    // (two small reads a variant, anywhere in a file of gigabytes that is seldom in memory: all asked of the disk first, so
    // that it serves them together and not one after the other. A record's head is its first bytes, its descriptors its last)
#ifndef __PROSPERO__   // (PS5: no posix_fadvise in the console's libc; the reads below go as they come)
    if (disk_in)
        for (const DiskRecord& d : recs) {
            posix_fadvise(fileno(disk_in), d.at - 16, 4096, POSIX_FADV_WILLNEED);
            if (d.size > 8192) posix_fadvise(fileno(disk_in), d.at + (int64_t)d.size - 8192, 8192, POSIX_FADV_WILLNEED);
        }
#endif
#endif
    for (const DiskRecord& d : recs) {
        if (std::unique_ptr<Program> p = program_cache_read_light(disk_in, &disk_mu, key, d)) {
            variants.push_back(std::move(p));
            st_cache_hits++;
        } else {
            program_cache_read(disk_in, &disk_mu, key, {d}, variants);
        }
    }
}

// ---- (longshot) The records by position, for the load when the game makes a program (vk_programs.cpp) ----
bool program_cache_has(uint64_t key) {
    disk_init();
    if (!disk_on) return false;
    std::lock_guard lk(disk_mu);
    const auto it = disk_records.find(key);
    return it != disk_records.end() && !it->second.empty();
}
std::vector<DiskRecord> program_cache_records(uint64_t key) {
    disk_init();
    if (!disk_on) return {};
    std::lock_guard lk(disk_mu);
    const auto it = disk_records.find(key);
    return it == disk_records.end() ? std::vector<DiskRecord>{} : it->second;
}
bool program_cache_variant(FILE* in, uint64_t key, const DiskRecord& d, uint64_t* variant) {
    program_cache_flush();   // (PW1b: what a preparation holds goes out first: a held record is not in the file yet)
    if (disk_zstd) return false;   // (a compressed record's head is not read by its place: the caller takes the record whole)
    // (a record's head: its key and size, the kind word, then the answers, which are what its variant is the hash of)
    constexpr size_t kFront = 1024;
    std::vector<uint8_t> front(16 + std::min(d.size, kFront));
    if (!in || _fseeki64(in, d.at - 16, SEEK_SET) || fread(front.data(), 1, front.size(), in) != front.size()) return false;
    uint64_t head[2];
    std::memcpy(head, front.data(), 16);
    if (head[0] != key || head[1] != d.size) return false;
    Reader r{front.data() + 16, front.data() + front.size()};
    Program p;
    r.get<uint32_t>();
    r.list(p.answers);
    if (r.bad) return false;   // (more answers than the front holds: the caller reads the record whole)
    *variant = answers_hash(p);
    return true;
}
std::vector<DiskRecord> program_cache_take(uint64_t key, const std::vector<DiskRecord>& want) {
    std::vector<DiskRecord> taken;
    std::lock_guard lk(disk_mu);
    const auto it = disk_records.find(key);
    if (it == disk_records.end()) return taken;
    auto& have = it->second;
    for (const DiskRecord& w : want) {
        const auto at = std::find_if(have.begin(), have.end(), [&](const DiskRecord& d) { return d.at == w.at; });
        if (at == have.end()) continue;
        taken.push_back(*at);
        have.erase(at);
    }
    auto& gone = disk_taken[key];
    gone.insert(gone.end(), taken.begin(), taken.end());
    if (have.empty()) disk_records.erase(it);
    return taken;
}
std::unordered_set<uint64_t> program_cache_kept_keys() {
    disk_init();
    std::unordered_set<uint64_t> keys;
    if (!disk_on) return keys;
    std::lock_guard lk(disk_mu);
    for (const auto& kv : disk_records)
        if (!kv.second.empty()) keys.insert(kv.first);
    return keys;
}
std::vector<uint64_t> program_cache_compute_keys() {
    disk_init();
    std::vector<uint64_t> keys;
    if (!disk_on) return keys;
    std::lock_guard lk(disk_mu);
    for (const auto& kv : disk_records)
        if (!kv.second.empty() && (kv.second[0].kind & 1)) keys.push_back(kv.first);
    return keys;
}
std::string program_cache_path() {
    disk_init();
    return disk_on ? disk_path : std::string();
}

void (*load_some_progress)(size_t done, size_t total) = nullptr;   // (the start-up bar: vk_draw.cpp precompile_at_create)
/// (the precompile, before the game: vk_draw.cpp) the kept compute programs and those named, ready, each given to fn. The rest of the
/// game's programs stay on disk until a draw asks for one
size_t program_cache_load_some(const std::unordered_set<uint64_t>& wanted, const std::function<void(Program&)>& fn, bool computes,
                               bool fallbacks) {
    program_cache_flush();   // (PW1b: what a preparation holds goes out first: a held record is not in the file yet)
    disk_init();
    // (read and made on several threads, each with a handle of its own on the file: one after the other, the few hundred records
    // (about 200 MB) were a second or more of the start before the first pipeline was built, a CPU or the disk at a time)
    std::vector<std::pair<uint64_t, std::vector<DiskRecord>>> work;
    if (disk_on) {
        std::lock_guard lk(disk_mu);
        for (auto it = disk_records.begin(); it != disk_records.end();) {
            // (fallbacks: and every program translated for the mesh fallback (kind 4), not only those play has drawn, whatever the
            // compute list says: their compute pipelines, made in play, took AMD up to 12 s each on first sight, the foliage and the
            // door white until then. Only a GPU without mesh shaders has such programs)
            if (wanted.count(it->first) ||
                (!it->second.empty() && ((computes && (it->second[0].kind & 1)) || (fallbacks && (it->second[0].kind & 4))))) {
                work.push_back({it->first, std::move(it->second)});
                auto& taken = disk_taken[it->first];
                taken.insert(taken.end(), work.back().second.begin(), work.back().second.end());
                it = disk_records.erase(it);
            } else {
                ++it;
            }
        }
    }
    std::vector<std::vector<std::unique_ptr<Program>>> made(work.size());
    std::atomic<size_t> next{0};
    const auto worker = [&] {
        FILE* in = fopen(disk_path.c_str(), "rb");
        for (;;) {
            const size_t i = next++;
            if (i >= work.size()) break;
            if (in) program_cache_read(in, nullptr, work[i].first, work[i].second, made[i]);
            else program_cache_read(disk_in, &disk_mu, work[i].first, work[i].second, made[i]);
            if (load_some_progress) load_some_progress(i + 1, work.size());
        }
        if (in) fclose(in);
    };
    {
        const unsigned cpus = usable_cpus();
        std::vector<std::thread> threads;
        for (unsigned i = 1; i < std::min({cpus, 16u, (unsigned)work.size()}); i++) threads.emplace_back(worker);
        worker();
        for (std::thread& t : threads) t.join();
    }
    std::lock_guard lk(shader_mu);
    size_t n = 0;
    for (size_t i = 0; i < work.size(); i++) {
        auto& variants = programs[work[i].first];
        for (auto& p : made[i]) variants.push_back(std::move(p));
        for (auto& p : variants) n++, fn(*p);
    }
    // (and the mesh fallback programs in memory already, whose records an earlier read took: the state lists' programs in the
    // start that prepared the shaders. They had no compute pipelines until their first draw, which was left out: fallback_loaded.h)
    static const bool loaded_too = fallback_loaded::on(getenv("RX_VK_FALLBACK_LOADED"));
    if (fallbacks && loaded_too) {
        std::unordered_set<uint64_t> given;
        for (const auto& w : work) given.insert(w.first);
        const size_t loaded = fallback_loaded::each(programs, given, fn);
        if (loaded) logf("vk: %zu mesh fallback programs read in earlier in this start are made ready with the rest", loaded);
        n += loaded;
    }
    return n;
}

/// (longshot) Program key's kept variants made for fn, then let go (modules and layouts): the records stay for play
void program_cache_borrow(uint64_t key, const std::function<void(Program&)>& fn) {
    std::vector<std::unique_ptr<Program>> variants;
    program_cache_load(key, variants, true);
    for (auto& p : variants) {
        fn(*p);
        for (Stage& st : p->stages)
            if (st.module) vkDestroyShaderModule(dev.device, st.module, nullptr);
        if (p->layout) vkDestroyPipelineLayout(dev.device, p->layout, nullptr);
        if (p->set_layout) vkDestroyDescriptorSetLayout(dev.device, p->set_layout, nullptr);
    }
}

// (longshot) Which programs' graphics modules program_cache_drop_modules let go, and which of those did not make again: kept
// here and not in Program, whose size is part of the translator's stamp (vk_shader.cpp translator_stamp, abi[]): members added
// there made every player prepare every shader again at the first start after the update (251.6 s on a Steam Deck). By key and
// variant, with the program let go beside them: one borrowed for the prepare (program_cache_borrow) has the same key and
// variant as the one in play, and its own modules. The programs in play live for the session, so an entry does not outlive
// its program. mu is taken last (after shader_mu and light_mu), and nothing is taken under it
namespace module_remake {
struct KeyVariant {
    uint64_t key = 0, variant = 0;
    bool operator==(const KeyVariant& o) const { return key == o.key && variant == o.variant; }
};
struct KeyVariantHash {
    size_t operator()(const KeyVariant& k) const { return (size_t)(k.key ^ (k.variant * 0x9E3779B97F4A7C15ull)); }
};
struct Dropped {
    const Program* program = nullptr;   // (the program whose graphics modules were let go)
    bool failed = false;                // (they did not read or make again: its new pipeline states are left out, not its built ones)
};
std::mutex mu;
std::unordered_set<KeyVariant, KeyVariantHash> built;   // (precompile_run built their noted graphics pipelines)
std::unordered_map<KeyVariant, Dropped, KeyVariantHash> dropped;
std::atomic<bool> any{false};   // (set by program_cache_drop_modules or _drop_loaded: until then nothing here is looked up)
std::atomic<int64_t> remade{0};   // (programs whose modules program_cache_complete_graphics made again)
// (MR1) the programs made again, by when a build last read their modules (steady ns); under mu. And the builds' lock
std::unordered_map<const Program*, int64_t> remade_at;
std::shared_mutex build_rw;
int64_t redrop_ns() {   // (read once: a build's lock and unlock must agree for the whole run)
    // (0 off; otherwise at least 30 s, far over the moment between program_cache_complete_graphics and the build it is for)
    static const int64_t v = [] {
        const int s = getenv("RX_VK_MODULE_REDROP_S") ? atoi(getenv("RX_VK_MODULE_REDROP_S")) : 0;
        return (int64_t)(s <= 0 ? 0 : std::max(s, 30)) * 1000000000ll;
    }();
    return v;
}
bool redrop_on() { return redrop_ns() > 0; }
// (PR2, 2026-11-27) The programs PR1 (vk_draw.cpp) let every pipeline of go: their modules made again later (a re-entry's builds) are
// let go again like MR1's, after kPrIdleS seconds with no build of them, MR1 or not. 68.log without it: 0 -> 58 MiB of modules made
// again in 30 minutes of save-hopping (vk_common_CreateShaderModule under program_cache_complete_graphics), and every re-entered
// area added its own. Scoped to those programs: MR1 for all of them churned (logs 44, 45). Under mu
std::unordered_set<const Program*> pr_tracked;
bool pr_on() {   // (read once, as redrop_ns: a build's lock and unlock must agree for the whole run)
    static const bool v = [] { const char* e = getenv("RX_VK_PIPE_AREAS"); const char* m = getenv("RX_VK_PR_MODULES");
                               return e && atoi(e) > 0 && !(m && atoi(m) == 0); }();
    return v;
}
bool locks_on() { return redrop_on() || pr_on(); }
constexpr int64_t kPrIdleS = 60;
int64_t idle_ns() { return redrop_on() ? redrop_ns() : kPrIdleS * 1000000000ll; }
int64_t now_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
}   // namespace module_remake

ProgramBuildShared::ProgramBuildShared(const Program& p) {
    if (!module_remake::locks_on()) return;
    module_remake::build_rw.lock_shared();
    std::lock_guard rk(module_remake::mu);
    if (const auto it = module_remake::remade_at.find(&p); it != module_remake::remade_at.end()) it->second = module_remake::now_ns();
}
ProgramBuildShared::~ProgramBuildShared() {
    if (module_remake::locks_on()) module_remake::build_rw.unlock_shared();
}
/// (PR2) A program PR1 let every pipeline of go: its modules made again from here on are let go again once idle
void program_cache_pr_release(const Program* p) {
    if (!module_remake::pr_on() || !p) return;
    std::lock_guard rk(module_remake::mu);
    module_remake::pr_tracked.insert(p);
    module_remake::remade_at.emplace(p, module_remake::now_ns());   // (modules it holds now: let go once idle too)
}

void program_cache_note_built(const Program& p) {
    const module_remake::KeyVariant kv{p.key, p.variant};
    std::lock_guard rk(module_remake::mu);
    module_remake::built.insert(kv);
}

bool program_modules_dropped(const Program& p) {
    if (!module_remake::any.load(std::memory_order_acquire)) return false;
    const module_remake::KeyVariant kv{p.key, p.variant};
    std::lock_guard rk(module_remake::mu);
    const auto it = module_remake::dropped.find(kv);
    return it != module_remake::dropped.end() && it->second.program == &p;
}

bool program_cache_complete_graphics(const Program& prog) {
    program_cache_flush();   // (PW1b: what a preparation holds goes out first: a held record is not in the file yet)
    if (prog.failed) return false;
    if (!module_remake::any.load(std::memory_order_acquire)) return true;
    const module_remake::KeyVariant kv{prog.key, prog.variant};
    {
        std::lock_guard rk(module_remake::mu);
        const auto it = module_remake::dropped.find(kv);
        if (it == module_remake::dropped.end() || it->second.program != &prog) {
            // (MR1: a build about to read them: not idle, so the re-drop leaves them until it is done with them)
            if (module_remake::redrop_on())
                if (const auto at = module_remake::remade_at.find(&prog); at != module_remake::remade_at.end()) at->second = module_remake::now_ns();
            return true;
        }
        if (it->second.failed) return false;
    }
    const auto skipped = [&](const Stage& st) {   // (a fallback program's compute stages: not in its graphics pipeline)
        return prog.fallback && (st.vk_stage & (VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_TASK_BIT_EXT | VK_SHADER_STAGE_MESH_BIT_EXT));
    };
    const size_t head_size = disk_zstd ? kZstdHead : 16;
    // (read with the worker's own handle on the file, and the modules made before taking light_mu: neither light_mu nor disk_mu is
    // held across the disk reads or vkCreateShaderModule, so a dispatch or pick on the replay thread never waits behind them)
    FILE* own_in = !disk_path.empty() ? fopen(disk_path.c_str(), "rb") : nullptr;
    auto read_at = [&](int64_t pos, void* dst, size_t bytes) -> bool {
        if (own_in) return _fseeki64(own_in, pos, SEEK_SET) == 0 && fread(dst, 1, bytes, own_in) == bytes;
        std::lock_guard dk(disk_mu);
        return disk_in && _fseeki64(disk_in, pos, SEEK_SET) == 0 && fread(dst, 1, bytes, disk_in) == bytes;
    };
    // (each stage's record head is checked before its code is read: a stale place is a failure, not another program's code)
    int64_t checked_at = -1;
    bool ok = true;
    std::vector<VkShaderModule> made(prog.stages.size(), VK_NULL_HANDLE);
    for (size_t i = 0; ok && i < prog.stages.size(); i++) {
        const Stage& st = prog.stages[i];
        if (skipped(st) || !st.code_words) continue;
        if (st.record_at != checked_at) {
            uint64_t head[2]{};
            ok = st.record_size && st.record_at >= (int64_t)head_size &&
                 read_at(st.record_at - (int64_t)head_size, head, 16) && head[0] == prog.key && head[1] == st.record_size;
            checked_at = st.record_at;
        }
        std::vector<uint32_t> spirv((size_t)st.code_words);
        ok = ok && read_at(st.code_at, spirv.data(), spirv.size() * 4);
        if (ok) made[i] = make_module(spirv, prog.key, nullptr);
        if (!made[i]) {
            ok = false;
            static std::atomic<int> logged{0};
            if (logged++ < 20)
                logf("vk: program cache: the code of program %016llx at %lld did not read or made no module: left out",
                     (unsigned long long)prog.key, (long long)st.code_at);
        }
    }
    if (own_in) fclose(own_in);
    const auto destroy_made = [&] {
        for (VkShaderModule m : made)
            if (m) vkDestroyShaderModule(dev.device, m, nullptr);
    };
    std::lock_guard lk(light_mu);
    std::lock_guard rk(module_remake::mu);
    const auto it = module_remake::dropped.find(kv);
    if (it == module_remake::dropped.end() || it->second.program != &prog) {   // (another worker made them first)
        destroy_made();
        return true;
    }
    if (!ok) {
        destroy_made();
        it->second.failed = true;
        return false;
    }
    Program& p = const_cast<Program&>(prog);
    for (size_t i = 0; i < p.stages.size(); i++) {
        if (!made[i]) continue;
        if (!p.stages[i].module) p.stages[i].module = made[i];
        else vkDestroyShaderModule(dev.device, made[i], nullptr);
    }
    module_remake::dropped.erase(it);
    module_remake::remade.fetch_add(1, std::memory_order_relaxed);
    if (module_remake::redrop_on() || (module_remake::pr_on() && module_remake::pr_tracked.count(&prog)))
        module_remake::remade_at[&prog] = module_remake::now_ns();   // (MR1; PR2)
    return true;
}

bool drop_loaded_modules_on() {
    static const bool on = !getenv("RX_VK_DROP_LOADED_MODULES") || env_on("RX_VK_DROP_LOADED_MODULES");   // (0/off/false/no keeps them)
    return on;
}

int64_t program_cache_remade() { return module_remake::remade.load(std::memory_order_relaxed); }

size_t program_cache_drop_loaded(Program& p) {
    if (p.compute || p.failed || p.fallback || p.stages.empty()) return 0;
    for (const Stage& st : p.stages)
        if (st.module && (!st.code_words || !st.record_size || !st.code_at)) return 0;   // (not remade from the file: kept)
    const module_remake::KeyVariant kv{p.key, p.variant};
    std::lock_guard rk(module_remake::mu);
    if (const auto it = module_remake::dropped.find(kv); it != module_remake::dropped.end() && it->second.program != &p)
        return 0;   // (one program let go by key and variant: another of the same ones keeps its modules)
    // (before the first module goes: a pipeline build asks the table from here on)
    module_remake::any.store(true, std::memory_order_release);
    size_t n = 0;
    for (Stage& st : p.stages) {
        if (!st.module) continue;
        if (lazy_tagged(st.module)) lazy_retire(st);
        vkDestroyShaderModule(dev.device, st.module, nullptr);
        st.module = VK_NULL_HANDLE;
        n++;
    }
    if (n) module_remake::dropped[kv] = module_remake::Dropped{&p, false};
    return n;
}

/// (MR1) the programs made again whose modules no build read for RX_VK_MODULE_REDROP_S seconds: let go again (with the builds'
/// lock held alone, so no build is reading them), and noted as dropped, so the next build of a new state makes them again from
/// the file on its worker. Called once a present; looks every 10 s
void program_cache_redrop() {
    if (!module_remake::locks_on()) return;
    static int64_t next = 0, total = 0, passes = 0;
    const int64_t now = module_remake::now_ns();
    if (now < next) return;
    next = now + 10'000'000'000ll;
    std::vector<const Program*> idle;
    {
        std::lock_guard rk(module_remake::mu);
        for (const auto& [p, at] : module_remake::remade_at)
            if (now - at > module_remake::idle_ns()) idle.push_back(p);
    }
    if (idle.empty()) return;
    size_t modules = 0, programs_n = 0;
    {
        // (only when no build is reading modules: the present never waits behind a worker's pipeline build. Tried again in a second)
        std::unique_lock wl(module_remake::build_rw, std::try_to_lock);
        if (!wl.owns_lock()) { next = now + 1'000'000'000ll; return; }
        for (const Program* cp : idle) {
            Program& p = const_cast<Program&>(*cp);
            {
                std::lock_guard rk(module_remake::mu);
                const auto it = module_remake::remade_at.find(cp);
                if (it == module_remake::remade_at.end() || now - it->second <= module_remake::idle_ns()) continue;   // (used since)
                module_remake::remade_at.erase(it);
            }
            const size_t n = program_cache_drop_loaded(p);
            modules += n, programs_n += n ? 1 : 0;
        }
    }
    total += (int64_t)modules, passes++;
    static int told;
    if (modules && (told++ < 20 || passes % 30 == 0))
        logf("vk: shader modules made again for new pipeline states and unused for %llds let go again: %zu of %zu programs now, %lld "
             "modules in all (RX_VK_MODULE_REDROP_S)", (long long)(module_remake::idle_ns() / 1000000000ll), modules, programs_n,
             (long long)total);
}

size_t program_cache_drop_modules() {
    std::lock_guard sk(shader_mu);
    std::lock_guard lk(light_mu);
    std::lock_guard rk(module_remake::mu);
    // (before the first module goes: a pipeline build from here on asks the table, and waits on mu until this walk is done)
    module_remake::any.store(true, std::memory_order_release);
    size_t dropped = 0;
    for (auto& kv : programs) {
        for (auto& p : kv.second) {
            if (!p || !p->ready.load(std::memory_order_acquire) || p->failed) continue;
            if (p->compute) {
                if ((p->compute_pipeline != VK_NULL_HANDLE || p->compute_state.load(std::memory_order_acquire) == 2) &&
                    !p->stages.empty() && p->stages[0].module) {
                    vkDestroyShaderModule(dev.device, p->stages[0].module, nullptr);
                    p->stages[0].module = VK_NULL_HANDLE;
                    dropped++;
                }
                continue;
            }
            if (p->fallback && p->compute_state.load(std::memory_order_acquire) == 2) {
                for (Stage& st : p->stages) {
                    if (st.module && st.vk_stage == VK_SHADER_STAGE_COMPUTE_BIT) {
                        vkDestroyShaderModule(dev.device, st.module, nullptr);
                        st.module = VK_NULL_HANDLE;
                        dropped++;
                    }
                }
            }
            // (for an un-noted program or variant, or when no graphics pipeline was built before the title: keep its vertex and
            // fragment modules so its first draw in play builds from memory without a disk read)
            const module_remake::KeyVariant key_variant{p->key, p->variant};
            if (!module_remake::built.count(key_variant)) continue;
            // (one program let go by key and variant: another of the same ones in memory keeps its modules)
            if (const auto it = module_remake::dropped.find(key_variant);
                it != module_remake::dropped.end() && it->second.program != p.get())
                continue;
            bool can_drop = true;
            for (const Stage& st : p->stages) {
                if (!st.module) continue;
                if (p->fallback && (st.vk_stage & (VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_TASK_BIT_EXT | VK_SHADER_STAGE_MESH_BIT_EXT)))
                    continue;
                if (!st.code_words || !st.record_size) { can_drop = false; break; }
            }
            if (!can_drop) continue;
            bool any_gfx = false;
            for (Stage& st : p->stages) {
                if (p->fallback && (st.vk_stage & (VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_TASK_BIT_EXT | VK_SHADER_STAGE_MESH_BIT_EXT)))
                    continue;
                if (st.module) {
                    if (lazy_tagged(st.module)) lazy_retire(st);
                    vkDestroyShaderModule(dev.device, st.module, nullptr);
                    st.module = VK_NULL_HANDLE;
                    dropped++;
                    any_gfx = true;
                }
            }
            if (any_gfx) module_remake::dropped[key_variant] = module_remake::Dropped{p.get(), false};
        }
    }
    return dropped;
}

/// (longshot, the prepare's driver part: vk_draw.cpp warm_libraries) the key of every kept graphics and mesh program, whoever made
/// it (the seed, a state list, play), in the file's order, from the list of records alone: program_cache_each reads every record
/// for its list, the whole file (6.7 GB with every program of the game). *loaded: the variants read in already, whose records
/// that list no longer names (see loaded_variants)
std::vector<uint64_t> program_cache_keys(std::vector<Program*>* loaded) {
    disk_init();
    std::vector<std::pair<int64_t, uint64_t>> at;
    if (disk_on) {
        std::lock_guard lk(disk_mu);
        for (const auto& kv : disk_records)
            if (!kv.second.empty() && !(kv.second[0].kind & 1)) at.push_back({kv.second[0].at, kv.first});
    }
    std::sort(at.begin(), at.end());   // (file order: borrowed one after the other, the disk is read forwards)
    std::vector<uint64_t> keys;
    keys.reserve(at.size());
    for (const auto& a : at) keys.push_back(a.second);
    std::lock_guard lk(shader_mu);
    for (const auto& kv : programs)
        for (const auto& p : kv.second)
            if (p->ready.load(std::memory_order_acquire) && !p->failed && !p->compute) loaded->push_back(p.get());
    return keys;
}

/// (longshot, the prediction: vk_predict.cpp) every kept graphics program variant, read without making its modules. fn is called on
/// several threads at once, in no order
void program_cache_each(const std::function<void(const KeptProgram&)>& fn) {
    disk_init();
    if (!disk_on) return;
    std::vector<std::pair<uint64_t, DiskRecord>> all;
    {
        std::lock_guard lk(disk_mu);
        for (const auto* list : {&disk_records, &disk_taken})
            for (const auto& kv : *list)
                for (const DiskRecord& d : kv.second)
                    if (!(d.kind & 1)) all.push_back({kv.first, d});
    }
    std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.second.at < b.second.at; });   // (file order)
    program_cache_flush();   // (PS5: kDiskHold)
    // (read on several threads, each with a handle of its own and a run of records at a time, as program_cache_load_some: on one,
    // under disk_mu, every record of the game (5.6 GB) was 7-16 s of the prediction's "deciding", the file in memory already)
    constexpr size_t kRun = 64;
    std::atomic<size_t> next{0};
    const auto worker = [&] {
        FILE* in = fopen(disk_path.c_str(), "rb");
        KeptProgram k;
        std::vector<uint8_t> data;
        for (;;) {
            const size_t first = next.fetch_add(kRun);
            if (first >= all.size()) break;
            for (size_t i = first; i < std::min(first + kRun, all.size()); i++) {
                const auto& [key, d] = all[i];
                data.resize(d.size);
                if (in) {
                    if (_fseeki64(in, d.at, SEEK_SET) || fread(data.data(), 1, d.size, in) != d.size) continue;
                } else {
                    std::lock_guard lk(disk_mu);
                    _fseeki64(disk_in, d.at, SEEK_SET);
                    if (fread(data.data(), 1, d.size, disk_in) != d.size) continue;
                }
                std::vector<uint8_t> plain;
                const uint8_t* payload = nullptr;
                size_t payload_size = 0;
                if (!program_cache_payload(data.data(), data.size(), d.kind, plain, &payload, &payload_size)) continue;
                Reader r{payload, payload + payload_size};
                Program p;
                p.key = key;
                get_head(r, p);   // (the whole head: reading past only part of it took the fallback's fields for the stage count)
                k.key = key, k.variant = answers_hash(p), k.mesh = p.mesh, k.at = d.at;
                const uint64_t n = r.count(1);
                k.stages.resize(n <= 8 ? n : 0);
                for (auto& [stage, spirv] : k.stages) {
                    r.get<int>();
                    stage = r.get<VkShaderStageFlagBits>();
                    r.list(spirv);
                    std::vector<uint8_t> c1;
                    r.list(c1);
                    Shader::Info info;
                    get_info(r, info);
                }
                if (!r.bad && !k.stages.empty()) fn(k);
            }
        }
        if (in) fclose(in);
    };
    const unsigned cpus = usable_cpus();
    std::vector<std::thread> threads;
    for (unsigned i = 1; i < std::min<size_t>({cpus, 16u, (all.size() + kRun - 1) / kRun}); i++) threads.emplace_back(worker);
    worker();
    for (std::thread& t : threads) t.join();
}

unsigned usable_cpus() {
    const unsigned all = std::max(1u, std::thread::hardware_concurrency());
    DWORD_PTR proc = 0, sys = 0;
    if (!GetProcessAffinityMask(GetCurrentProcess(), &proc, &sys) || !proc) return all;
    unsigned n = 0;
    for (uint64_t m = (uint64_t)proc; m; m &= m - 1) n++;
    // (a mask covers one processor group, 64 CPUs at most: past that, Windows may run the process on every group)
    return n < 64 ? std::clamp(n, 1u, all) : all;
}
unsigned half_cpus() {
    return std::max(1u, std::min(std::max(1u, std::thread::hardware_concurrency()) / 2, usable_cpus()));
}
bool segment_heap() {
#ifdef _WIN32
    return prepare_workers::segment_heap_signature(GetProcessHeap());
#else
    return false;
#endif
}
unsigned prepare_cpus() {
    // (PT1, 2026-11-25) RX_VK_PREPARE_THREADS=<n>: the first part's workers, whatever the rule below says (at most 64). On the PS5
    // the rule gives half of 16 = 8 of the 13 usable CPUs (20.log), and nothing else runs during the preparation. ProjectReLink
    // v0.7.9.4 found the same (half the CPUs made a 4-thread PC's first start twice as long) and runs every CPU but one. Each
    // worker more holds more memory at the peak (0.4-0.5 GB on PC: prepare_workers.h), so on PC this stays opt-in
    if (const char* e = getenv("RX_VK_PREPARE_THREADS"); e && atoi(e) > 0) return std::min((unsigned)atoi(e), 64u);
#ifdef __PROSPERO__
    // (since 1.2.0: 12 on the console by default, every usable CPU but one; 27.log: the whole preparation at 12 in ~1 h 25 min)
    return std::max(1u, std::min(12u, usable_cpus() > 1 ? usable_cpus() - 1 : 1u));
#endif
    uint64_t avail_mb = 0;
#ifdef _WIN32
    MEMORYSTATUSEX m{sizeof m};
    if (GlobalMemoryStatusEx(&m)) avail_mb = m.ullAvailPhys >> 20;
#endif
    return prepare_workers::count(half_cpus(), usable_cpus(), avail_mb, segment_heap());
}

} // namespace mkwvk
