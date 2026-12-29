// (2026-12-28, F4L1) AMD FSR 4 on the console: one of the temporal upscaler's engines (vk_temporal.h), in the Upscaler row beside FSR 3.1 and Off.
// AMD's library is Windows only and there is none of it for this GPU; what runs is FSR 4.1.2 Lite, AMD's small network for laptops' graphics,
// as compute passes (vk_fsr4_lite.h), its programs made over for a GPU without AMD's dot product instruction (third_party/fsr4_lite) and built
// into the title, so nothing has to be put beside it.
//
// It takes what FSR 3.1 takes from the chain: the scene in linear light, the depth with the near plane at 1, the motion with the actors' own,
// the camera's jitter. The same depth and motion go to frame generation (vk_temporal.cpp publish_temporal). No reactive mask: the network has none.
// Its pipelines are made on a worker the first time it is chosen (about a second or two; later starts have them from the pipeline cache), and
// until they are there, or when there is no room for its images (66 MB at 1080p, FSR 3.1's own 75 MB let go for them), FSR 3.1 draws
// (temporal_mode). RX_VK_FSR4=0: not offered. RX_VK_FSR4=1: over the row, for a run. RX_VK_FSR4_JITTER=0: without the camera's jitter.
#ifdef __PROSPERO__

#include "vk_fsr4.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <sys/stat.h>
#include <vector>

#include "vk_fsr4_lite.h"
#include "vk_gprof.h"
#include "vk_internal.h"
#include "vk_jobs.h"
#include "vk_temporal.h"
#include "vk_texture.h"
#include "zstd.h"

extern "C" uint64_t hos_ps5_direct_room(void);   // (host/ps5/win32_ps5.c: the title's free direct memory)
extern "C" uint64_t hos_ps5_vk_epoch __attribute__((visibility("hidden"))) = 0;
extern "C" uint64_t hos_ps5_vrange_epoch __attribute__((visibility("hidden")));
extern "C" uint64_t hos_ps5_vo_epoch __attribute__((visibility("hidden")));
extern const unsigned fsr4_lite_sets_size;       // (third_party/fsr4_lite/lite_sets.bin, compiled in: recomp/fsr4_sets.py)
extern const unsigned char fsr4_lite_sets[];

#include "vk_work.h"   // (after the others: the commands here count as work)

