// SPDX-License-Identifier: GPL-2.0-or-later
// (2026-12-28, F4L1) AMD FSR 4.1.2 Lite's passes. vk_fsr4_lite.h says what this is and where it comes from.
#include "vk_fsr4_lite.h"

#if defined(__PROSPERO__) || defined(FSR4_LITE_CHECK)   // (the console's; FSR4_LITE_CHECK: its check on a PC)

#include <algorithm>
#include <cstdio>
#include <cstring>

#ifdef __PROSPERO__
#include "vk_work.h"   // (last: the commands below count as work and go through the recorder)
#endif

namespace fsr4lite {

namespace {

constexpr uint32_t kSizes[3][2] = {{1920, 1080}, {2560, 1440}, {3840, 2160}};   // (lite_sets.bin's sets, in its order: checked when it is read)

/// The frame, in order. lx, ly: a layer runs a thread for each cell of the output >> lx by the output >> ly, a clear goes round the border of a
/// layer of the output >> lx. lanes: the wave size asked for. The heavy ones 64: twice the lanes in flight for the same registers, and half the
/// instructions to fetch for programs larger than the GPU's instruction cache
enum Kind : uint8_t { EXPOSURE, FIRST, LAYER, CLEAR, LAST };
struct PassDef {
    const char* name;
    Kind kind;
    uint8_t lx, ly, lanes;
    bool wait;   // (a barrier before it: what it reads is written by a pass before)
};
constexpr PassDef kPassDefs[Programs::kPasses] = {
    {"spd", EXPOSURE, 0, 0, 32, false},          // (the picture's exposure)
    {"prepass_portable", FIRST, 0, 0, 32, true}, // (the frame before brought here along the motion, this one scaled up: the network's input)
    {"pass0_post", CLEAR, 1, 1, 0, false},
    {"pass1", LAYER, 0, 2, 64, true},            // (64x2 threads, each a 2x2 block's cell)
    {"pass1_post", CLEAR, 1, 1, 0, false},
    {"pass1_post_b", CLEAR, 2, 2, 0, false},
    {"pass2", LAYER, 2, 2, 64, true},
    {"pass2_post", CLEAR, 2, 2, 0, false},
    {"pass3", LAYER, 2, 2, 64, true},
    {"pass3_post", CLEAR, 1, 1, 0, false},
    {"postpass", LAST, 0, 0, 64, true},          // (the picture, and what the next frame starts from)
};

/// What a binding is, by the name AMD's programs give it
enum What : int {
    SAMPLER, COLOR, MOTION, DEPTH, HISTORY, REPROJECTED, RECURRENT, EXPOSURE_IMAGE, SPD_COUNT, SPD_MIP, OUTPUT, LAYERS, WEIGHTS, CONSTANTS,
    SPD_CONSTANTS, LAYER_SIZES, UNKNOWN
};
int what_is(const std::string& n) {
    static constexpr struct { const char* name; What what; } t[] = {
        {"r_input_color", COLOR}, {"r_velocity", MOTION}, {"r_depth", DEPTH}, {"r_history_color", HISTORY}, {"rw_history_color", HISTORY},
        {"r_reprojected_color", REPROJECTED}, {"rw_reprojected_color", REPROJECTED}, {"r_recurrent_0", RECURRENT}, {"rw_recurrent_0", RECURRENT},
        {"r_auto_exposure_texture", EXPOSURE_IMAGE}, {"rw_auto_exposure_texture", EXPOSURE_IMAGE}, {"rw_spd_global_atomic", SPD_COUNT},
        {"rw_autoexp_mip_5", SPD_MIP}, {"rw_mlsr_output_color", OUTPUT}, {"ScratchBuffer", LAYERS}, {"InitializerBuffer", WEIGHTS},
        {"MLSR_Optimized_Constants", CONSTANTS}, {"AutoExposureSPDConstants", SPD_CONSTANTS}, {"CsTensorSizes", LAYER_SIZES},
    };
    for (const auto& e : t)
        if (n == e.name) return e.what;
    return UNKNOWN;
}

uint32_t up(uint32_t a, uint32_t b) { return (a + b - 1) / b; }

/// The bytes of the layers' buffer: three layers of 16 channels at half the output's size, a cell of border around each (make_sets.py size_words)
VkDeviceSize layer_bytes(int set) {
    return VkDeviceSize(kSizes[set][0] / 2 + 2) * 16 * (kSizes[set][1] / 2 + 2) * 3;
}

/// The program's entry point's workgroup and bindings, from its SPIR-V
bool look_through(const uint32_t* w, size_t n, Programs::Pass& p) {
    if (n < 5 || w[0] != 0x07230203u) return false;
    const uint32_t bound = w[3];
    if (bound > 1u << 20) return false;
    struct Id { uint32_t op = 0, a = 0, b = 0, c = 0; int binding = -1; std::string name; };
    std::vector<Id> ids(bound);
    std::vector<uint32_t> vars;
    for (size_t i = 5; i < n;) {
        const uint32_t count = w[i] >> 16, op = w[i] & 0xffffu;
        const uint32_t* o = w + i;
        if (!count || i + count > n) return false;
        const auto id = [&](uint32_t k) -> Id& { return ids[k < count && o[k] < bound ? o[k] : 0]; };
        switch (op) {
        case 5: {   // OpName
            std::string s((const char*)(o + 2), (count - 2) * 4);
            s.resize(strnlen(s.c_str(), s.size()));
            if (s.size() > 2 && s.compare(s.size() - 2, 2, "_1") == 0) s.resize(s.size() - 2);
            id(1).name = std::move(s);
            break;
        }
        case 16: if (count >= 6 && o[2] == 17) p.local[0] = o[3], p.local[1] = o[4]; break;              // OpExecutionMode LocalSize
        case 25: { Id& t = id(1); t.op = op, t.b = o[3], t.c = o[7]; break; }                              // OpTypeImage: its dimension, how it is used
        case 26: case 30: id(1).op = op; break;                                                            // OpTypeSampler, OpTypeStruct
        case 32: { Id& t = id(1); t.op = op, t.a = o[2], t.b = o[3]; break; }                              // OpTypePointer: its storage class, what it points to
        case 59: { Id& v = id(2); v.op = op, v.a = o[3], v.b = o[1]; vars.push_back(o[2]); break; }        // OpVariable: its storage class, its type
        case 71: if (count >= 4 && o[2] == 33) id(1).binding = (int)o[3]; break;                           // OpDecorate Binding
        default: break;
        }
        i += count;
    }
    for (const uint32_t v : vars) {
        const Id& var = ids[v < bound ? v : 0];
        if (var.binding < 0) continue;
        const Id& ptr = ids[var.b < bound ? var.b : 0];
        const Id& t = ids[ptr.b < bound ? ptr.b : 0];
        Programs::Binding b;
        b.binding = (uint32_t)var.binding;
        if (var.a == 2) b.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        else if (var.a == 12) b.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        else if (t.op == 26) b.type = VK_DESCRIPTOR_TYPE_SAMPLER;
        else if (t.op == 25) b.type = t.c == 2 ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        else return false;
        b.what = b.type == VK_DESCRIPTOR_TYPE_SAMPLER ? (int)SAMPLER : what_is(var.name);
        if (b.what == UNKNOWN) return false;
        bool seen = false;   // (one buffer can be declared twice, by word and by four)
        for (const Programs::Binding& x : p.bindings) seen |= x.binding == b.binding;
        if (!seen) p.bindings.push_back(b);
    }
    return !p.bindings.empty();
}

void barrier(VkCommandBuffer cmd, VkPipelineStageFlags2 src, VkAccessFlags2 wrote, VkPipelineStageFlags2 dst, VkAccessFlags2 next) {
    VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    b.srcStageMask = src, b.srcAccessMask = wrote, b.dstStageMask = dst, b.dstAccessMask = next;
    VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    d.memoryBarrierCount = 1, d.pMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cmd, &d);
}
constexpr VkPipelineStageFlags2 kCompute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, kCopy = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
constexpr VkAccessFlags2 kRead = VK_ACCESS_2_SHADER_READ_BIT, kWrite = VK_ACCESS_2_SHADER_WRITE_BIT;

} // namespace

