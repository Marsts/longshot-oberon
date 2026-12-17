"""Raise the sun's shadow map size before the game sizes its cascades (OoT 1.1.1).

The sun's shadow object (vtable 0x84baa0a8) keeps a table of sizes by quality level, set once when the renderer is made:
1000/1400/1600, 1600/2000/2200 and 3072 for its three levels. The game runs at level 1 and takes that level's first
entry, so its cascades are 1600 texels a side, which is coarse at a PC's resolutions: thin casters near the camera (chains, ivy, fences) cast stair-stepped
shadows. Every frame the cascade function picks a size from that table, scales it, rounds it up to a multiple of 8 and
stores it as the cascades' width and height. The hook runs after that rounding and raises the size to the Shadow
resolution row's (host/oot_shadow.c), so the game's own level, its other branches and every later use of the size
stay the game's.
"""

MAIN = 0x80020000
BUILD_ID = "e0f3ccfaf50065ae4ea01eb5aeb13b1a45da3348"
SITE = MAIN + 0x4729f0
# The rounding to a multiple of 8, the size packed into the width and height pair, and its store at the object's +0xe0.
WORDS = (0x121d7117, 0xd343fee8, 0xaa1703e9, 0xb35d7109, 0xf9007269)
HOOK = ("{ extern void hos_oot_shadow(Ctx *c, uint64_t shadow); hos_oot_shadow(c, c->x[19]); }"
        "   /* (nx2/oot_shadow.py: the sun's shadow resolution) */")


# (2026-12-17, SHADOWSIDE1; Longshot #2895's site shadow.characterSide) f_8049dd00 sizes each shadow-casting character's own shadow map
# every frame: a factor of the camera's distance times the object's base side (+0x6b0), made an integer, at least 1, and stored at the
# object's +0x5e8, from which the render target, its viewport and its matrices are made. The side drifts by a few texels nearly every
# frame, and every new side is a new render target: made, drawn into once and thrown away. The hook runs after the csinc, before the
# store (host/oot_shadow.c hos_shadow_side).
SIDE = 0x8049f1ec
SIDE_WORDS = (0xbd46b361, 0x1e200980, 0x5e21d821, 0x1e210800, 0x1e380008, 0x7100051f, 0x1a9fc508, 0xb905eb68)   # (from SIDE - 0x18 on)
SIDE_HOOK = ("{ extern uint32_t hos_shadow_side(uint32_t side); c->x[8] = hos_shadow_side((uint32_t)c->x[8]); }"
             "   /* (nx2/oot_shadow.py: a character's shadow map keeps one size) */")


def install_side(lifter, img, build_id):
    if build_id != BUILD_ID or any(img.word(SIDE - 0x18 + 4 * i) != word for i, word in enumerate(SIDE_WORDS)):
        print("character shadow size: unsupported code, left out")
        return 0
    lifter.after[SIDE] = (lifter.after[SIDE] + "\n" if SIDE in lifter.after else "") + SIDE_HOOK
    print("character shadow size: hooked")
    return 1


def install(lifter, img, build_id):
    install_side(lifter, img, build_id)
    if build_id != BUILD_ID or any(img.word(SITE + 4 * i) != word for i, word in enumerate(WORDS)):
        print("shadow resolution: unsupported cascade code, left out")
        return 0
    lifter.after[SITE] = (lifter.after[SITE] + "\n" if SITE in lifter.after else "") + HOOK
    print("shadow resolution: sun cascades hooked")
    return 1