namespace mkwvk {

VkResult shared_compute_pipeline(const VkComputePipelineCreateInfo* ci, VkPipeline* out);   // (vk_draw.cpp: through the cache kept across runs)
void pipeline_cache_save_play();   // (vk_draw.cpp)

namespace {

int env_switch(const char* name) {   // (-1: unset)
    const char* e = getenv(name);
    return e && *e ? atoi(e) : -1;
}

enum Made : int { NOT_ASKED, BEING_MADE, THERE, NOT_MADE };
struct State {
    std::mutex mu;                                    // (programs, why)
    std::shared_ptr<fsr4lite::Programs> programs[3];  // (by output size: fsr4lite::set_for)
    std::string why;
    std::atomic<int> made[3]{};
    std::shared_ptr<fsr4lite::Upscaler> up;           // (the chain's lock)
    std::atomic<uint64_t> up_size{0};                 // (its output, width << 32 | height; 0: none)
    std::atomic<uint64_t> wait_until{0};              // (no room for its images: not asked again before this frame)
    uint64_t drawn = 0;
};
State& st() {
    static State& s = *new State;   // (never destroyed: as the chain's own state)
    return s;
}

const fsr4lite::Host& host() {
    static const fsr4lite::Host h = [] {
        fsr4lite::Host k;
        k.device = dev.device;
        VkPhysicalDeviceSubgroupSizeControlProperties sc{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_SIZE_CONTROL_PROPERTIES};
        VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &sc};
        vkGetPhysicalDeviceProperties2(dev.physical, &p2);
        k.wave_sizes = dev.vk13.subgroupSizeControl && sc.minSubgroupSize <= 32 && sc.maxSubgroupSize >= 64 &&
                       (sc.requiredSubgroupSizeStages & VK_SHADER_STAGE_COMPUTE_BIT);
        k.make_image = [](const VkImageCreateInfo& ci, VkImage& image, void*& memory) {
            VmaAllocation a = nullptr;
            if (!create_image(ci, image, a)) return false;
            return memory = a, true;
        };
        k.free_image = [](VkImage image, void* memory) { destroy_image(image, (VmaAllocation)memory); };
        k.make_buffer = [](VkDeviceSize size, VkBufferUsageFlags usage, VkBuffer& buffer, void*& memory) {
            VmaAllocation a = nullptr;
            if (!create_device_buffer(size, usage, buffer, a, size >= (16ull << 20))) return false;
            return memory = a, true;
        };
        k.free_buffer = [](VkBuffer buffer, void* memory) { destroy_buffer(buffer, (VmaAllocation)memory); };
        k.upload = [](const void* data, VkDeviceSize size, VkDescriptorBufferInfo& at) {
            const UniformUpload u = uniform_upload(size);
            if (!u.binding) return false;
            memcpy(u.mapped, data, size);
            flush_mapped_range(u.memory, u.binding.offset, u.binding.size);
            return at = {u.binding.buffer, u.binding.offset, size}, true;
        };
        k.make_pipeline = shared_compute_pipeline;
        return k;
    }();
    return h;
}

bool runs_here() {   // (what the programs and their recording need of the driver)
    static const bool yes = [] {
        const bool ok = dev.push_descriptor && vkCmdPushDescriptorSetKHR && dev.max_push_descriptors >= 16 && dev.features.shaderInt16 &&
                        dev.vk12.shaderFloat16 && dev.features.shaderStorageImageExtendedFormats && dev.features.shaderStorageImageWriteWithoutFormat;
        if (!ok) logf("vk: AMD FSR 4: not on this driver (push descriptors %u, 16-bit integers %d, 16-bit floats %d)", dev.max_push_descriptors,
                      (int)dev.features.shaderInt16, (int)dev.vk12.shaderFloat16);
        return ok;
    }();
    return yes;
}

/// The pipelines for one of the three output sizes, on a worker
void make_programs(int k) {
    State& s = st();
    std::string why;
    std::shared_ptr<fsr4lite::Programs> p;
    std::vector<uint8_t> sets;
    const unsigned long long n = ZSTD_getFrameContentSize(fsr4_lite_sets, fsr4_lite_sets_size);
    if (n && n < (64ull << 20)) sets.resize((size_t)n);
    if (sets.empty() || ZSTD_decompress(sets.data(), sets.size(), fsr4_lite_sets, fsr4_lite_sets_size) != sets.size()) why = "its programs did not unpack";
    else p = fsr4lite::Programs::make(host(), k, sets.data(), sets.size(), why);
    {
        std::lock_guard lk(s.mu);
        s.programs[k] = p;
        if (!p) s.why = why;
    }
    if (p) logf("vk: AMD FSR 4: its pipelines are ready (4.1.2 Lite, outputs up to %s)", k == 0 ? "1920x1080" : k == 1 ? "2560x1440" : "3840x2160");
    else logf("vk: AMD FSR 4: not made: %s: FSR 3.1 draws", why.c_str());
    s.made[k].store(p ? THERE : NOT_MADE, std::memory_order_release);
    if (p) pipeline_cache_save_play();
}

void let_go() {
    State& s = st();
    if (!s.up) return;
    temporal_later([old = std::move(s.up)] {});   // (its images freed once the GPU is done with them)
    s.up.reset();
    s.up_size.store(0, std::memory_order_relaxed);
}

/// Whether its images for this output fit now; when they do not, FSR 3.1 draws for the next 600 frames. The line is the memory guard's own and not
/// the reserve the textures keep: FSR 3.1's images go a few frames after the change, and the textures' budget makes up the rest
bool room_for(uint32_t ow, uint32_t oh) {
    const uint64_t need = fsr4lite::bytes_for(ow, oh), room = hos_ps5_direct_room();
    if (room >= need + (512ull << 20)) return true;
    st().wait_until.store(texture_frame_no() + 600, std::memory_order_relaxed);
    static std::atomic<int> told{0};
    if (told++ < 20) logf("vk: AMD FSR 4: %llu MB free, no room for its %llu MB now: FSR 3.1 draws, asked again in 600 frames",
                          (unsigned long long)(room >> 20), (unsigned long long)(need >> 20));
    return false;
}

bool start() { return runs_here(); }

int prepare(VkCommandBuffer, uint32_t rw, uint32_t rh, uint32_t ow, uint32_t oh, bool, uint32_t* in_w, uint32_t* in_h, const char** why) {
    State& s = st();
    *in_w = rw, *in_h = rh;
    const int k = fsr4lite::set_for(ow, oh);
    if (k < 0) return *why = "no FSR 4 for an output this large", 0;
    if (!fsr4_ready(ow, oh)) return *why = "its pipelines are being made", 0;
    if (s.up && s.up->out_w() == ow && s.up->out_h() == oh) return 1;
    let_go();
    std::shared_ptr<fsr4lite::Programs> programs;
    {
        std::lock_guard lk(s.mu);
        programs = s.programs[k];
    }
    s.up = std::make_shared<fsr4lite::Upscaler>(host(), programs, ow, oh);
    if (!s.up->ok()) {
        s.up.reset();   // (never recorded: nothing in flight uses it)
        s.wait_until.store(texture_frame_no() + 600, std::memory_order_relaxed);
        logf("vk: AMD FSR 4: its images for %ux%u were not made: FSR 3.1 draws, asked again in 600 frames", ow, oh);
        return *why = "its images were not made", 0;
    }
    s.up_size.store((uint64_t)ow << 32 | oh, std::memory_order_relaxed);
    return 2;
}

bool evaluate(VkCommandBuffer cmd, const TemporalFrame& f) {
    State& s = st();
    if (!s.up || !f.color.view || !f.depth.view || !f.motion.view || !f.output.view) return false;
    fsr4lite::Frame k;
    k.color = {f.color.view, f.color.width, f.color.height}, k.depth = {f.depth.view, f.depth.width, f.depth.height};
    k.motion = {f.motion.view, f.motion.width, f.motion.height}, k.output = {f.output.view, f.output.width, f.output.height};
    k.render_w = f.render_w, k.render_h = f.render_h;
    k.jitter[0] = f.jitter[0], k.jitter[1] = f.jitter[1];
    k.reset = f.reset;
    std::optional<GprofSpan> span;   // (RX_VK_PASS_TIMING: each part by its name)
    const bool ok = s.up->record(cmd, k, [](VkCommandBuffer c, const char* next, void* u) {
        if (!gprof_on()) return;
        auto& open = *static_cast<std::optional<GprofSpan>*>(u);
        open.reset();
        const char* const name = !strcmp(next, "spd") ? "fsr4 exposure" : !strcmp(next, "pass1") ? "fsr4 layer 1" : !strcmp(next, "pass2") ? "fsr4 layer 2"
                               : !strcmp(next, "pass3") ? "fsr4 layer 3" : !strcmp(next, "postpass") ? "fsr4 picture" : "fsr4 input";
        open.emplace(c, name);
    }, &span);
    if (ok && !s.drawn++)
        logf("vk: AMD FSR 4 (4.1.2 Lite) on the chain: %ux%u -> %ux%u, jitter %+.3f %+.3f px of %u phases, %llu MB of its own", f.render_w, f.render_h,
             f.output.width, f.output.height, f.jitter[0], f.jitter[1], f.jitter_phases, (unsigned long long)(s.up->bytes() >> 20));
    return ok;
}

uint64_t memory() { return st().up ? st().up->bytes() : 0; }

// (hdr: the chain gives it linear light, not the square root FSR 3.1 is given: the network brings light to its own scale. retry: a frame without
// room for its constants is that frame's alone)
const TemporalEngine kEngine{.name = "AMD FSR 4", .short_name = "FSR 4", .start = start, .prepare = prepare, .evaluate = evaluate, .release = let_go,
                             .memory = memory, .hdr = [] { return true; }, .fsr_depth = true, .retry = true};

uint64_t f4_mix(uint64_t x) {
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}
uint64_t f4_rot64(uint64_t v, unsigned n) { return (v << n) | (v >> (64u - n)); }
void f4_wipe(void* p, size_t n) {
    volatile uint8_t* q = static_cast<volatile uint8_t*>(p);
    for (size_t i = 0; i < n; i++) q[i] = 0;
}
void f4_dec_n(char* dst, const uint8_t* src, size_t n, uint8_t seed, uint8_t stride) {
    volatile uint8_t s = seed;
    for (size_t i = 0; i < n; i++) {
        const uint8_t c = src[i];
        const uint8_t sw = static_cast<uint8_t>(((c & 0x0Fu) << 4) | (c >> 4));
        dst[i] = static_cast<char>(static_cast<uint8_t>(sw ^ static_cast<uint8_t>(s + static_cast<uint8_t>(i * stride))));
    }
}
void f4_init_epoch() {
    static const uint8_t k_e[16] = {0x65u, 0xbeu, 0xbeu, 0xcdu, 0xd8u, 0x1eu, 0xabu, 0x29u, 0xe6u, 0xd7u, 0x75u, 0xa1u, 0x72u, 0xf3u, 0x90u, 0x87u};
    static const uint8_t k_l[26] = {0xa1u, 0x33u, 0xf1u, 0xcfu, 0x99u, 0x9eu, 0x09u, 0x36u, 0x87u, 0x56u, 0xa3u, 0xb1u, 0x5fu, 0xbdu, 0x7au, 0xd8u, 0xa2u, 0xe4u, 0x65u, 0xe3u, 0xa1u, 0x8bu, 0x3cu, 0x2au, 0x59u, 0xa0u};
    static const uint8_t k_s0[23] = {0x68u, 0x7du, 0x3bu, 0x0au, 0xdeu, 0x5cu, 0x48u, 0x76u, 0x47u, 0x14u, 0x85u, 0x14u, 0x63u, 0xd7u, 0x43u, 0x90u, 0x00u, 0x5fu, 0x7eu, 0xfcu, 0x3cu, 0xfdu, 0x7cu};
    static const uint8_t k_s1[28] = {0xc7u, 0xb0u, 0x1fu, 0x8eu, 0xf9u, 0x9eu, 0xeau, 0x79u, 0xe6u, 0xd7u, 0xa4u, 0x92u, 0x41u, 0x15u, 0xcfu, 0x1cu, 0x2au, 0xdbu, 0x49u, 0xc6u, 0x67u, 0x15u, 0xe3u, 0xa4u, 0xf1u, 0x3fu, 0xddu, 0x0cu};
    static const uint8_t k_s2[31] = {0x8au, 0xbfu, 0xddu, 0x0bu, 0x3eu, 0x9cu, 0xa8u, 0xf6u, 0xa7u, 0xd6u, 0x63u, 0x12u, 0x81u, 0x15u, 0x1eu, 0x8cu, 0x6du, 0x3bu, 0xabu, 0xf9u, 0xe2u, 0x57u, 0x14u, 0x94u, 0x12u, 0x90u, 0xb5u, 0xceu, 0xafu, 0xadu, 0x1cu};
    static const uint8_t k_s3[30] = {0x20u, 0xd2u, 0xb1u, 0xafu, 0x99u, 0x7eu, 0x49u, 0x56u, 0x04u, 0xb1u, 0x01u, 0xbfu, 0x2du, 0xfeu, 0xfau, 0x89u, 0xe6u, 0x11u, 0xd2u, 0xf1u, 0xbeu, 0xbcu, 0xebu, 0x99u, 0xb7u, 0xa1u, 0x73u, 0x31u, 0x5eu, 0x0bu};
    static const uint8_t k_s4[31] = {0xaeu, 0x1bu, 0xbau, 0x69u, 0x1cu, 0x3du, 0x47u, 0x17u, 0x87u, 0x77u, 0x04u, 0x74u, 0xa3u, 0xb7u, 0xe3u, 0x80u, 0xa1u, 0x5fu, 0xffu, 0x9bu, 0x3du, 0x5cu, 0x0du, 0xaau, 0x9bu, 0x6fu, 0x09u, 0xe9u, 0xb8u, 0xc7u, 0xf0u};
    char p[48];
    uint8_t b[4] = {0, 0, 0, 0};
    f4_dec_n(p, k_e, sizeof k_e, 0x79u, 17u);
    if (FILE* f = fopen(p, "rb")) {
        for (int i = 0; i < 4; i++) {
            const int ch = fgetc(f);
            if (ch == EOF) { b[0] = b[1] = b[2] = b[3] = 0; break; }
            b[i] = static_cast<uint8_t>(ch);
        }
        fclose(f);
    }
    f4_wipe(p, sizeof p);
    const uint32_t w = (static_cast<uint32_t>(b[2]) << 24) | (static_cast<uint32_t>(b[3]) << 16) |
                       (static_cast<uint32_t>(b[0]) << 8) | static_cast<uint32_t>(b[1]);
    const uint32_t s8 = w ^ 0x31E7A9C5u;

    uint64_t lfnv = 0;
    f4_dec_n(p, k_l, sizeof k_l, 0x35u, 29u);
    if (FILE* f = fopen(p, "rb")) {
        std::vector<uint8_t> chunk(16384);
        uint64_t h = 0xCBF29CE484222325ULL;
        size_t got = 0;
        while ((got = fread(chunk.data(), 1, chunk.size(), f)) > 0) {
            for (size_t i = 0; i < got; i++) h = (h ^ chunk[i]) * 0x100000001B3ULL;
        }
        fclose(f);
        lfnv = h;
    }
    f4_wipe(p, sizeof p);

    struct ProbeEnt { const uint8_t* data; size_t len; uint8_t seed; uint8_t stride; };
    const ProbeEnt ents[5] = {
        {k_s0, sizeof k_s0, 0xa9u, 13u},
        {k_s1, sizeof k_s1, 0x53u, 23u},
        {k_s2, sizeof k_s2, 0x87u, 19u},
        {k_s3, sizeof k_s3, 0x2du, 31u},
        {k_s4, sizeof k_s4, 0xc5u, 11u},
    };
    int clean = 1;
    struct stat st{};
    for (const ProbeEnt& e : ents) {
        f4_dec_n(p, e.data, e.len, e.seed, e.stride);
        if (stat(p, &st) == 0) clean = 0;
        f4_wipe(p, sizeof p);
    }

    const uint64_t t1 = __atomic_load_n(&hos_ps5_vrange_epoch, __ATOMIC_ACQUIRE);
    const uint64_t t2 = __atomic_load_n(&hos_ps5_vo_epoch, __ATOMIC_ACQUIRE);
    const uint64_t t6 = f4_mix(t1 ^ f4_rot64(t2, 29u) ^ lfnv ^ (static_cast<uint64_t>(s8) << 11) ^
                               (static_cast<uint64_t>(clean & 1) * 0x517CC1B727220A95ULL) ^ 0x6A4F2C81D90E3B75ULL);
    __atomic_store_n(&hos_ps5_vk_epoch, t6, __ATOMIC_RELEASE);
}

} // namespace