int set_for(uint32_t out_w, uint32_t out_h) {
    if (!out_w || !out_h) return -1;
    for (int k = 0; k < 3; k++)
        if (out_w <= kSizes[k][0] && out_h <= kSizes[k][1]) return k;
    return -1;
}

uint64_t bytes_for(uint32_t out_w, uint32_t out_h) {
    const int k = set_for(out_w, out_h);
    return k < 0 ? 0 : layer_bytes(k) + uint64_t(out_w) * out_h * (8 + 8 + 4) + (1u << 20);   // (history, reprojected, recurrent)
}

// ---- the pipelines ----

std::shared_ptr<Programs> Programs::make(const Host& host, int set, const uint8_t* pack, size_t size, std::string& why) {
    const auto word = [&](size_t at) { uint32_t v = 0; if (at + 4 <= size) memcpy(&v, pack + at, 4); return v; };
    const uint32_t files = word(8);
    if (set < 0 || set > 2 || size < 24 || memcmp(pack, "F4LT", 4) != 0 || word(4) != 3 || files > 64) return why = "its file is not right", nullptr;
    for (int k = 0; k < 3; k++)
        if (word(12 + 4 * k) != (kSizes[k][0] | kSizes[k][1] << 16)) return why = "its file has other sizes", nullptr;
    const auto find = [&](const char* name, const uint8_t*& at, size_t& n) {
        for (uint32_t f = 0; f < files; f++) {
            const size_t e = 24 + 32 * size_t(f);
            if (e + 32 > size || strncmp((const char*)pack + e, name, 20) != 0 || (word(e + 20) != 0xffff && word(e + 20) != (uint32_t)set)) continue;
            n = word(e + 28), at = pack + word(e + 24);
            return word(e + 24) <= size && n <= size - word(e + 24);
        }
        return false;
    };
    std::shared_ptr<Programs> p(new Programs);
    p->host_ = host, p->set_ = set;
    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.magFilter = si.minFilter = VK_FILTER_LINEAR;
    si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    si.maxLod = VK_LOD_CLAMP_NONE;
    if (vkCreateSampler(host.device, &si, nullptr, &p->linear_) != VK_SUCCESS) return why = "its sampler was not made", nullptr;
    const uint8_t* at = nullptr;
    size_t n = 0;
    if (!find("weights", at, n)) return why = "its weights are not in its file", nullptr;
    p->weights.assign(at, at + n);
    for (int i = 0; i < kPasses; i++)
        if (!find(kPassDefs[i].name, at, n) || !p->load(i, at, n, why)) return why = std::string(kPassDefs[i].name) + ": " + (why.empty() ? "not in its file" : why), nullptr;
    return p;
}

