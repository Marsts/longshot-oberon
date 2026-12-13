"""(longshot) The game's Triforce loading icon, from the player's own game files, for the minimal start-up screen
(RX_VK_MINIMAL_LOADSCREEN=1: gpu/vk/vk_menu.cpp draw_minimal_startup, its layers read by gpu/vk/vk_imgui.cpp load_loading_icon).
Made by the builder beside the button prompts (build.sh, ps5/win_build.py) into work/assets/loading_icon.bin and copied into the
title folder: the game's own artwork, never in this repository or a release. "LDI1", u32 count, then each layer u32 width,
u32 height and its coverage, a byte a pixel. Layers in order: glow, Triforce, grain, top piece, right piece, left piece.

    python -I nx2/loading_icon.py --romfs <the extracted romfs> --out <loading_icon.bin>
(the romfs needs Pack/ZsDic.pack.zs and UI/Layout2Archive/Common.Product.100.Nin_Ounce_NVN2.bntx.zs)"""
import argparse
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)   # (python -I leaves the script folder off)
import prompt_assets as A  # noqa: E402

LAYERS = ["LoadingIcon_Sh_00", "LoadingIcon_Base_00", "LoadingIcon_Deco_00", "LoadingIcon_Parts_00", "LoadingIcon_Parts_01",
          "LoadingIcon_Parts_02"]
TEXTURES = "UI/Layout2Archive/Common.Product.100.Nin_Ounce_NVN2.bntx.zs"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--romfs", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    b = A.read_zs(a.romfs, TEXTURES, A.zs_dictionary(a.romfs))
    tex = A.bntx_textures(b)
    missing = [n for n in LAYERS if n not in tex]
    if missing:
        raise SystemExit("loading icon: the game's textures have no " + ", ".join(missing))
    tmp = a.out + ".tmp"
    with open(tmp, "wb") as f:
        f.write(b"LDI1" + struct.pack("<I", len(LAYERS)))
        for n in LAYERS:
            im = A.decode(b, tex[n])
            im = im.getchannel("A") if im.mode == "RGBA" else im.convert("L")
            f.write(struct.pack("<II", im.width, im.height) + im.tobytes())
    os.replace(tmp, a.out)
    print("loading icon: %s (%d bytes)" % (a.out, os.path.getsize(a.out)))


if __name__ == "__main__":
    main()
