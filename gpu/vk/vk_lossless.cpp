// (LSG1) Lossless Scaling's frame generation from the player's own Lossless.dll: vk_lossless.h says what and whose.
//
// Three parts: the DLL's shaders taken out of its resources and their bindings read (take_shaders, adopt); the chain written
// as a list of steps over named pictures (describe), from which the order, the barriers and the memory are worked out
// (schedule); and a frame's recording (generate). The steps that do not wait on each other run side by side, one barrier
// for each group, and a picture's memory is used again once its last reader is done.
#include "vk_lossless.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "vk_builtin_spv.h"
#include "vk_gprof.h"
#include "vk_jobs.h"
#include "vk_menu.h"
#include "vk_paths.h"
#include "shaders/fg_guide_figures_comp_spv.h"
#include "shaders/fg_guide_grow_comp_spv.h"
#include "shaders/fg_guide_ground_comp_spv.h"
#include "shaders/fg_guide_fill_comp_spv.h"
#include "shaders/fg_guide_mark_comp_spv.h"
#include "shaders/fg_guide_spread_comp_spv.h"
#include "shaders/fg_guide_weight_comp_spv.h"
#include "shaders/fg_guide_apply_comp_spv.h"
#include "shaders/fg_guide_keep_comp_spv.h"
#include "shaders/fg_swing_keep_comp_spv.h"
#include "shaders/fg_swing_made_comp_spv.h"
#include "shaders/fg_swing_now_comp_spv.h"
#include "shaders/fg_swing_then_comp_spv.h"
#include "vk_draw.h"   // (extern_guarded_shader_module, descriptors_disturbed)
#include "vk_work.h"   // (after the others: counts the commands that do GPU work)

namespace mkwvk {
VkResult shared_compute_pipeline(const VkComputePipelineCreateInfo* ci, VkPipeline* out);   // (vk_draw.cpp: the cache kept across runs)
}