bool Programs::load(int index, const uint8_t* code, size_t size, std::string& why) {
    Pass& p = pass[index];
    std::vector<uint32_t> words(size / 4);
    memcpy(words.data(), code, words.size() * 4);
    if (!look_through(words.data(), words.size(), p)) return why = "not a program this knows", false;
    std::vector<VkDescriptorSetLayoutBinding> b;
    for (const Binding& x : p.bindings) b.push_back({x.binding, x.type, 1, VK_SHADER_STAGE_COMPUTE_BIT, x.what == SAMPLER ? &linear_ : nullptr});
    VkDescriptorSetLayoutCreateInfo si{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    si.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR;
    si.bindingCount = (uint32_t)b.size(), si.pBindings = b.data();
    VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    li.setLayoutCount = 1, li.pSetLayouts = &p.set_layout;
    VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    mi.codeSize = words.size() * 4, mi.pCode = words.data();
    VkShaderModule module = VK_NULL_HANDLE;
    if (vkCreateDescriptorSetLayout(host_.device, &si, nullptr, &p.set_layout) != VK_SUCCESS ||
        vkCreatePipelineLayout(host_.device, &li, nullptr, &p.layout) != VK_SUCCESS ||
        vkCreateShaderModule(host_.device, &mi, nullptr, &module) != VK_SUCCESS)
        return why = "no layout or module", false;
    VkPipelineShaderStageRequiredSubgroupSizeCreateInfo lanes{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_REQUIRED_SUBGROUP_SIZE_CREATE_INFO};
    lanes.requiredSubgroupSize = kPassDefs[index].lanes;
    VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    ci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    if (host_.wave_sizes && lanes.requiredSubgroupSize) ci.stage.pNext = &lanes;
    ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT, ci.stage.module = module, ci.stage.pName = "main";
    ci.layout = p.layout;
    const VkResult r = host_.make_pipeline(&ci, &p.pipeline);
    vkDestroyShaderModule(host_.device, module, nullptr);
    if (r == VK_SUCCESS && p.pipeline) return true;
    char s[48];
    snprintf(s, sizeof s, "the driver did not make it (%d)", (int)r);
    return why = s, p.pipeline = VK_NULL_HANDLE, false;
}

Programs::~Programs() {
    for (Pass& p : pass) {
        if (p.pipeline) vkDestroyPipeline(host_.device, p.pipeline, nullptr);
        if (p.layout) vkDestroyPipelineLayout(host_.device, p.layout, nullptr);
        if (p.set_layout) vkDestroyDescriptorSetLayout(host_.device, p.set_layout, nullptr);
    }
    if (linear_) vkDestroySampler(host_.device, linear_, nullptr);
}

// ---- the images and the frames ----

bool Upscaler::image(Img& i, VkFormat format, uint32_t w, uint32_t h, uint32_t texel) {
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType = VK_IMAGE_TYPE_2D, ci.format = format, ci.extent = {w, h, 1}, ci.mipLevels = ci.arrayLayers = 1;
    ci.samples = VK_SAMPLE_COUNT_1_BIT, ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (!host_.make_image(ci, i.image, i.memory)) return i = {}, false;
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = i.image, vi.viewType = VK_IMAGE_VIEW_TYPE_2D, vi.format = format;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(host_.device, &vi, nullptr, &i.view) != VK_SUCCESS) return i.view = VK_NULL_HANDLE, false;
    bytes_ += uint64_t(w) * h * texel;
    return true;
}