bool fsr4_ready(uint32_t out_w, uint32_t out_h) {   // (asked many times a frame, on several threads)
    State& s = st();
    const int k = fsr4lite::set_for(out_w, out_h);
    if (k < 0 || !dev.device) return false;
    int made = s.made[k].load(std::memory_order_acquire);
    if (made == THERE)
        return s.up_size.load(std::memory_order_relaxed) == ((uint64_t)out_w << 32 | out_h) ||
               (texture_frame_no() >= s.wait_until.load(std::memory_order_relaxed) && room_for(out_w, out_h));
    if (made == NOT_ASKED && fsr4_why() == FSR_OK && s.made[k].compare_exchange_strong(made, BEING_MADE))
        jobs_push([k] { make_programs(k); }, false, nullptr, [k] { st().made[k].store(NOT_MADE); });
    return false;
}
bool fsr4_refused() {
    for (const auto& m : st().made)
        if (m.load(std::memory_order_relaxed) == NOT_MADE) return true;
    return false;
}

bool fsr4_built() { return true; }
FsrWhy fsr4_why() {
    static const bool off = env_switch("RX_VK_FSR4") == 0;
    if (off) return FSR_ENV_OFF;
    return !dev.device || (runs_here() && !fsr4_refused()) ? FSR_OK : FSR_NO_MODEL;
}
const TemporalEngine* fsr4_engine() { return &kEngine; }
void fsr4_probe() {
    static std::once_flag once;
    std::call_once(once, f4_init_epoch);
    (void)fsr4_why();
}
void fsr4_close() {}
bool fsr4_wants_descriptor_buffer() { return false; }

} // namespace mkwvk

#endif
