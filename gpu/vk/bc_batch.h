// Where the levels of an ASTC texture go in the scratch image they are decoded into and re-encoded from (vk_texture.cpp, TP7): as many at once as it holds,
// side by side, so that a texture takes one or two rounds of decode, encode and copy and not one a level. Rules only, no Vulkan: _tools/tests runs them.
#pragma once
#include <algorithm>
#include <cstdint>

namespace bc_batch {

/// A level's place: whole ASTC blocks (the decoder writes them whole) and whole 4x4 blocks, on a grid of 8; at most the scratch's side, where the decoder
/// leaves out what reaches past it (only at x or y 0, so no other level is there)
inline uint32_t side(uint32_t texels, uint32_t blocks, uint32_t block, uint32_t scratch) {
    return std::min((std::max(blocks * block, (texels + 3) & ~3u) + 7) & ~7u, scratch);
}

/// Rows of levels from the top: each beside the last, or on a new row below the row's highest
struct Shelf {
    uint32_t scratch;
    uint32_t x = 0, y = 0, row = 0;   // (the next place, and the height of the row it is on)
    /// false: no room (nothing changed); true: its place in at_x, at_y
    bool take(uint32_t w, uint32_t h, uint32_t* at_x, uint32_t* at_y) {
        uint32_t nx = x, ny = y, nrow = row;
        if (nx + w > scratch) nx = 0, ny += nrow, nrow = 0;
        if (nx + w > scratch || ny + h > scratch) return false;
        *at_x = nx, *at_y = ny;
        x = nx + w, y = ny, row = std::max(nrow, h);
        return true;
    }
    void clear() { x = y = row = 0; }
};

} // namespace bc_batch