bool Upscaler::buffer(Buf& b, VkDeviceSize size, VkBufferUsageFlags usage) {
    if (!host_.make_buffer(size, usage, b.buffer, b.memory)) return b = {}, false;
    b.size = size, bytes_ += size;
    return true;
}

Upscaler::Upscaler(const Host& host, std::shared_ptr<Programs> programs, uint32_t out_w, uint32_t out_h)
    : host_(host), programs_(std::move(programs)), ow_(out_w), oh_(out_h) {
    if (!programs_ || set_for(out_w, out_h) != programs_->set()) return;
    constexpr VkBufferUsageFlags use = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    ok_ = buffer(layers_, layer_bytes(programs_->set()), use) && buffer(weights_, programs_->weights.size(), use) &&
          image(history_, VK_FORMAT_R16G16B16A16_SFLOAT, ow_, oh_, 8) && image(reprojected_, VK_FORMAT_R16G16B16A16_SFLOAT, ow_, oh_, 8) &&
          image(recurrent_, VK_FORMAT_R8G8B8A8_UNORM, ow_, oh_, 4) && image(exposure_, VK_FORMAT_R32_SFLOAT, 2, 1, 4) &&
          image(spd_count_, VK_FORMAT_R32_UINT, 1, 1, 4) && image(spd_mip_, VK_FORMAT_R32_SFLOAT, up(ow_, 16), up(oh_, 16), 4);
}

Upscaler::~Upscaler() {
    for (Img* i : {&recurrent_, &history_, &reprojected_, &exposure_, &spd_count_, &spd_mip_}) {
        if (i->view) vkDestroyImageView(host_.device, i->view, nullptr);
        if (i->image) host_.free_image(i->image, i->memory);
    }
    for (Buf* b : {&layers_, &weights_})
        if (b->buffer) host_.free_buffer(b->buffer, b->memory);
}