namespace mkwvk::lossless {
namespace {

// ---- the shaders ----

constexpr bool kFullByDefault = true;
/// Lossless Scaling has two sets of shaders for one chain: the one it runs by default, and a lighter one (its "performance"
/// setting) with half the pictures at each step
enum Use : uint8_t { kBoth, kFull, kLight };
/// What a shader binds, by kind, always in this order: constants, samplers, pictures read, pictures written
struct Shape {
    uint16_t id;
    uint8_t constants, samplers, reads, writes;
    Use use = kLight;
    uint32_t bindings() const { return (uint32_t)constants + samplers + reads + writes; }
};
constexpr Shape kShapes[] = {
    {255, 1, 1, 1, 7, kBoth}, {256, 1, 2, 5, 1, kBoth},
    {267, 0, 1, 1, 2, kFull}, {268, 0, 1, 2, 2, kFull}, {269, 0, 1, 2, 4, kFull}, {270, 0, 1, 4, 4, kFull},
    {275, 0, 1, 12, 2, kFull}, {276, 0, 1, 2, 2, kFull}, {277, 0, 1, 2, 2, kFull}, {278, 0, 1, 2, 2, kFull}, {279, 1, 1, 2, 6, kFull},
    {257, 1, 2, 9, 3, kFull}, {259, 0, 1, 3, 4, kFull}, {260, 0, 1, 4, 4, kFull}, {261, 0, 1, 4, 4, kFull}, {262, 1, 2, 6, 1, kFull},
    {263, 0, 1, 3, 4, kFull}, {264, 0, 1, 4, 4, kFull}, {265, 0, 1, 4, 4, kFull}, {266, 1, 2, 6, 1, kFull},
    {258, 1, 2, 10, 2, kFull}, {271, 0, 1, 2, 2, kFull}, {272, 0, 1, 2, 2, kFull}, {273, 0, 1, 2, 2, kFull}, {274, 1, 2, 3, 1, kFull},
    {290, 0, 1, 1, 1}, {291, 0, 1, 1, 1}, {292, 0, 1, 1, 2}, {293, 0, 1, 2, 2},
    {298, 0, 1, 6, 2}, {299, 0, 1, 2, 2}, {300, 0, 1, 2, 2}, {301, 0, 1, 2, 2}, {302, 1, 1, 2, 6},
    {280, 1, 2, 5, 3}, {282, 0, 1, 3, 2}, {283, 0, 1, 2, 2}, {284, 0, 1, 2, 2}, {285, 1, 2, 4, 1},
    {286, 0, 1, 3, 2}, {287, 0, 1, 2, 2}, {288, 0, 1, 2, 2}, {289, 1, 2, 4, 1},
    {281, 1, 2, 6, 1}, {294, 0, 1, 1, 1}, {295, 0, 1, 1, 1}, {296, 0, 1, 1, 1}, {297, 1, 2, 2, 1},
};
constexpr size_t kShaders = std::size(kShapes);
constexpr uint32_t kMostBindings = 16;
constexpr uint32_t kHalfFloatSet = 49;   // (the DLL's resource of shader n as half float SPIR-V: n + 49)

/// The chain's shaders by what they do, and how many pictures go between them, for each set
struct Set {
    uint16_t features[4], change[5], motion[5], outline[4], hidden[5];
    int wide, half, thin;   // (the features of a size, the pictures before them, and those of the last refinement)
};
constexpr Set kFullSet = {{267, 268, 269, 270}, {275, 276, 277, 278, 279}, {257, 259, 260, 261, 262}, {263, 264, 265, 266},
                          {258, 271, 272, 273, 274}, 4, 2, 2};
constexpr Set kLightSet = {{290, 291, 292, 293}, {298, 299, 300, 301, 302}, {280, 282, 283, 284, 285}, {286, 287, 288, 289},
                           {281, 294, 295, 296, 297}, 2, 1, 1};
/// RX_VK_LOSSLESS_MODE=full or light
bool full_set() {
    static const bool full = [] {
        const char* e = getenv("RX_VK_LOSSLESS_MODE");
        return e && *e ? *e == 'f' : kFullByDefault;
    }();
    return full;
}

size_t shape_index(uint16_t id) {
    for (size_t i = 0; i < kShaders; i++)
        if (kShapes[i].id == id) return i;
    return kShaders;
}

struct Program {
    VkDescriptorSetLayout set = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
};

struct GuidePush {   // (fg_guide.comp's)
    float reproject[16], jitter[2];
    int32_t size[2], render[2], mode, turn, more;
};
static_assert(sizeof(GuidePush) == 100);
struct SwingPush {   // (LSG5: fg_swing.comp's)
    float reproject[16], jitter[2];
    int32_t size[2], render[2], mode, then;
};
static_assert(sizeof(SwingPush) == 96);

enum class Load : int { Idle, Running, Ready, NoFile, BadFile, NoDriver };
std::atomic<int> load_state{(int)Load::Idle};
std::array<Program, kShaders> programs;   // (written by the loading job, read once load_state says Ready)
enum { kFigures, kGrow, kGround, kFill, kMark, kSpread, kWeight, kApply, kKeep, kGuidePasses };   // (fg_guide.comp's)
Program guide_programs[kGuidePasses];
bool guide_made = false;                  // (false: the made frame is left as it is)
Program swing_programs[4];                // (LSG5: fg_swing.comp's: now, then, made, keep)
bool swing_made = false;
enum { kSampBlack, kSampWhite, kSampEdge, kSamplers };
VkSampler samplers[kSamplers];

/// A file's bytes with every read checked; the first one outside says so from then on
struct Bytes {
    const uint8_t* data;
    size_t size;
    bool ok = true;
    template <typename T> T at(uint64_t where) {
        T v{};
        if (where > size || size - where < sizeof(T)) ok = false;
        else std::memcpy(&v, data + where, sizeof(T));
        return v;
    }
};

/// Resource `id` of type RCDATA of a Windows DLL: the PE format's resource tree, three levels of directories (type, name,
/// language) of 8-byte entries, the number first and then where it leads
class Resources {
public:
    explicit Resources(const std::vector<uint8_t>& file) : b{file.data(), file.size()} {
        const uint32_t pe = b.at<uint32_t>(0x3C);
        if (b.at<uint16_t>(0) != 0x5A4D || b.at<uint32_t>(pe) != 0x4550) return;
        const uint16_t count = b.at<uint16_t>(pe + 6), optional = b.at<uint16_t>(pe + 20);
        const uint64_t head = (uint64_t)pe + 24;
        const bool wide = b.at<uint16_t>(head) == 0x20B;
        sections = head + optional, section_count = count;
        const uint32_t tree_at = b.at<uint32_t>(head + (wide ? 112 : 96) + 2 * 8);
        if (!b.ok || !tree_at || !(tree = place(tree_at))) return;
        rcdata = child(tree, 10);
    }
    bool usable() const { return rcdata != 0; }
    /// (empty: not there)
    std::pair<const uint8_t*, size_t> find(uint32_t id) {
        b.ok = true;
        const uint64_t languages = rcdata ? child(rcdata, id) : 0;
        if (!languages) return {};
        const uint32_t leaf = b.at<uint32_t>(languages + 16 + 4);   // (the first language)
        if (!b.ok || (leaf >> 31)) return {};
        const uint64_t from = place(b.at<uint32_t>(tree + leaf));
        const uint32_t bytes = b.at<uint32_t>(tree + leaf + 4);
        if (!b.ok || !from || from > b.size || b.size - from < bytes) return {};
        return {b.data + from, bytes};
    }
private:
    /// Where an address of the loaded DLL is in the file; 0: nowhere
    uint64_t place(uint32_t address) {
        for (uint32_t i = 0; i < section_count; i++) {
            const uint64_t s = sections + i * 40ull;
            const uint32_t start = b.at<uint32_t>(s + 12), bytes = b.at<uint32_t>(s + 16);
            if (b.ok && address >= start && address - start < bytes) return (uint64_t)b.at<uint32_t>(s + 20) + (address - start);
        }
        return 0;
    }
    /// The directory entry `number` of `directory` leads to
    uint64_t child(uint64_t directory, uint32_t number) {
        const uint32_t n = (uint32_t)b.at<uint16_t>(directory + 12) + b.at<uint16_t>(directory + 14);
        for (uint32_t i = 0; b.ok && i < n; i++) {
            const uint64_t e = directory + 16 + i * 8ull;
            const uint32_t to = b.at<uint32_t>(e + 4);
            if (b.at<uint32_t>(e) == number && (to >> 31)) return tree + (to & 0x7fffffff);
        }
        return 0;
    }
    Bytes b;
    uint64_t sections = 0, tree = 0, rcdata = 0;
    uint32_t section_count = 0;
};

/// A shader made ours: its bindings, numbered for Direct3D, numbered again in Shape's order, all in set 0. entry: its
/// function's name. False: not a compute shader that binds what `want` says (another version of Lossless Scaling)
bool adopt(std::vector<uint32_t>& code, const Shape& want, std::string& entry, std::string& why) {
    struct Var { uint32_t pointer = 0, set_at = 0, binding_at = 0; };
    if (code.size() < 5 || code[0] != 0x07230203) { why = "not SPIR-V"; return false; }
    const uint32_t ids = code[3];
    if (!ids || ids > 1u << 20) { why = "damaged"; return false; }
    std::vector<Var> var(ids);
    std::vector<uint32_t> points_to(ids), kind(ids);   // (kind: 0 constants, 1 a sampler, 2 a picture read, 3 one written, +1)
    for (size_t at = 5; at < code.size();) {
        const uint32_t n = code[at] >> 16, op = code[at] & 0xffff;
        if (!n || n > code.size() - at) { why = "damaged"; return false; }
        const uint32_t* w = &code[at];
        const auto id = [&](uint32_t i) { return i < n && w[i] < ids ? w[i] : 0u; };
        if (op == 54) break;   // (OpFunction: the declarations are over)
        if (op == 17 && n >= 2 && w[1] == 9 && !dev.vk12.shaderFloat16) { why = "this driver has no half float shaders"; return false; }
        if (op == 15 && n >= 4 && w[1] == 5) {
            const char* s = reinterpret_cast<const char*>(w + 3);
            entry.assign(s, strnlen(s, (n - 3) * 4ull));
        }
        if (op == 71 && n >= 4) {   // (OpDecorate)
            if (w[2] == 34) var[id(1)].set_at = (uint32_t)at + 3;
            if (w[2] == 33) var[id(1)].binding_at = (uint32_t)at + 3;
        }
        if (op == 30) kind[id(1)] = 1;                             // (OpTypeStruct)
        if (op == 26) kind[id(1)] = 2;                             // (OpTypeSampler)
        if (op == 25 && n >= 9) kind[id(1)] = w[7] == 2 ? 4 : 3;   // (OpTypeImage, written or read)
        if (op == 32 && n >= 4) points_to[id(1)] = id(3);          // (OpTypePointer)
        if (op == 59 && n >= 4) var[id(2)].pointer = id(1);        // (OpVariable)
        at += n;
    }
    struct Slot { uint32_t kind, set, binding, set_at, binding_at; };
    std::vector<Slot> slots;
    uint32_t count[5] = {};
    for (const Var& v : var) {
        if (!v.pointer || !v.binding_at) continue;
        const uint32_t k = kind[points_to[v.pointer]];
        count[k]++;
        slots.push_back({k, v.set_at ? code[v.set_at] : 0, code[v.binding_at], v.set_at, v.binding_at});
    }
    if (entry.empty() || count[0] || count[1] != want.constants || count[2] != want.samplers || count[3] != want.reads ||
        count[4] != want.writes) {
        char b[96];
        snprintf(b, sizeof b, "binds %u/%u/%u/%u, not %u/%u/%u/%u", count[1], count[2], count[3], count[4], want.constants,
                 want.samplers, want.reads, want.writes);
        why = b;
        return false;
    }
    std::sort(slots.begin(), slots.end(), [](const Slot& a, const Slot& b) {
        return std::array{a.kind, a.set, a.binding} < std::array{b.kind, b.set, b.binding};
    });
    for (uint32_t i = 0; i < slots.size(); i++) {
        code[slots[i].binding_at] = i;
        if (slots[i].set_at) code[slots[i].set_at] = 0;
    }
    return true;
}

constexpr uint32_t kDepthThen = 9;   // (fg_guide.comp's binding for the frame before's depth: LSG4)
bool make_program(Program& out, const uint32_t* code, size_t bytes, const char* entry, const std::vector<VkDescriptorType>& types,
                  uint32_t push_bytes, bool depth_then = false) {
    std::vector<VkDescriptorSetLayoutBinding> bindings;
    for (VkDescriptorType t : types) bindings.push_back({(uint32_t)bindings.size(), t, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
    if (depth_then) bindings.push_back({kDepthThen, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
    VkDescriptorSetLayoutCreateInfo si{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    si.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR;
    si.bindingCount = (uint32_t)bindings.size(), si.pBindings = bindings.data();
    if (vkCreateDescriptorSetLayout(dev.device, &si, nullptr, &out.set) != VK_SUCCESS) return false;
    const VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT, 0, push_bytes};
    VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    li.setLayoutCount = 1, li.pSetLayouts = &out.set;
    li.pushConstantRangeCount = push_bytes ? 1 : 0, li.pPushConstantRanges = &range;
    if (vkCreatePipelineLayout(dev.device, &li, nullptr, &out.layout) != VK_SUCCESS) return false;
    VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    mi.codeSize = bytes, mi.pCode = code;
    VkShaderModule module = VK_NULL_HANDLE;
    {
        IntelDriverGate gate;   // (released before shared_compute_pipeline, which takes the same lock)
        if (extern_guarded_shader_module(&mi, &module) != VK_SUCCESS) return false;
    }
    VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    ci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT, ci.stage.module = module, ci.stage.pName = entry;
    ci.layout = out.layout;
    const VkResult r = shared_compute_pipeline(&ci, &out.pipeline);
    vkDestroyShaderModule(dev.device, module, nullptr);
    if (r != VK_SUCCESS) out.pipeline = VK_NULL_HANDLE;
    return r == VK_SUCCESS;
}

bool make_samplers() {
    const struct { VkSamplerAddressMode mode; VkBorderColor border; } want[kSamplers] = {
        {VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER, VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK},
        {VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER, VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE},
        {VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK},
    };
    for (int i = 0; i < kSamplers; i++) {
        VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        si.magFilter = si.minFilter = VK_FILTER_LINEAR;
        si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        si.addressModeU = si.addressModeV = si.addressModeW = want[i].mode;
        si.borderColor = want[i].border;
        si.maxLod = VK_LOD_CLAMP_NONE;
        if (vkCreateSampler(dev.device, &si, nullptr, &samplers[i]) != VK_SUCCESS) return false;
    }
    return true;
}

bool storage_format(VkFormat f) {
    VkFormatProperties p{};
    vkGetPhysicalDeviceFormatProperties(dev.physical, f, &p);
    const VkFormatFeatureFlags want = VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
    return (p.optimalTilingFeatures & want) == want;
}

bool read_file(const std::string& path, std::vector<uint8_t>& out) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    long size = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
    bool ok = size > 0 && size <= 64l << 20 && fseek(f, 0, SEEK_SET) == 0;   // (the real one is 7 to 8 MB)
    if (ok) {
        out.resize((size_t)size);
        ok = fread(out.data(), 1, out.size(), f) == out.size();
    }
    fclose(f);
    return ok;
}

Load load_all() {
    std::vector<std::string> places;
    if (const char* e = getenv("RX_VK_LOSSLESS_DLL"); e && *e) places.push_back(e);
#ifdef __PROSPERO__
    const std::string home = "/app0/";
#else
    const std::string home = game_folder_path();
#endif
    for (const char* name : {"lossless/Lossless.dll", "lossless/lossless.dll", "Lossless.dll"}) places.push_back(home + name);
    std::vector<uint8_t> file;
    std::string from;
    for (const std::string& p : places)
        if (read_file(p, file)) { from = p; break; }
    if (from.empty()) {
        logf("vk: lossless: no Lossless.dll (looked for %s): AMD FSR 3.1 makes the frames", places.front().c_str());
        return Load::NoFile;
    }
    uint32_t most = 0;
    for (const Shape& s : kShapes) most = std::max(most, s.bindings());
    if (!dev.push_descriptor || dev.max_push_descriptors < most || most > kMostBindings || !storage_format(VK_FORMAT_R8_UNORM) ||
        !storage_format(VK_FORMAT_R8G8B8A8_UNORM) || !storage_format(VK_FORMAT_R16G16B16A16_SFLOAT) || !make_samplers()) {
        logf("vk: lossless: this driver lacks a picture format, a sampler or the push descriptors it needs");
        return Load::NoDriver;
    }
    Resources res(file);
    if (!res.usable()) {
        logf("vk: lossless: %s is not a Windows DLL with resources", from.c_str());
        return Load::BadFile;
    }
    size_t made = 0;
    for (size_t i = 0; i < kShaders; i++) {
        const Shape& s = kShapes[i];
        if (s.use == (full_set() ? kLight : kFull)) continue;
        made++;
        const auto [data, bytes] = res.find(s.id + kHalfFloatSet);
        std::vector<uint32_t> code(bytes / 4);
        if (!code.empty()) std::memcpy(code.data(), data, code.size() * 4);
        std::string entry, why;
        if (!adopt(code, s, entry, why)) {
            logf("vk: lossless: shader %u of %s cannot be used: %s (another version of Lossless Scaling?)", s.id, from.c_str(),
                 why.c_str());
            return Load::BadFile;
        }
        std::vector<VkDescriptorType> types;
        types.insert(types.end(), s.constants, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER);
        types.insert(types.end(), s.samplers, VK_DESCRIPTOR_TYPE_SAMPLER);
        types.insert(types.end(), s.reads, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE);
        types.insert(types.end(), s.writes, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE);
        if (!make_program(programs[i], code.data(), code.size() * 4, entry.c_str(), types, 0)) {
            logf("vk: lossless: the driver did not make shader %u", s.id);
            return Load::NoDriver;
        }
    }
    const VkDescriptorType S = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    const VkDescriptorType I = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
    guide_made = make_program(guide_programs[kFigures], BUILTIN_SPV_ARGS(FG_GUIDE_FIGURES_COMP_SPV), "main", {I, I, S, S}, sizeof(GuidePush)) &&
                 make_program(guide_programs[kGrow], BUILTIN_SPV_ARGS(FG_GUIDE_GROW_COMP_SPV), "main", {I, I}, sizeof(GuidePush)) &&
                 make_program(guide_programs[kGround], BUILTIN_SPV_ARGS(FG_GUIDE_GROUND_COMP_SPV), "main", {I, I, S, S, S}, sizeof(GuidePush)) &&
                 make_program(guide_programs[kFill], BUILTIN_SPV_ARGS(FG_GUIDE_FILL_COMP_SPV), "main", {I, S}, sizeof(GuidePush)) &&
                 make_program(guide_programs[kMark], BUILTIN_SPV_ARGS(FG_GUIDE_MARK_COMP_SPV), "main", {I, I, S, S, S, S, S}, sizeof(GuidePush), true) &&
                 make_program(guide_programs[kSpread], BUILTIN_SPV_ARGS(FG_GUIDE_SPREAD_COMP_SPV), "main", {I, S}, sizeof(GuidePush)) &&
                 make_program(guide_programs[kWeight], BUILTIN_SPV_ARGS(FG_GUIDE_WEIGHT_COMP_SPV), "main", {I, I, S, S, S, S, S, I}, sizeof(GuidePush), true) &&
                 make_program(guide_programs[kApply], BUILTIN_SPV_ARGS(FG_GUIDE_APPLY_COMP_SPV), "main", {I, I, S, S, S, S, S, S, I}, sizeof(GuidePush), true) &&
                 make_program(guide_programs[kKeep], BUILTIN_SPV_ARGS(FG_GUIDE_KEEP_COMP_SPV), "main", {I, S}, sizeof(GuidePush));
    swing_made = make_program(swing_programs[0], BUILTIN_SPV_ARGS(FG_SWING_NOW_COMP_SPV), "main", {I, S, S, S, I}, sizeof(SwingPush)) &&
                 make_program(swing_programs[1], BUILTIN_SPV_ARGS(FG_SWING_THEN_COMP_SPV), "main", {I, S}, sizeof(SwingPush)) &&
                 make_program(swing_programs[2], BUILTIN_SPV_ARGS(FG_SWING_MADE_COMP_SPV), "main", {I, S, S, S, S, S, I, I, I}, sizeof(SwingPush)) &&
                 make_program(swing_programs[3], BUILTIN_SPV_ARGS(FG_SWING_KEEP_COMP_SPV), "main", {I, S, S}, sizeof(SwingPush));
    if (!guide_made) logf("vk: lossless: the guide's shaders were not made: its frames are shown as they are");
    logf("vk: lossless: ready: %zu shaders of its %s set from %s (%zu bytes)", made, full_set() ? "full" : "light", from.c_str(),
         file.size());
    return Load::Ready;
}

void start_loading() {
    int was = (int)Load::Idle;
    if (!load_state.compare_exchange_strong(was, (int)Load::Running)) return;
    jobs_push([] { load_state.store((int)load_all(), std::memory_order_release); }, false, nullptr,
              [] { load_state.store((int)Load::NoDriver, std::memory_order_release); });
}

// ---- the chain, as steps over pictures ----

constexpr int kLevels = 7;        // (the picture's sizes, each half the one before)
constexpr int kFlowLevels = 6;    // (those the two frames are matched at first)
constexpr int kFinest = 3;        // (the finest levels, refined a second time)
constexpr int kAges = 3;          // (the frames whose features are kept: this one and the two before)

enum : int { kNone = -1, kBefore = -2, kNow = -3, kMade = -4 };   // (pictures that are not the chain's own)
enum class Blk : uint8_t { Plain, Middle, MiddleFirst, MiddleFirstFine, Count };   // (the constants a step is given)

struct Picture {
    uint32_t w = 1, h = 1;
    VkFormat format = VK_FORMAT_R8G8B8A8_UNORM;
    bool kept = false;         // (its last kAges frames' stay)
    int from = 0, until = 0;   // (the groups that write it and read it last)
    int slot = 0;              // (the first of its images)
};
struct Read {
    int picture = kNone;
    int age = 0;
};
struct Step {
    uint16_t shader = 0;
    size_t program = 0;
    Blk constants = Blk::Plain;
    uint8_t sampler[2] = {};
    std::vector<Read> in;
    std::vector<int> out;
    uint32_t groups[2] = {1, 1};
    int group = 0;
    bool features = false;     // (part of reading a new frame, done even when no frame is made)
};
struct Image {
    VkImage image = VK_NULL_HANDLE;
    VmaAllocation memory = nullptr;
    VkImageView view = VK_NULL_HANDLE;
    uint32_t w = 0, h = 0;
    VkFormat format = VK_FORMAT_UNDEFINED;
    int until = 0;             // (schedule: the group its picture is read last in; a kept one's never ends)
};

struct Chain {
    uint32_t width = 0, height = 0;
    float scale = 1.0f;
    std::vector<Picture> pictures;
    std::vector<Step> steps;       // (by group)
    std::vector<Image> images;
    Image marks, spread;           // (the guide's, a pixel for 8x8 of the picture)
    Image outlines[2], middles, weight;   // (and for 2x2: the figures' outlines, their motion halfway, how far the still world is taken and a glow's light on it)
    Image nothing;                 // (1x1 black: what a step reads where there is nothing yet)
    Image depth_then;              // (LSG4: the frame before's depth, at the size the game draws at: 3.5 MB at 1280x720)
    uint64_t depth_of = 0;         // (the present it is from)
    bool depth_marked = false;     // (LSG5: with its figures marked)
    bool cleared = false;
    uint64_t frame = 0, sequence = 0;
    int known = 0;                 // (how many frames in a row it has read, kAges at most)
    uint64_t made = 0, held = 0, swung = 0;   // (swung: of those made, in a fast turn: LSG5)
} chain;

/// Lossless Scaling's chain for pictures of w x h, its matching at `scale` of their size
void describe(Chain& c, uint32_t w, uint32_t h, float scale) {
    const auto size = [](uint32_t v) { return std::max(1u, v); };
    const auto picture = [&](uint32_t pw, uint32_t ph, VkFormat f, bool kept = false) {
        c.pictures.push_back({size(pw), size(ph), f, kept});
        return (int)c.pictures.size() - 1;
    };
    const auto step = [&](uint16_t shader, Blk constants, std::initializer_list<int> s, std::vector<Read> in, std::vector<int> out,
                          uint32_t tile, uint32_t cover_w, uint32_t cover_h) -> Step& {
        Step& t = c.steps.emplace_back();
        t.shader = shader, t.program = shape_index(shader), t.constants = constants;
        std::copy(s.begin(), s.end(), t.sampler);
        t.in = std::move(in), t.out = std::move(out);
        t.groups[0] = (cover_w + tile - 1) / tile, t.groups[1] = (cover_h + tile - 1) / tile;
        return t;
    };
    const VkFormat bytes = VK_FORMAT_R8G8B8A8_UNORM, one = VK_FORMAT_R8_UNORM, vectors = VK_FORMAT_R16G16B16A16_SFLOAT;
    const uint32_t fw = size((uint32_t)((float)w * scale)), fh = size((uint32_t)((float)h * scale));

    // The new frame in grey at each size, and its features there, a quarter of that size
    std::vector<int> grey;
    for (int l = 0; l < kLevels; l++) grey.push_back(picture(fw >> l, fh >> l, one));
    step(255, Blk::Plain, {kSampBlack}, {{kNow}}, grey, 64, fw, fh).features = true;
    const Set& set = full_set() ? kFullSet : kLightSet;
    std::array<std::vector<int>, kLevels> features;
    const auto pictures = [&](int n, uint32_t pw, uint32_t ph, bool kept = false) {
        std::vector<int> v;
        for (int i = 0; i < n; i++) v.push_back(picture(pw, ph, bytes, kept));
        return v;
    };
    const auto reads = [](const std::vector<int>& from, std::initializer_list<int> more = {}) {
        std::vector<Read> r;
        for (int p : from) r.push_back({p});
        for (int p : more) r.push_back({p});
        return r;
    };
    for (int l = 0; l < kLevels; l++) {
        const uint32_t hw = (size(fw >> l) + 1) / 2, hh = (size(fh >> l) + 1) / 2, qw = (hw + 1) / 2, qh = (hh + 1) / 2;
        const std::vector<int> a = pictures(set.half, hw, hh), b = pictures(set.half, hw, hh), d = pictures(set.wide, qw, qh);
        features[l] = pictures(set.wide, qw, qh, true);
        step(set.features[0], Blk::Plain, {kSampBlack}, {{grey[l]}}, a, 8, hw, hh).features = true;
        step(set.features[1], Blk::Plain, {kSampBlack}, reads(a), b, 8, hw, hh).features = true;
        step(set.features[2], Blk::Plain, {kSampBlack}, reads(b), d, 8, qw, qh).features = true;
        step(set.features[3], Blk::Plain, {kSampBlack}, reads(d), features[l], 8, qw, qh).features = true;
    }
    const auto seen = [&](int l, std::initializer_list<int> ages) {
        std::vector<Read> r;
        for (int age : ages)
            for (int p : features[l]) r.push_back({p, age});
        return r;
    };
    // Three steps at one size, each from all the pictures of the one before: the shape of every refinement below
    const auto refine = [&](const uint16_t* shaders, std::vector<int> from, int each, uint32_t pw, uint32_t ph) {
        for (int i = 0; i < 3; i++) {
            const std::vector<int> to = pictures(each, pw, ph);
            step(shaders[i], Blk::Plain, {kSampBlack}, reads(from), to, 8, pw, ph);
            from = to;
        }
        return from;
    };

    // What changed over the last three frames, at the sizes the motion is looked for
    const uint32_t bw = c.pictures[features[0][0]].w, bh = c.pictures[features[0][0]].h;
    std::vector<int> change = pictures(2, bw, bh);
    step(set.change[0], Blk::Plain, {kSampWhite}, seen(0, {2, 1, 0}), change, 8, bw, bh);
    change = refine(&set.change[1], change, 2, bw, bh);
    std::vector<int> hint;
    for (int l = 0; l < kFlowLevels; l++) hint.push_back(picture(bw >> l, bh >> l, one));
    step(set.change[4], Blk::Middle, {kSampBlack}, reads(change), hint, 32, bw, bh);

    // The motion, from the smallest size to the largest, each from the one before; the finest sizes twice more, for what
    // the first pass left (its outline, and what one of the frames hides)
    int motion = kNone, outline = kNone, hidden = kNone;
    for (int l = kLevels - 1; l >= 0; l--) {
        const uint32_t pw = c.pictures[features[l][0]].w, ph = c.pictures[features[l][0]].h;
        const auto with = [](std::vector<Read> r, std::initializer_list<int> more) {
            for (int p : more) r.push_back({p});
            return r;
        };
        const int coarser = motion;
        const Blk k = l == kLevels - 1 ? Blk::MiddleFirst : Blk::Middle;
        std::vector<int> t = pictures(3, pw, ph);
        step(set.motion[0], k, {kSampWhite, kSampEdge}, with(seen(l, {1, 0}), {coarser}), t, 8, pw, ph);
        t = refine(&set.motion[1], t, set.wide, pw, ph);
        motion = picture(pw, ph, vectors);
        step(set.motion[4], k, {kSampBlack, kSampEdge}, reads(t, {coarser, hint[std::min(l, kFlowLevels - 1)]}), {motion}, 8, pw, ph);
        if (l >= kFinest) continue;
        const bool first = l == kFinest - 1;
        const Blk kf = first ? Blk::MiddleFirstFine : Blk::Middle;
        const int above = first ? kNone : coarser;
        t = pictures(3, pw, ph);
        step(set.motion[0], kf, {kSampWhite, kSampEdge}, with(seen(l, {1, 0}), {above}), t, 8, pw, ph);
        t = refine(&set.outline[0], t, set.wide, pw, ph);
        const int new_outline = picture(pw, ph, vectors);
        step(set.outline[3], kf, {kSampBlack, kSampEdge}, reads(t, {above, hint[l]}), {new_outline}, 8, pw, ph);
        t = pictures(set.thin, pw, ph);
        step(set.hidden[0], kf, {kSampWhite, kSampEdge}, with(seen(l, {1, 0}), {above, outline}), t, 8, pw, ph);
        t = refine(&set.hidden[1], t, set.thin, pw, ph);
        const int new_hidden = picture(pw, ph, vectors);
        step(set.hidden[4], kf, {kSampBlack, kSampEdge}, reads(t, {hidden}), {new_hidden}, 8, pw, ph);
        outline = new_outline, hidden = new_hidden;
    }
    step(256, Blk::Middle, {kSampBlack, kSampEdge}, {{kBefore}, {kNow}, {motion}, {outline}, {hidden}}, {kMade}, 16, w, h);
}

/// Each step as early as what it reads allows, and the pictures over as few images as that order lets them share.
/// False: the table above and the shaders' shapes disagree (a mistake here, told before anything is recorded)
bool schedule(Chain& c) {
    for (Step& s : c.steps) {
        if (s.program >= kShaders) return false;
        const Shape& want = kShapes[s.program];
        if (s.in.size() != want.reads || s.out.size() != want.writes || (s.constants != Blk::Plain && !want.constants)) return false;
        // (the steps are written in an order they could run in: a step's inputs have their group by now)
        for (const Read& r : s.in)
            if (r.picture >= 0 && r.age == 0) s.group = std::max(s.group, c.pictures[r.picture].from + 1);
        for (int p : s.out)
            if (p >= 0) c.pictures[p].from = c.pictures[p].until = s.group;
    }
    int last_features = 0;
    for (const Step& s : c.steps)
        if (s.features) last_features = std::max(last_features, s.group);
    // (a step that reads only older frames' features would otherwise run among the new frame's)
    for (const Step& s : c.steps) {
        if (!s.features && s.group <= last_features) return false;
        for (const Read& r : s.in)
            if (r.picture >= 0) c.pictures[r.picture].until = std::max(c.pictures[r.picture].until, s.group);
    }
    std::stable_sort(c.steps.begin(), c.steps.end(), [](const Step& a, const Step& b) { return a.group < b.group; });
    std::vector<int> order;
    for (int i = 0; i < (int)c.pictures.size(); i++) order.push_back(i);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return c.pictures[a].from < c.pictures[b].from; });
    const auto add = [&](const Picture& p, int until) {
        Image i;
        i.w = p.w, i.h = p.h, i.format = p.format, i.until = until;
        c.images.push_back(i);
        return (int)c.images.size() - 1;
    };
    for (int at : order) {
        Picture& p = c.pictures[at];
        if (p.kept) {
            p.slot = add(p, INT32_MAX);
            for (int age = 1; age < kAges; age++) add(p, INT32_MAX);
            continue;
        }
        p.slot = -1;
        for (int i = 0; i < (int)c.images.size() && p.slot < 0; i++) {
            Image& m = c.images[i];
            if (m.w == p.w && m.h == p.h && m.format == p.format && m.until < p.from) p.slot = i, m.until = p.until;
        }
        if (p.slot < 0) p.slot = add(p, p.until);
    }
    return true;
}

bool make_image(Image& i, VkImageUsageFlags more) {
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType = VK_IMAGE_TYPE_2D;
    ci.format = i.format;
    ci.extent = {i.w, i.h, 1};
    ci.mipLevels = ci.arrayLayers = 1;
    ci.samples = VK_SAMPLE_COUNT_1_BIT;
    ci.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | more;
    fg_async_share(ci);
    if (!create_image(ci, i.image, i.memory)) {
        i.image = VK_NULL_HANDLE, i.memory = nullptr;
        return false;
    }
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = i.image, vi.viewType = VK_IMAGE_VIEW_TYPE_2D, vi.format = i.format;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(dev.device, &vi, nullptr, &i.view) == VK_SUCCESS) return true;
    i.view = VK_NULL_HANDLE;
    return false;
}
void drop(Image& i) {
    if (i.view) vkDestroyImageView(dev.device, i.view, nullptr);
    if (i.image) destroy_image(i.image, i.memory);
    i = {};
}
/// (the images may still be in use by the last frames: rare, a new size or another maker chosen in the menu)
void drop_chain() {
    if (chain.nothing.image || !chain.images.empty()) {
        std::lock_guard lock(dev.present_mu);
        device_wait_idle_locked();
        for (Image& i : chain.images) drop(i);
        drop(chain.nothing), drop(chain.marks), drop(chain.spread);
        drop(chain.outlines[0]), drop(chain.outlines[1]), drop(chain.middles), drop(chain.weight), drop(chain.depth_then);
    }
    chain = Chain{};
}

/// How much of the picture's size the motion is looked for at: all of it to 1200 lines, three quarters above (1440p then
/// costs about what 1080p does). RX_VK_LOSSLESS_FLOW=0.25 .. 1
float flow_scale(uint32_t height) {
    static const float asked = getenv("RX_VK_LOSSLESS_FLOW") ? (float)atof(getenv("RX_VK_LOSSLESS_FLOW")) : 0.0f;
    if (asked > 0.0f) return std::clamp(asked, 0.25f, 1.0f);
    return height > 1200 ? 0.75f : 1.0f;
}

bool ready_at(uint32_t w, uint32_t h, bool room) {
    if (chain.width == w && chain.height == h) return true;
    static uint32_t failed_w = 0, failed_h = 0;   // (not asked again each frame)
    if (!room || (failed_w == w && failed_h == h)) return false;
    drop_chain();
    const float scale = flow_scale(h);
    describe(chain, w, h, scale);
    if (!schedule(chain)) {
        logf("vk: lossless: the chain's table is inconsistent (a mistake in vk_lossless.cpp): not used");
        failed_w = w, failed_h = h;
        chain = Chain{};
        return false;
    }
    bool ok = true;
    uint64_t bytes = 0;
    for (Image& i : chain.images) {
        ok = ok && make_image(i, 0);
        if (ok) bytes += allocation_size(i.memory);
    }
    chain.nothing.w = chain.nothing.h = 1, chain.nothing.format = VK_FORMAT_R8G8B8A8_UNORM;
    ok = ok && make_image(chain.nothing, VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    for (Image* i : {&chain.marks, &chain.spread}) {
        i->w = (w + 7) / 8, i->h = (h + 7) / 8, i->format = VK_FORMAT_R16G16B16A16_SFLOAT;
        ok = ok && make_image(*i, 0);
    }
    for (Image* i : {&chain.outlines[0], &chain.outlines[1], &chain.middles, &chain.weight}) {   // (10 MB at 1080p)
        i->w = (w + 1) / 2, i->h = (h + 1) / 2, i->format = i == &chain.weight ? VK_FORMAT_R16G16B16A16_SFLOAT : VK_FORMAT_R32_UINT;
        ok = ok && make_image(*i, i == &chain.weight ? 0 : VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    }
    if (!ok) {
        logf("vk: lossless: its images at %ux%u were not made: AMD FSR 3.1 makes the frames", w, h);
        failed_w = w, failed_h = h;
        drop_chain();
        return false;
    }
    chain.width = w, chain.height = h, chain.scale = scale;
    logf("vk: lossless: %ux%u, motion looked for at %.2f: %zu steps in %d groups, %zu pictures in %zu images (%.1f MB)", w, h, scale,
         chain.steps.size(), chain.steps.back().group + 1, chain.pictures.size(), chain.images.size(), bytes / 1048576.0);
    return true;
}

// ---- a frame ----

void barrier(VkCommandBuffer cmd, VkPipelineStageFlags2 from, VkAccessFlags2 wrote, VkPipelineStageFlags2 to, VkAccessFlags2 uses) {
    VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    b.srcStageMask = from, b.srcAccessMask = wrote, b.dstStageMask = to, b.dstAccessMask = uses;
    VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    d.memoryBarrierCount = 1, d.pMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cmd, &d);
}
constexpr VkPipelineStageFlags2 kCompute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
constexpr VkAccessFlags2 kReadWrite = VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT;

/// The chain's new images to GENERAL, and the one that stands for nothing made black
void first_use(VkCommandBuffer cmd) {
    if (chain.cleared) return;
    chain.cleared = true;
    std::vector<VkImageMemoryBarrier2> b;
    const auto general = [&](const Image& i) {
        VkImageMemoryBarrier2 m{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        m.dstStageMask = kCompute | VK_PIPELINE_STAGE_2_TRANSFER_BIT;
        m.dstAccessMask = kReadWrite | VK_ACCESS_2_TRANSFER_WRITE_BIT;
        m.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, m.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        m.srcQueueFamilyIndex = m.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        m.image = i.image, m.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        b.push_back(m);
    };
    for (const Image& i : chain.images) general(i);
    for (const Image* i : {&chain.nothing, &chain.marks, &chain.spread, &chain.outlines[0], &chain.outlines[1], &chain.middles, &chain.weight})
        general(*i);
    VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    d.imageMemoryBarrierCount = (uint32_t)b.size(), d.pImageMemoryBarriers = b.data();
    vkCmdPipelineBarrier2(cmd, &d);
    const VkClearColorValue black{};
    const VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdClearColorImage(cmd, chain.nothing.image, VK_IMAGE_LAYOUT_GENERAL, &black, 1, &all);
    barrier(cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, kCompute, VK_ACCESS_2_SHADER_READ_BIT);
}

struct Constants {   // (the shaders' own layout)
    uint32_t offset[2] = {};
    uint32_t first = 0, first_fine = 0;
    uint32_t colour_kind = 0, hdr = 0;
    float inverse_scale = 1.0f, time = 0.0f, ui_threshold = 0.5f;
    uint32_t unused[3] = {};
};
static_assert(sizeof(Constants) == 48);

/// The steps of the chain that read the new frame (features), or the rest, up to the made frame
void record(VkCommandBuffer cmd, const Inputs& in, bool features, const VkDescriptorBufferInfo* blocks) {
    const auto view = [&](int p, int age) -> VkImageView {
        if (p == kBefore) return in.before;
        if (p == kNow) return in.now;
        if (p == kMade) return in.made;
        if (p < 0) return chain.nothing.view;
        const Picture& q = chain.pictures[p];
        if (!q.kept) return chain.images[q.slot].view;
        age = std::min(age, chain.known - 1);   // (right after a cut: the oldest frame there is, for the older ones)
        return chain.images[q.slot + (int)((chain.frame + kAges - (uint64_t)age) % kAges)].view;
    };
    int group = -1;
    uint16_t bound = 0;
    for (const Step& s : chain.steps) {
        if (s.features != features) continue;
        if (s.group != group) {
            if (group >= 0) barrier(cmd, kCompute, VK_ACCESS_2_SHADER_WRITE_BIT, kCompute, kReadWrite);
            group = s.group;
        }
        const Shape& shape = kShapes[s.program];
        const Program& program = programs[s.program];
        VkDescriptorImageInfo info[kMostBindings];
        VkWriteDescriptorSet write[kMostBindings];
        uint32_t n = 0;
        const auto bind = [&](VkDescriptorType type, VkSampler sampler, VkImageView v) {
            info[n] = {sampler, v, VK_IMAGE_LAYOUT_GENERAL};
            write[n] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            write[n].dstBinding = n, write[n].descriptorCount = 1, write[n].descriptorType = type;
            write[n].pImageInfo = &info[n];
            n++;
        };
        if (shape.constants) {
            write[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            write[0].descriptorCount = 1, write[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            write[0].pBufferInfo = &blocks[(int)s.constants];
            n = 1;
        }
        for (int i = 0; i < shape.samplers; i++) bind(VK_DESCRIPTOR_TYPE_SAMPLER, samplers[s.sampler[i]], VK_NULL_HANDLE);
        for (const Read& r : s.in) bind(VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_NULL_HANDLE, view(r.picture, r.age));
        for (int p : s.out) bind(VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_NULL_HANDLE, view(p, 0));
        if (bound != s.shader) vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, program.pipeline), bound = s.shader;
        vkCmdPushDescriptorSetKHR(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, program.layout, 0, n, write);
        vkCmdDispatch(cmd, s.groups[0], s.groups[1], 1);
    }
    barrier(cmd, kCompute, VK_ACCESS_2_SHADER_WRITE_BIT, kCompute | VK_PIPELINE_STAGE_2_TRANSFER_BIT,
            kReadWrite | VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT);
}

/// RX_VK_LOSSLESS_GUIDE: 0 off (Lossless Scaling's frame as it is); 1 (default) the still world and the figures held to the game's
/// own motion where the pictures alone go wrong (fg_guide.comp); 2 the same, with what it did shown in green, blue and red
int guide_mode() {
    static const int mode = getenv("RX_VK_LOSSLESS_GUIDE") ? std::clamp(atoi(getenv("RX_VK_LOSSLESS_GUIDE")), 0, 2) : 1;
    return mode;
}
/// (2026-12-16, LSG4) RX_VK_FG_LSG4=0: as before (LSG3). What near things of the still world hide is taken from the frame that shows it, and a
/// strip from one frame alone has the brightness of its place (fg_guide.comp); vk_framegen.cpp's part of it, the HUD's pieces and
/// the room FSR 3.1 asks for when it is chosen again, goes by the same switch
bool lsg4() {
    static const bool on = !getenv("RX_VK_FG_LSG4") || atoi(getenv("RX_VK_FG_LSG4")) != 0;
    return on;
}
/// This frame's depth for the next one's guide
SwingPush swing_push(const Inputs& in) {
    SwingPush push{};
    std::memcpy(push.reproject, in.reproject, sizeof push.reproject);
    push.jitter[0] = in.clip_jitter[0], push.jitter[1] = in.clip_jitter[1];
    push.size[0] = (int32_t)in.width, push.size[1] = (int32_t)in.height;
    push.render[0] = (int32_t)in.render_width, push.render[1] = (int32_t)in.render_height, push.mode = guide_mode();
    return push;
}
void keep_depth(VkCommandBuffer cmd, const Inputs& in) {
    if (!lsg4() || !guide_mode() || !guide_made || !in.depth || !in.reproject || !in.render_width || !in.render_height) return;
    Image& i = chain.depth_then;
    if (i.image && (i.w < in.render_width || i.h < in.render_height)) {   // (a larger one: the last frames may still read it)
        std::lock_guard lock(dev.present_mu);
        device_wait_idle_locked();
        drop(i);
    }
    if (!i.image) {
        static bool failed = false;
        if (failed || !in.allow_alloc) return;
        i.w = in.render_width, i.h = in.render_height, i.format = VK_FORMAT_R32_SFLOAT;
        if (!make_image(i, 0)) {
            drop(i), failed = true;
            logf("vk: lossless: no image for the frame before's depth: near things' edges as before (LSG4)");
            return;
        }
        VkImageMemoryBarrier2 m{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        m.dstStageMask = kCompute, m.dstAccessMask = kReadWrite;
        m.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, m.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        m.srcQueueFamilyIndex = m.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        m.image = i.image, m.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        d.imageMemoryBarrierCount = 1, d.pImageMemoryBarriers = &m;
        vkCmdPipelineBarrier2(cmd, &d);
    }
    const bool marked = swing_made && in.motion;   // (LSG5: and where its figures are, in the lowest bit)
    const VkDescriptorImageInfo info[3] = {{VK_NULL_HANDLE, i.view, VK_IMAGE_LAYOUT_GENERAL}, {samplers[kSampEdge], in.depth, VK_IMAGE_LAYOUT_GENERAL},
                                           {samplers[kSampEdge], in.motion, VK_IMAGE_LAYOUT_GENERAL}};
    VkWriteDescriptorSet write[3] = {{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}, {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}, {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}};
    for (uint32_t n = 0; n < 3; n++) {
        write[n].dstBinding = n, write[n].descriptorCount = 1, write[n].pImageInfo = &info[n];
        write[n].descriptorType = n ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
    }
    const Program& p = marked ? swing_programs[3] : guide_programs[kKeep];
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, p.pipeline);
    vkCmdPushDescriptorSetKHR(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, p.layout, 0, marked ? 3 : 2, write);
    if (marked) {
        const SwingPush push = swing_push(in);
        vkCmdPushConstants(cmd, p.layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof push, &push);
    } else {
        GuidePush push{};
        push.render[0] = (int32_t)in.render_width, push.render[1] = (int32_t)in.render_height;
        vkCmdPushConstants(cmd, p.layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof push, &push);
    }
    vkCmdDispatch(cmd, (in.render_width + 7) / 8, (in.render_height + 7) / 8, 1);
    barrier(cmd, kCompute, VK_ACCESS_2_SHADER_WRITE_BIT, kCompute, kReadWrite);
    chain.depth_of = in.sequence, chain.depth_marked = marked;
}
bool guide(VkCommandBuffer cmd, const Inputs& in) {
    if (!guide_mode() || !guide_made || !in.depth || !in.motion || !in.reproject || !in.render_width || !in.render_height) return false;
    GprofSpan span(cmd, "lossless guide");
    GuidePush push{};
    std::memcpy(push.reproject, in.reproject, sizeof push.reproject);
    push.jitter[0] = in.clip_jitter[0], push.jitter[1] = in.clip_jitter[1];
    push.size[0] = (int32_t)in.width, push.size[1] = (int32_t)in.height;
    push.render[0] = (int32_t)in.render_width, push.render[1] = (int32_t)in.render_height, push.mode = guide_mode();
    const bool then = chain.depth_then.image && chain.depth_of + 1 == in.sequence;
    push.more = !lsg4() ? 0 : then ? 2 : 1;
    const VkClearColorValue none{};
    const VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    for (const Image* i : {&chain.outlines[0], &chain.middles}) vkCmdClearColorImage(cmd, i->image, VK_IMAGE_LAYOUT_GENERAL, &none, 1, &all);
    barrier(cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, kCompute, kReadWrite);
    struct View {
        VkImageView view;
        bool storage = false;   // (else sampled)
    };
    const auto pass = [&](int which, std::initializer_list<View> views, uint32_t w, uint32_t h, int turn = 0) {
        VkDescriptorImageInfo info[10];
        VkWriteDescriptorSet write[10];
        uint32_t n = 0;
        for (const View& v : views) {
            info[n] = {v.storage ? VK_NULL_HANDLE : samplers[kSampEdge], v.view, VK_IMAGE_LAYOUT_GENERAL};
            write[n] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            write[n].dstBinding = n, write[n].descriptorCount = 1, write[n].pImageInfo = &info[n];
            write[n].descriptorType = v.storage ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            n++;
        }
        if (which == kMark || which == kWeight || which == kApply) {   // (LSG4; black where there is none: not read)
            info[n] = {samplers[kSampEdge], then ? chain.depth_then.view : chain.nothing.view, VK_IMAGE_LAYOUT_GENERAL};
            write[n] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            write[n].dstBinding = kDepthThen, write[n].descriptorCount = 1, write[n].pImageInfo = &info[n];
            write[n].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            n++;
        }
        push.turn = turn;
        const Program& p = guide_programs[which];
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, p.pipeline);
        vkCmdPushDescriptorSetKHR(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, p.layout, 0, n, write);
        vkCmdPushConstants(cmd, p.layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof push, &push);
        vkCmdDispatch(cmd, (w + 7) / 8, (h + 7) / 8, 1);
        barrier(cmd, kCompute, VK_ACCESS_2_SHADER_WRITE_BIT, kCompute | VK_PIPELINE_STAGE_2_TRANSFER_BIT,
                kReadWrite | VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT);
    };
    const View depth{in.depth}, motion{in.motion}, before{in.before}, now{in.now};
    const View outlines{chain.outlines[0].view, true}, other{chain.outlines[1].view, true}, middles{chain.middles.view, true};
    const uint32_t hw = chain.weight.w, hh = chain.weight.h, tw = chain.marks.w, th = chain.marks.h;
    pass(kFigures, {outlines, middles, depth, motion}, in.render_width, in.render_height);
    for (int turn = 0; turn < 4; turn++) pass(kGrow, {turn & 1 ? outlines : other, turn & 1 ? other : outlines}, hw, hh, turn);
    pass(kGround, {{chain.marks.view, true}, outlines, depth, motion, now}, tw, th);
    pass(kFill, {{chain.spread.view, true}, {chain.marks.view}}, tw, th);
    pass(kMark, {{chain.marks.view, true}, outlines, depth, motion, before, now, {chain.spread.view}}, tw, th);
    pass(kSpread, {{chain.spread.view, true}, {chain.marks.view}}, tw, th);
    pass(kWeight, {{chain.weight.view, true}, outlines, depth, motion, before, now, {chain.spread.view}, {in.made, true}}, hw, hh);
    pass(kApply, {{in.made, true}, outlines, depth, motion, before, now, {chain.spread.view}, {chain.weight.view}, middles}, in.width, in.height);
    return true;
}

/// (LSG5) RX_VK_FG_LSG5=0: fast turns as before
bool lsg5() {
    static const bool on = !getenv("RX_VK_FG_LSG5") || atoi(getenv("RX_VK_FG_LSG5")) != 0;
    return on;
}
/// From how far on a turn is too fast for the pictures alone. A stick's full turn carries what is far away over 0.06 of the picture's
/// width from one frame to the next, at most 0.09; Link, whom the camera turns about, is lost between 0.095 and 0.107 (worked out on
/// scenes whose middle frame is known), and a 180 degree turn reaches 0.3
constexpr float kSwing = 0.10f;
/// How far the camera's turn carries what is far away across the middle of the picture from one frame to the next, as a part of the
/// picture's width
float swing_of(const Inputs& in) {
    const float* r = in.reproject;
    if (!r || !in.width) return 0.0f;
    const float w = r[14] + r[15];
    return w > 1e-6f ? std::hypot((r[2] + r[3]) / w * 0.5f, (r[6] + r[7]) / w * 0.5f * (float)in.height / (float)in.width) : 9.0f;
}
bool invert(const float* m, float* out) {
    double a[4][8];
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 8; j++) a[i][j] = j < 4 ? m[i * 4 + j] : j - 4 == i ? 1.0 : 0.0;
    for (int i = 0; i < 4; i++) {
        int p = i;
        for (int r = i + 1; r < 4; r++)
            if (std::fabs(a[r][i]) > std::fabs(a[p][i])) p = r;
        if (std::fabs(a[p][i]) < 1e-12) return false;
        std::swap(a[p], a[i]);
        for (int j = 7; j >= i; j--) a[i][j] /= a[i][i];
        for (int r = 0; r < 4; r++)
            if (r != i)
                for (int j = 7; j >= i; j--) a[r][j] -= a[r][i] * a[i][j];
    }
    for (int i = 0; i < 16; i++) out[i] = (float)a[i / 4][4 + i % 4];
    return true;
}
/// (LSG5) The frame halfway while the camera swings round: from the two frames by the game's own motion alone (fg_swing.comp)
void swing(VkCommandBuffer cmd, const Inputs& in) {
    GprofSpan span(cmd, "lossless swing");
    SwingPush push = swing_push(in);
    float back[16];
    if (lsg4() && chain.depth_then.image && chain.depth_of + 1 == in.sequence && invert(in.reproject, back)) push.then = chain.depth_marked ? 2 : 1;
    const VkClearColorValue none{};
    const VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    for (const Image* i : {&chain.middles, &chain.outlines[0], &chain.outlines[1]}) vkCmdClearColorImage(cmd, i->image, VK_IMAGE_LAYOUT_GENERAL, &none, 1, &all);
    barrier(cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, kCompute, kReadWrite);
    const auto pass = [&](int which, std::initializer_list<VkImageView> views, uint32_t storage, uint32_t w, uint32_t h) {
        VkDescriptorImageInfo info[9];
        VkWriteDescriptorSet write[9];
        uint32_t n = 0;
        for (VkImageView v : views) {
            const bool st = storage >> n & 1u;
            info[n] = {st ? VK_NULL_HANDLE : samplers[kSampEdge], v, VK_IMAGE_LAYOUT_GENERAL};
            write[n] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            write[n].dstBinding = n, write[n].descriptorCount = 1, write[n].pImageInfo = &info[n];
            write[n].descriptorType = st ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            n++;
        }
        const Program& p = swing_programs[which];
        std::memcpy(push.reproject, which == 1 ? back : in.reproject, sizeof push.reproject);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, p.pipeline);
        vkCmdPushDescriptorSetKHR(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, p.layout, 0, n, write);
        vkCmdPushConstants(cmd, p.layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof push, &push);
        vkCmdDispatch(cmd, (w + 7) / 8, (h + 7) / 8, 1);
    };
    pass(0, {chain.middles.view, in.depth, in.motion, in.now, chain.outlines[1].view}, 1u | 1u << 4, in.render_width, in.render_height);
    if (push.then) pass(1, {chain.outlines[0].view, chain.depth_then.view}, 1u, in.render_width, in.render_height);
    barrier(cmd, kCompute, VK_ACCESS_2_SHADER_WRITE_BIT, kCompute, kReadWrite);
    pass(2, {in.made, in.depth, in.motion, in.before, in.now, push.then ? chain.depth_then.view : chain.nothing.view, chain.middles.view,
             chain.outlines[0].view, chain.outlines[1].view}, 1u | 1u << 6 | 1u << 7 | 1u << 8, in.width, in.height);
    barrier(cmd, kCompute, VK_ACCESS_2_SHADER_WRITE_BIT, kCompute | VK_PIPELINE_STAGE_2_TRANSFER_BIT,
            kReadWrite | VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT);
}

} // namespace

bool selected() {
    static const int forced = [] {
        const char* e = getenv("RX_VK_LOSSLESS_FG");
        return e && *e ? (atoi(e) != 0 ? 1 : 0) : -1;
    }();
#ifdef __PROSPERO__
    const bool on = forced >= 0 ? forced == 1 : opts.framegen_by == 1;
#else
    const bool on = forced == 1;   // (a PC's row has another maker at 1)
#endif
    if (on) start_loading();
    return on;
}

const char* problem() {
    switch ((Load)load_state.load(std::memory_order_acquire)) {
    case Load::NoFile: return "No Lossless.dll found: copy yours from Lossless Scaling into the title's lossless folder and start again.";
    case Load::BadFile: return "This Lossless.dll has not the shaders it needs (another version of Lossless Scaling).";
    case Load::NoDriver: return "Its shaders could not be made here: the log says why.";
    default: return nullptr;
    }
}

void idle() {
    if (chain.width) {
        logf("vk: lossless: another maker chosen: its images let go (%llu frames made, %llu of them in fast turns, %llu held)",
             (unsigned long long)chain.made, (unsigned long long)chain.swung, (unsigned long long)chain.held);
        drop_chain();
    }
}

Result generate(VkCommandBuffer cmd, const Inputs& in) {
    if (load_state.load(std::memory_order_acquire) != (int)Load::Ready) return Result::Unavailable;
    if (!in.before || !in.now || !in.made || !in.width || !in.height) return Result::Unavailable;
    if (!ready_at(in.width, in.height, in.allow_alloc)) return Result::Unavailable;
    const uint64_t align = std::max<uint64_t>(dev.props.limits.minUniformBufferOffsetAlignment, 64);
    const uint64_t stride = (sizeof(Constants) + align - 1) / align * align;
    const UniformUpload up = uniform_upload(stride * (uint64_t)Blk::Count);
    if (!up.binding) return Result::Unavailable;   // (the history then starts again: the next frame's number is not the next)
    VkDescriptorBufferInfo blocks[(int)Blk::Count];
    for (int i = 0; i < (int)Blk::Count; i++) {
        Constants c;
        c.inverse_scale = 1.0f / chain.scale;
        c.time = (Blk)i == Blk::Plain ? 0.0f : 0.5f;
        c.first = (Blk)i == Blk::MiddleFirst, c.first_fine = (Blk)i == Blk::MiddleFirstFine;
        std::memcpy(up.mapped + stride * i, &c, sizeof c);
        blocks[i] = {up.binding.buffer, up.binding.offset + stride * i, sizeof c};
    }
    flush_mapped_range(up.memory, up.binding.offset, up.binding.size);

    if (in.reset || in.sequence != chain.sequence + 1) chain.known = 0;
    chain.sequence = in.sequence;
    chain.frame++;
    chain.known = std::min(chain.known + 1, kAges);
    first_use(cmd);
    barrier(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, kCompute, kReadWrite);
    {
        GprofSpan span(cmd, "lossless features");
        record(cmd, in, true, blocks);
    }
    const bool make = chain.known >= 2;
    bool guided = false;
    // (LSG5: not without the frame before's depth, what is uncovered would have to be guessed)
    const bool swings = make && lsg5() && guide_mode() && swing_made && in.hud_apart && in.depth && in.motion && in.render_width && in.render_height &&
                        chain.depth_then.image && chain.depth_of + 1 == in.sequence && swing_of(in) > kSwing;
    if (swings) {
        swing(cmd, in);
        chain.swung++;
    } else if (make) {
        {
            GprofSpan span(cmd, "lossless motion and frame");
            record(cmd, in, false, blocks);
        }
        guided = guide(cmd, in);
    }
    keep_depth(cmd, in);
    descriptors_disturbed();
    make ? chain.made++ : chain.held++;
    if (swings && chain.swung == 1)
        logf("vk: lossless: the camera swings round (%.2f of the picture between two frames): such frames are made by the game's own motion alone (LSG5)",
             swing_of(in));
    if (make && chain.made == 1)
        logf("vk: lossless: makes the frame between each two of the game's (%ux%u, %s)", in.width, in.height,
             guided ? "the still world and the figures held to the game's own motion (LSG3, LSG4)" : "from the pictures alone");
    return make ? Result::Made : Result::Held;
}

} // namespace mkwvk::lossless
