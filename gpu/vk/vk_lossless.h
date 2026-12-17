// (2026-12-16, LSG1) Lossless Scaling's frame generation as a second maker of the 2x made frame, beside AMD FSR 3.1's
// (vk_fsr3fi.h). Asked for by the menu's "Frame generation by" row on the console, or RX_VK_LOSSLESS_FG=1.
//
// Nothing of Lossless Scaling is in this project: its compute shaders are read at run time out of the player's own
// Lossless.dll (RX_VK_LOSSLESS_DLL, else lossless/Lossless.dll in the title's folder). Without it FSR 3.1 makes the frames.
//
// It is only the maker that changes. vk_framegen.cpp's fsr3fi_frame keeps all it does around one: the menus held, the cuts
// told by the camera's matrix, the pictures without their HUD as the two inputs, the fades' fit, the HUD's tracking and its
// composite. Link, Navi, shadows and effects are Lossless Scaling's as it makes them; while the camera turns fast, the still
// world behind them, which it bends then, is held to the game's own camera (fg_guide.comp).
// In the few frames of a 180 degree turn, too fast for any picture to be followed, the game's motion alone makes it (fg_swing.comp).
//
// Credit: which shader reads and writes what (the table in vk_lossless.cpp) was worked out by lsfg-vk (PancakeTAS) and came
// here by the Eden emulator and PS5SX2, whose ported files an earlier version of this project carried. This code is written
// anew for this renderer; that knowledge is theirs. GPL-3.0-or-later.
#pragma once

#include <cstdint>

#include "vk_internal.h"

namespace mkwvk::lossless {

struct Inputs {
    VkImageView before = VK_NULL_HANDLE, now = VK_NULL_HANDLE;   // the game's last two frames, GENERAL, RGBA8
    VkImageView made = VK_NULL_HANDLE;                           // where the frame between them goes, GENERAL, storage
    uint32_t width = 0, height = 0;
    VkImageView depth = VK_NULL_HANDLE, motion = VK_NULL_HANDLE; // the scene's (vk_fsr3_inputs.h), for the guide
    uint32_t render_width = 0, render_height = 0;
    const float* reproject = nullptr;   // the camera's: the new frame's clip space to the frame before's (row major); null: no guide
    float clip_jitter[2]{};             // the new frame's jitter in clip space
    bool hud_apart = false;      // the two frames are without their HUD (LSG5 moves all of the picture with the world)
    bool reset = false;          // the frame before is another scene's
    uint64_t sequence = 0;       // the present's number: a gap starts the history again
    bool allow_alloc = true;     // room for its images now (about 30 MB at 1080p)
};

enum class Result {
    Unavailable,   // no DLL, not loaded yet, no room: another maker's turn
    Held,          // ready, but nothing to make a frame from yet (the first frame after a reset): show the frame before
    Made,
};

/// Whether it is the one asked for. The first time it is, its shaders start loading on a worker
bool selected();
Result generate(VkCommandBuffer cmd, const Inputs& in);
/// Lets its images go once another maker is asked for (each present)
void idle();
/// For the menu: why it does not make the frames, or null when it can
const char* problem();

} // namespace mkwvk::lossless