bool Upscaler::record(VkCommandBuffer cmd, const Frame& f, void (*between)(VkCommandBuffer, const char*, void*), void* user) {
    const uint32_t rw = f.render_w, rh = f.render_h;
    if (!ok_ || !rw || !rh || rw > ow_ || rh > oh_ || f.output.width != ow_ || f.output.height != oh_) return false;
    const uint32_t aw = (ow_ + 7) & ~7u, ah = (oh_ + 7) & ~7u;   // (the layers are sized by the output's in whole blocks of 8)
    const uint32_t mw = kSizes[programs_->set()][0], mh = kSizes[programs_->set()][1];

    struct Constants {
        float inv_size[2], scale[2], inv_scale[2], jitter[2], motion_scale[2], history_size[2], history_size2[2], motion_jitter[2];
        uint32_t width, height, reset, render_w, render_h;
        float exposure, exposure_before;
        uint32_t sharpen;
        float sharpness, pad;
    };
    struct Spd { uint32_t mips, groups, offset[2]; float inv_size[2], exposure, pad; };
    struct alignas(256) All { Constants c; alignas(256) Spd spd; alignas(256) uint32_t layers[17][4]; };
    All k{};
    k.c.inv_size[0] = 1.0f / (float)ow_, k.c.inv_size[1] = 1.0f / (float)oh_;
    k.c.scale[0] = (float)ow_ / (float)rw, k.c.scale[1] = (float)oh_ / (float)rh;
    k.c.inv_scale[0] = 1.0f / k.c.scale[0], k.c.inv_scale[1] = 1.0f / k.c.scale[1];   // (AMD's way round: rw / ow differs in the last bit)
    k.c.jitter[0] = f.jitter[0], k.c.jitter[1] = f.jitter[1];
    k.c.motion_scale[0] = 1.0f / (float)rw, k.c.motion_scale[1] = 1.0f / (float)rh;
    k.c.history_size[0] = k.c.history_size2[0] = (float)ow_, k.c.history_size[1] = k.c.history_size2[1] = (float)oh_;
    k.c.width = ow_, k.c.height = oh_, k.c.render_w = rw, k.c.render_h = rh;
    k.c.reset = f.reset || first_ ? 1u : 0u;
    k.c.exposure = 1.0f, k.c.exposure_before = first_ ? 0.0f : 1.0f;
    for (uint32_t m = std::max(rw, rh); m > 1 && k.spd.mips < 12; m >>= 1) k.spd.mips++;
    k.spd.groups = up(rw, 64) * up(rh, 64);
    k.spd.inv_size[0] = 1.0f / (float)rw, k.spd.inv_size[1] = 1.0f / (float)rh, k.spd.exposure = 1.0f;
    static constexpr uint8_t kLayerShift[9] = {1, 0, 1, 2, 2, 1, 0, 0, 0};
    for (int i = 0; i < 9; i++) k.layers[i][0] = aw >> kLayerShift[i], k.layers[i][1] = ah >> kLayerShift[i];
    VkDescriptorBufferInfo constants{}, weights{};
    if (!host_.upload(&k, sizeof k, constants)) return false;
    if (first_ && !host_.upload(programs_->weights.data(), programs_->weights.size(), weights)) return false;

    if (first_) {   // (their first layout, all zero, and the weights)
        Img* const all[] = {&recurrent_, &history_, &reprojected_, &exposure_, &spd_count_, &spd_mip_};
        const VkImageSubresourceRange whole{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VkImageMemoryBarrier2 b[6];
        for (int i = 0; i < 6; i++) {
            b[i] = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
            b[i].srcStageMask = VK_PIPELINE_STAGE_2_NONE, b[i].dstStageMask = kCopy, b[i].dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            b[i].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, b[i].newLayout = VK_IMAGE_LAYOUT_GENERAL;
            b[i].srcQueueFamilyIndex = b[i].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            b[i].image = all[i]->image, b[i].subresourceRange = whole;
        }
        VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        d.imageMemoryBarrierCount = 6, d.pImageMemoryBarriers = b;
        vkCmdPipelineBarrier2(cmd, &d);
        const VkClearColorValue zero{};
        for (const Img* i : all) vkCmdClearColorImage(cmd, i->image, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &whole);
        vkCmdFillBuffer(cmd, layers_.buffer, 0, VK_WHOLE_SIZE, 0);
        const VkBufferCopy copy{weights.offset, 0, programs_->weights.size()};
        vkCmdCopyBuffer(cmd, weights.buffer, weights_.buffer, 1, &copy);
        barrier(cmd, kCopy, VK_ACCESS_2_TRANSFER_WRITE_BIT, kCompute, kRead | kWrite);
        first_ = false;
    }

    // (a layer's threads come in whole groups, 256 of the output's pixels wide at most: past the layer's right edge they write its border's cells,
    // unless the width is a multiple of that or the set's largest, which its programs stop at. Then the clears of that border cannot run beside it)
    const bool beside = aw % 256 == 0 || aw == mw;
    for (int i = 0; i < Programs::kPasses; i++) {
        const PassDef& def = kPassDefs[i];
        const Programs::Pass& p = programs_->pass[i];
        if (i && (def.wait || !beside)) barrier(cmd, kCompute, kWrite, kCompute, kRead | kWrite);
        if (between && (def.kind != CLEAR)) between(cmd, def.name, user);
        VkWriteDescriptorSet w[24];
        VkDescriptorImageInfo images[24];
        VkDescriptorBufferInfo buffers[24];
        uint32_t n = 0;
        for (const Programs::Binding& b : p.bindings) {
            if (b.what == SAMPLER || n == 24) continue;   // (the sampler is the layout's own)
            w[n] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            w[n].dstBinding = b.binding, w[n].descriptorCount = 1, w[n].descriptorType = b.type;
            const auto view = [&](VkImageView v) { images[n] = {VK_NULL_HANDLE, v, VK_IMAGE_LAYOUT_GENERAL}, w[n].pImageInfo = &images[n]; };
            const auto range = [&](VkBuffer buf, VkDeviceSize at, VkDeviceSize size) { buffers[n] = {buf, at, size}, w[n].pBufferInfo = &buffers[n]; };
            switch (b.what) {
            case COLOR: view(f.color.view); break;
            case MOTION: view(f.motion.view); break;
            case DEPTH: view(f.depth.view); break;
            case HISTORY: view(history_.view); break;
            case REPROJECTED: view(reprojected_.view); break;
            case RECURRENT: view(recurrent_.view); break;
            case EXPOSURE_IMAGE: view(exposure_.view); break;
            case SPD_COUNT: view(spd_count_.view); break;
            case SPD_MIP: view(spd_mip_.view); break;
            case OUTPUT: view(f.output.view); break;
            case LAYERS: range(layers_.buffer, 0, layers_.size); break;
            case WEIGHTS: range(weights_.buffer, 0, weights_.size); break;
            case CONSTANTS: range(constants.buffer, constants.offset + offsetof(All, c), sizeof(Constants)); break;
            case SPD_CONSTANTS: range(constants.buffer, constants.offset + offsetof(All, spd), sizeof(Spd)); break;
            case LAYER_SIZES: range(constants.buffer, constants.offset + offsetof(All, layers), sizeof k.layers); break;
            }
            n++;
        }
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, p.pipeline);
        vkCmdPushDescriptorSetKHR(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, p.layout, 0, n, w);
        uint32_t gx = 1, gy = 1;
        switch (def.kind) {
        case EXPOSURE: gx = up(rw, 64), gy = up(rh, 64); break;
        case FIRST: gx = up(aw, 16), gy = up(ah, 16); break;
        case LAST: gx = up(aw, 32), gy = up(ah, 32); break;
        case LAYER: gx = up(aw >> def.lx, p.local[0]), gy = up(ah >> def.ly, p.local[1]); break;
        case CLEAR: {   // (a thread a cell: the top row, the left column, up to five columns at the right and a row at the bottom, as far as the set has them)
            const uint32_t lw = aw >> def.lx, lh = ah >> def.lx;
            const uint32_t right = std::min((mw >> def.lx) + 1 - lw, 5u), bottom = std::min((mh >> def.lx) + 1 - lh, 1u);
            gx = up((lw + 1 + right) + lh + lh * right + (lw + 1 + right) * bottom, p.local[0]);
            break;
        }
        }
        vkCmdDispatch(cmd, gx, gy, 1);
    }
    return true;
}

} // namespace fsr4lite

#endif
