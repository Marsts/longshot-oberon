/* The Insert menu's Shadow resolution: the sun's cascades at the game's own larger sizes. nx2/oot_shadow.py calls this
   after the game has chosen this frame's cascade size and rounded it to a multiple of 8, before it stores the size.

   The sizes are the game's: at the quality level it runs at its table holds 1600, the size it uses, and 2200, the
   largest of that level's entries; 3072 is its highest level's. Only the sun's shadow object is changed. The size is raised, never lowered, so a
   frame where the game asks for more keeps the game's. Nothing is written to the game's memory: Game's gives the
   game's size again from the next frame. */
#include "hos.h"
#include "../gpu/vk/vk_api.h"

int rx_option(int id, int otherwise);

/* (2026-12-17, SHADOWSIDE1; Longshot #2895, host/shadow_slot.h hos_shadow_side_round) A character's own shadow map: the side the game is
   about to store, rounded up to a multiple of 64, so the map keeps one size, and the renderer one image for it, while the side drifts
   with the camera's distance. On main it took 82-86 % of the new render targets a frame out of Castle Town's market. Never less than the
   game's own, +32 texels on average. test23.log threw 71,921 render targets away, ~2 a present. HOS_SHADOW_SIDE=0: the game's own */
uint32_t hos_shadow_side(uint32_t side) {
    static int on = -1;
    int v = __atomic_load_n(&on, __ATOMIC_RELAXED);
    if (v < 0) {
        const char *e = getenv("HOS_SHADOW_SIDE");
        v = !(e && *e == '0');
        if (__atomic_exchange_n(&on, v, __ATOMIC_RELAXED) < 0 && v)
            hos_log("nvn: a character's shadow map side is rounded up to a multiple of 64 (SHADOWSIDE1, HOS_SHADOW_SIDE=0: off)");
    }
    if (!v || side < 2 || side > 8191) return side;
    const uint32_t up = (side + 63u) & ~63u;
    return up > 8191 ? side : up;
}

void hos_oot_shadow(Ctx *c, uint64_t shadow) {
    const int choice = rx_option(HOS_OPT_SHADOW_RES, 0);
    if (choice < 1 || choice > 2 || !shadow) return;
    if (recomp_load64(c, shadow) != 0x84baa0a8ULL) return;   /* the sun's shadow object */
    const uint32_t size = choice == 1 ? 2200 : 3072;
    if ((uint32_t)c->x[23] < size) c->x[23] = size;   /* w23: the rounded size */
}
