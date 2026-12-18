# PS5 HDR10 driver patch set

These are the exact driver patches used by Press5elect's PSSwanStation build 31, carried here so Longshot's PS5 build can
be rebuilt against the same RADV and VideoOut implementation:

| Component | Upstream base | Result in build 31 | Patch attribution |
|---|---|---|---|
| PS5_Mesa | `75238ae4db3249803df3deeba47340f6de27962e` | `c9a92597421d` | Crux2, OGBox, Press5elect |
| PS5_Vulkan | `7f492b4c6f67a4e8c8c67a4272cfeef22abea9cc` | `1e273629cd09` | Press5elect and PS5_Vulkan contributors |
| PS5_PayloadSDK | `3345cde` (upstream v0.45) | unchanged | PS5_PayloadSDK contributors |

`PS5_Mesa/0014` adds HDR10 VideoOut framebuffer control and `0019` carries OGBox's Mesa main and later fixes. The
other patch headers preserve their original authorship and co-authorship. The PS5_Vulkan series updates the RADV
revision used by its build script. The title changes in this repository provide the matching runtime hooks, set the
required `param.json` capability bit, select the Vulkan HDR10 surface only when VideoOut reports HDR, and restore SDR
when retiring an HDR swapchain. If the output is SDR, a hook is absent, or the driver refuses HDR10, presentation stays
on the SDR path.

## Build RADV on Linux or WSL

Run from a Linux filesystem (for example, `~/src` in WSL; avoid `/mnt/c` for the large Mesa build). The following builds
RADV only and uses no game, ROM, NUP, BIOS, firmware, or keys. It assumes the pinned PS5_PayloadSDK v0.45 has been
installed by the PS5_Vulkan dependency setup. The upstream script needs the matching Mesa commit available from the
PS5_Mesa remote.

```bash
git clone --branch ps5-build31-hdr10-4.0.0 https://github.com/Marsts/longshot-oberon.git
git clone https://github.com/mihawk-99/PS5_Vulkan.git
git -C PS5_Vulkan checkout 7f492b4c6f67a4e8c8c67a4272cfeef22abea9cc
git -C PS5_Vulkan am "$PWD/longshot-oberon/ps5/patches/PS5_Vulkan"/*.patch
git clone https://github.com/mihawk-99/PS5_Mesa.git
git -C PS5_Mesa fetch origin 75238ae4db3249803df3deeba47340f6de27962e
git -C PS5_Mesa checkout 75238ae4db3249803df3deeba47340f6de27962e
git -C PS5_Mesa am "$PWD/longshot-oberon/ps5/patches/PS5_Mesa"/*.patch
cd PS5_Vulkan
uv tool install meson ninja
tools/setup-native-dependencies.sh
PS5_MESA_FORK="$PWD/../PS5_Mesa" PS5_MESA_REVISION=HEAD tools/build-radv.sh release
```

The archive and matching headers are written under `PS5_Vulkan/.deps/native/radv-release/`. Point the Longshot title
link at this archive when building from a prepared release tree:

```bash
cd ../longshot-oberon
export RADV_ARCHIVE="$PWD/../PS5_Vulkan/.deps/native/radv-release/lib/libvulkan_radeon.ps5.a"
bash build.sh "/path/to/your/own/oot.nup"
```

For a 4.0.0 update, keep the previous checkout's `work/` folder and your own `oot.nup`. Put the 4.0.0 release's matching
`deps/` into this source checkout as described in [`HOW_TO_BUILD.md`](../../HOW_TO_BUILD.md), then run the same build. The
4.0.0 builder reuses unchanged lifted files and compiled objects; it re-lifts the game's program once (about 5–15 minutes),
then recompiles changed files and relinks. The console's shader-cache stamp is unchanged, so keep the existing `cache/`
folder and it should not translate the shaders again.

The complete title build necessarily reads a user's own supported game dump; the command above only names its local
path. No game data belongs in this repository or in a pull request. To use a source checkout rather than a release tree,
provide its matching toolchain, SDK, Vulkan package, FFmpeg and other files under `deps/` as described in
[`HOW_TO_BUILD.md`](../../HOW_TO_BUILD.md).

## Runtime checks

- The console must be in HDR output mode and connected to a display that accepts HDR10. With SDR output, Longshot logs
  the VideoOut state and keeps the SDR swapchain.
- HDR is enabled only when the Vulkan surface lists the 10-bit `VK_COLOR_SPACE_HDR10_ST2084_EXT` format. The selected
  HDR mode is applied through PS5_Mesa's `wsi_videoout_set_hdr10`; failures are logged and cause the next swapchain
  attempt to fall back to SDR.
- Firmware that does not export `sceVideoOutSubmitChangeBufferAttribute2` or `sceVideoOutGetOutputStatus` cannot use
  HDR10. The title resolves these at runtime, so their absence does not add a hard import or prevent startup.
