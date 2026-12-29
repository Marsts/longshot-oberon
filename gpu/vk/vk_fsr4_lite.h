// SPDX-License-Identifier: GPL-2.0-or-later
// (2026-12-28, F4L1) AMD FSR 4.1.2 Lite as Vulkan compute passes, for a GPU without a dot product instruction (the base PS5's). Plain Vulkan:
// the renderer (vk_fsr4_ps5.cpp) gives it images, buffers and pipelines through Host, and a check on a PC runs the same file on a software driver.
//
// After bbport's fsr411.cpp (github.com/deadinside28/bloodborne_pc) as beamng-fsr4-linux carries it (github.com/Mob1K7105/beamng-fsr4-linux,
// fsr411/), both GPL-2.0-or-later: how AMD's library runs the passes on D3D12, worked out by them (the constants, the group counts, the tensor
// sizes). Written again here: the programs come from one packed file (third_party/fsr4_lite/make_sets.py), which has them made over for this GPU,
// with the same numbers out; a clear of a layer's border that ran as a layer pass there (pass1_post_b) runs whole, so the 2 MB (8 MB at 4K) fill
// that stood in for it each frame is gone; and a layer and the clears of its border run side by side where they cannot meet (6 barriers a frame
// in place of 12).
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <vulkan/vulkan.h>

namespace fsr4lite {

/// What the renderer around it does for it
struct Host {
    VkDevice device = VK_NULL_HANDLE;
    bool wave_sizes = false;   // (a compute stage may ask for 32 or 64 lanes)
    /// An image, and a buffer (not mapped), with the memory's handle to free them by; false when there is no room
    bool (*make_image)(const VkImageCreateInfo& ci, VkImage& image, void*& memory) = nullptr;
    void (*free_image)(VkImage image, void* memory) = nullptr;
    bool (*make_buffer)(VkDeviceSize size, VkBufferUsageFlags usage, VkBuffer& buffer, void*& memory) = nullptr;
    void (*free_buffer)(VkBuffer buffer, void* memory) = nullptr;
    /// `size` bytes for this frame's work, copied from data: a uniform buffer's range, or a copy's source; false when there is no room
    bool (*upload)(const void* data, VkDeviceSize size, VkDescriptorBufferInfo& at) = nullptr;
    VkResult (*make_pipeline)(const VkComputePipelineCreateInfo* ci, VkPipeline* pipeline) = nullptr;
};

/// The set of programs an output size takes (the smallest of 1920x1080, 2560x1440 and 3840x2160 that holds it), -1 with none that does
int set_for(uint32_t out_w, uint32_t out_h);
/// What an Upscaler for this output allocates, about: asked before it is made
uint64_t bytes_for(uint32_t out_w, uint32_t out_h);

struct Image {
    VkImageView view = VK_NULL_HANDLE;
    uint32_t width = 0, height = 0;
};
/// One frame: color RGBA16F, linear; depth R32F (nearest is 1); motion RG16F, render pixels towards the frame before, without the jitter;
/// output RGBA16F, linear, written whole. All in GENERAL, and written before with a barrier to compute reads after them
struct Frame {
    Image color, depth, motion, output;
    uint32_t render_w = 0, render_h = 0;   // (at the inputs' top left)
    float jitter[2]{};                     // (the scene's offset this frame, render pixels, x right and y down)
    bool reset = false;                    // (no history)
};

/// A set's pipelines. Made whole or not at all: some seconds of compiling where the driver's cache does not have them, so on a worker
class Programs {
public:
    /// pack: lite_sets.bin unpacked. null with why set when the pack is not right or a pipeline was not made
    static std::shared_ptr<Programs> make(const Host& host, int set, const uint8_t* pack, size_t size, std::string& why);
    ~Programs();
    int set() const { return set_; }

    struct Binding { uint32_t binding = 0; VkDescriptorType type{}; int what = 0; };
    struct Pass {
        VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
        VkPipelineLayout layout = VK_NULL_HANDLE;
        VkPipeline pipeline = VK_NULL_HANDLE;
        uint32_t local[2]{1, 1};
        std::vector<Binding> bindings;
    };
    static constexpr int kPasses = 11;
    Pass pass[kPasses];
    std::vector<uint8_t> weights;

private:
    Programs() = default;
    Host host_;
    int set_ = -1;
    VkSampler linear_ = VK_NULL_HANDLE;
    bool load(int index, const uint8_t* code, size_t size, std::string& why);
};

/// The images and buffers for one output size, and the frames through them
class Upscaler {
public:
    Upscaler(const Host& host, std::shared_ptr<Programs> programs, uint32_t out_w, uint32_t out_h);
    ~Upscaler();   // (at once: the caller keeps it until the GPU is done with it)
    bool ok() const { return ok_; }
    uint32_t out_w() const { return ow_; }
    uint32_t out_h() const { return oh_; }
    uint64_t bytes() const { return bytes_; }
    /// Records the frame's passes; false (nothing usable recorded) when there was no room for its constants. between: called before each
    /// group of passes with its name, for a timer; or null
    bool record(VkCommandBuffer cmd, const Frame& f, void (*between)(VkCommandBuffer cmd, const char* next, void* user) = nullptr, void* user = nullptr);

private:
    struct Img { VkImage image = VK_NULL_HANDLE; VkImageView view = VK_NULL_HANDLE; void* memory = nullptr; };
    struct Buf { VkBuffer buffer = VK_NULL_HANDLE; void* memory = nullptr; VkDeviceSize size = 0; };
    bool image(Img& i, VkFormat format, uint32_t w, uint32_t h, uint32_t texel);
    bool buffer(Buf& b, VkDeviceSize size, VkBufferUsageFlags usage);
    Host host_;
    std::shared_ptr<Programs> programs_;
    uint32_t ow_ = 0, oh_ = 0;
    uint64_t bytes_ = 0;
    bool ok_ = false, first_ = true;
    Img recurrent_, history_, reprojected_, exposure_, spd_count_, spd_mip_;
    Buf layers_, weights_;
};

} // namespace fsr4lite
