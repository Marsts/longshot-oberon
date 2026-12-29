<p align="center">
  <img src="assets/banner.jpg" alt="Longshot Oberon: the Longshot on the PS5's Oberon die" width="100%">
  <br>
  <sub><sup>Die shot of AMD Oberon (PS5 SoC) by Fritzchens Fritz, via <a href="https://www.tomshardware.com/news/amd-oberon-playstation-5-soc-die-says-cheese-to-the-camera">Tom's Hardware</a></sup></sub>
</p>

<h1 align="center">Longshot Oberon</h1>

<p align="center">
  <b>A static recompilation, running natively on the base PlayStation 5</b><br>
  Title <code>PPSA93339</code> · <b>native 60 fps, stable</b> · AMD FSR 4 and HDR10 · optional frame generation to 120 Hz · built from your own game file in one command, on Linux, WSL, Windows or macOS
</p>

<table align="center">
  <tr>
    <td><a href="#status-and-performance"><b>Status and performance</b></a></td>
    <td><a href="#introduction">Introduction</a></td>
    <td><a href="#upstream-longshot-for-pc">Upstream: Longshot for PC</a></td>
  </tr>
  <tr>
    <td><a href="#lossless-frame-generation">Frame generation (optional)</a></td>
    <td><a href="#install-and-play">Install and play</a></td>
    <td><a href="#addons-mods-and-button-prompts">Addons: mods and button prompts</a></td>
  </tr>
  <tr>
    <td><a href="#settings">Settings</a></td>
    <td><a href="#custom-implementations">Custom implementations</a></td>
    <td><a href="#my-own-manual-fixes-and-tests">My own manual fixes and tests</a></td>
  </tr>
  <tr>
    <td><a href="#build-from-source">Build from source</a></td>
    <td><a href="#credits">Credits</a> · <a href="#license">License</a></td>
    <td><a href="!READFIRST_LIMITS_REACHED.md"><b>Limits reached</b></a></td>
  </tr>
</table>

> [!IMPORTANT]
> **kstuff and ShadowMount (ShadowMountPlus) are mandatory.** Both must be running on the console, or the title does not start.

---

## Status and performance

> [!NOTE]
> **4.6.0: AMD FSR 4, HDR10, sharper textures, the missing walls back, and the controller's speaker.** AMD FSR 4 is now the default in the Upscaler row, beside FSR 3.1 and Off. The picture can go to an HDR TV as real HDR10. Textures keep far more of their colour and fine detail while there's memory for it. Walls and floors that 4.5.0 left white or see-through in some places are drawn again. A cause of random flashing frames, judder and crashes is fixed, and closing on area changes is reduced or possibly eliminated. New in the menu, off at first: the controller's speaker, its fine vibration, light bar and triggers. The shader cache is kept.
>
> **4.5.0: Native 60 fps, stable - and it's the default now.** The game runs at its own 60 frames a second, with no generated frames, and that is the shipped profile (1080p, 90% render scale). The game and the renderer run on cores of their own, in the console's own frame order, and the renderer does far less per draw. Frame generation to 120 Hz stays available from the in-game menu, and costs much less. If you come from a release before 4.5.0, re-lifting the game on PC takes a while, and the console rebuilds a small shader pipeline the first time you open it (no more than ~10 minutes).

### Measured performance on a base PS5 (4.6.0)

One logged 8-minute native-60 session across seven area changes on a base PS5 — **1440p output**, **0.80 render scale** (2048×1152), **AMD FSR 4**, frame generation **off** — plus same-scene FSR 3.1 and frame-generation timings from the 4.5.0/4.6.0 console logs:

| Metric | Measured on base PS5 (4.6.0) |
|---|---|
| **Frame rate** | **59.7 fps** average with the world on screen; **93%** of two-second windows at **59.5 fps or above** |
| **Frame pacing** (away from loads) | **97.2%** of frames within 17.8 ms (refresh is 16.7 ms); **2 of 14,694** over 30 ms, **0** over 40 ms |
| **Hitches** | All frames over 40 ms (**51 of 28,886**) occurred around an area load, a menu, or start-up |
| **GPU time (FSR 4 vs FSR 3.1)** | **12.1 ms** median (**13.4 ms** p90, **14.5 ms** max) of 16.7 ms with **FSR 4** at 1440p / 0.80; same-scene toggle: **7.9 ms** with **FSR 3.1** vs **12.9 ms** with **FSR 4** (~5 ms lighter on FSR 3.1) |
| **CPU / replay thread** | **~4.4 µs/draw** (down from 8.4 µs in 3.0.0); **9.6 ms** median outdoors (1,500+ draws); holds **60 fps** up to **4,097** draws, **57.9 fps** (15.9 ms) at **4,627** draws (1,428 draws median) |
| **Memory & `.bss`** | **0** emergencies; **1–2 GB** free in play, **603 MB** lowest dip during an area load (384 MB emergency line); `.bss` at **46.3 MB** of the 176 MB ceiling (down from 172 MB in 4.0.2) |
| **Optional frame generation** (1440p) | **2.1 ms** GPU per generated frame with **FSR 3.1**, **5.1 ms** with **Lossless Scaling (LSFG 4)**; base game holds 60 with both (120 Hz TV output untested) |
| **Average thermals** (base PS5) | **CPU ~67 °C**, **GPU ~52 °C**, **fan ~31%** during play — low thermal load and quiet operation |

The shipped profile (**1080p** output, **0.90** render scale by **AMD FSR 4**, native 60, frame generation off) asks less of the GPU than the 1440p FSR 4 run above.

- **What sets the pace:** the renderer's replay of the game's draws, on one thread: about 4.4 µs a draw now, 8.4 in 3.0.0. The GPU had over 3 ms a frame to spare in the run above.
  Only while it is the GPU that holds a frame up does the render scale step down by itself, and back up after.
- **Settings to start from:** the shipped ones on a 1080p TV. On a 1440p or 4K TV, **Output resolution** 1440p with the **Render scale** at 0.80, by FSR 4 or FSR 3.1. If a heavy place dips,
  lower the render scale a step or take FSR 3.1.
- **FSR 4 or FSR 3.1:** FSR 4 shows most where the 3D is drawn well below the output, such as 1440p output at 0.50 to 0.70. Near 1.00 it looks much like FSR 3.1. At 1440p it takes about 5 ms more
  of the GPU's time a frame (less at 1080p), and 66 MB (1080p) to 112 MB (1440p) of memory. FSR 3.1 draws while there is no room for it.
- **Frame generation is optional.** 60 needs none of it. It is there for a 120 Hz TV, or to show 60 from a locked 30. See [Lossless frame generation](#lossless-frame-generation).

**Good to know**
- **The first start takes about 1.5 hours, once:** the console translates every shader of the game. See [First start](#first-start), also for the black title screen that can follow it.
- **HDR needs the new `param.json` on the console.** The console takes HDR10 only from a title whose `sce_sys/param.json` says so. If you
  update by copying `eboot.bin` alone, the menu says "(not active)" and the picture stays SDR: copy `dist/PPSA93339/sce_sys/param.json`
  into `/data/homebrew/PPSA93339/sce_sys/` too, then start the game from the home screen. See [HDR](#hdr).
- **Loading a new area** can still hold a few frames up on fresh builds. Repeated sessions stabilise.
- **Found something else?** Please open an issue with a recorded kernel log (while `HOS_KLOG=1` is set in `longshot_env.txt`). You can use PS5Upload or klogserv to record the kernel log.

<details>
<summary><b>Earlier releases: what they brought and their numbers</b></summary>

**4.0.2: no more jelly up close or in crawl holes with Lossless, and less input delay with frame generation.** Close to the hero's head and in crawl spaces, Lossless frames no longer break into shards and wobble, and frame generation's frames reach the screen about 30 ms sooner.

**4.0.1: Lossless Scaling 3.3 (LSFG 4) supported, a debug menu fix.** The `Lossless.dll` of Lossless Scaling 3.3 works: its new LSFG 4 runs, and LSFG 3.1 still runs from the DLL of 3.2.2 and earlier. The Debug tab's inventory editor shows a change the moment you make it, and an amount moves by as many as you pressed.

**4.0.0: Lossless Scaling frame generation, a smoother locked 30, and memory that no longer fills up over long sessions.**
Frames can be made by Lossless Scaling from your own `Lossless.dll`, with a guide written for this port that takes away its ghosting and judder.
The renderer no longer waits inside the graphics driver, used memory is given back while you play, the frozen water town went from about 16 to 30 fps, and the ice cave's icicles no longer flicker.

**3.3.0: fewer hitches with full-size textures, a smooth title screen, rain kept under FSR, frame-generation flicker fixes, CJK menu fonts and PS5 touchpad prompts.**
Short-lived render targets get memory of their own, so the textures keep theirs: with the 1536-texel textures (now built in) a logged route went from 7.8 to 4.8 frames over 40 ms per 5 s.
The game's movies decode ahead on a thread of their own, so the title screen's ride no longer stutters. Rain stays visible under FSR 3.1, the old temple text box and the hall of light's water no longer flicker, and the settings menu draws Chinese, Japanese and Korean.
Updating from 3.2.0 keeps your whole shader cache: nothing is translated again.

**3.2.0: the ending and the ranch cutscene fixed, a faster start, Longshot 4.1 memory and texture ports, and a macOS builder.**
The final cutscene reaches "The End" again, the horse's cutscene at the ranch keeps its grass, and a start with the shaders already prepared leaves "Loading pipelines" in about half the time, with a bar that moves.
Updating from 3.1.0 keeps your shader cache: only the ~2,300 mesh-fallback (grass) shaders are translated again, once, while you play.

**3.1.0: async compute frame generation, live in-game settings menu (`Touchpad + Options`), DualSense gyro & mic, and 5.1 surround.**
The game runs at a locked 30 and AMD FSR 3.1's frame interpolation runs on the PS5's async compute queue (`RX_VK_FG_ASYNC=1`), saving ~3–4.5 ms/frame on the graphics queue (~13–20 ms GPU time per 33.3 ms frame, 0 late frames).
**The town and flute warps hold full-size textures** with 0 low-memory emergencies, pressure-tiered cold storage, and fast on-screen texture restoration.
Render scale, sharpness, reactive mask, frame generation (Off / 2x), frame rate lock (30 / Unlocked), DualSense gyro/mic, and more can all be tuned live from the in-game menu.

What changed in 3.0.0 and how: [RELEASE_VER3_DOC](RELEASE_VER3_DOC/).

**3.0.0, its shipped profile** (`3b`: base PS5, docked 1080p, the 3D at 0.9 (1746×982) upscaled to 1080p by FSR 3.1,
locked 30 + frame generation to 60; 9 logged runs on the console, the first forest, the open field, the village, the town,
crawlspaces and ghost hunting):

| | Locked 30 (the game's own frames) | Frame generation 60 (what you see) |
|---|---|---|
| Frames | 29,441 | 44,416 |
| Pacing | 92.5% of the 160 five-second play windows at 29.5 fps or above | 97.1% shown 12–17 ms apart (a steady 60 on a 60 Hz TV); 30 late per 1,000 |
| Hitches | 16.8 frames over 40 ms per 1,000 (2.0.0: 31.6) | the same frames: a game frame that's late is late in both |
| Made by FSR 3.1 | | 86.5% of the frames between (the rest are clean repeats on camera cuts, menus and loads) |
| GPU | 17.5 ms a game frame (median; 19.8 at the 90th percentile) of the 33 ms a frame has at 30 | included |
| Memory | 0 emergencies | 0 emergencies |

Median 1,631 draws a frame in those runs. Routes differ between runs and versions, so compare loosely.

**2.0.0** (same profile without frame generation, 3D at 1536×864):

| Run | Average fps | Frames over 40 ms (per 1,000) | Memory |
|---|---|---|---|
| Locked 30, 12 areas by save loads | 29.6 | 31.6 | Heap grows ~24 MB per new area (was ~100–130) |
| Unlocked, long session | 46.7 (median 46.8, worst 10%: 37.3) | 9.9 | 0 emergencies, lowest free 773 MB |

</details>

---

## Introduction

Longshot Oberon is a port of [Longshot](#upstream-longshot-for-pc), a static recompilation of a console game, to the **base PS5**. *Oberon* is the codename of the base PS5's system-on-chip,
and this port is tuned for it specifically: its 12 GB of memory for a title, its 6.5 cores' worth of CPU time, and its
RDNA2-class GPU driven through RADV, Mesa's Vulkan driver, built for the console.

The game's ARM64 code is translated to C ahead of time and compiled for the console's Zen 2 CPU. The game's NVN graphics
calls are recorded and replayed through Vulkan, and its shaders are translated to SPIR-V. Nothing is emulated at run time.

**The builder.** This repository holds no game files. Its release zip (`longshot-oberon-4.6.0.zip`) carries the source
and every tool the build needs, prebuilt for Linux and for Windows: the compiler, Python, the PS5 payload SDK, the graphics
driver, FFmpeg and the rest. Put your own game file in the unzipped `longshot_oberon` folder and run the builder for your
system, `bash build.sh` on Linux or WSL, or double-click `build.cmd` on Windows. Both make the same `eboot.bin` from the
same zip and game file. Out comes `dist/PPSA93339`, ready to copy to the console: the executable, the game's shader list, the PS5 button
prompts, the data mods, and the settings this port ships with. Nothing is downloaded and nothing is installed on your PC.
See [Install and play](#install-and-play), or [HOW_TO_BUILD.md](HOW_TO_BUILD.md) (also in the release zip) for the build steps alone.

**What it is built on.** The port started from the very first, primitive PS5 Hookshot release
([mihawk-99/PS5_Hookshot](https://github.com/mihawk-99/PS5_Hookshot) `ps5-v0.1.0-beta.2`). That release booted the game on a
PS5; on a base console it hung the GPU on the first 3D frame and ran out of memory at the first area change. From there
it was merged with Longshot v3.0.0-rc.4 and has followed Longshot's releases and nightlies since, porting their fixes
by hand, with the base-console work described below on top.

**What it is not.** It is not a fork of, and does not build on,
[heydemoura/PS5_Longshot](https://github.com/heydemoura/PS5_Longshot). That project was initially aimed at the PS5 Pro (inherited from Mihawk's) and is a
separate line of work. Two fixes are shared because both projects took them from Longshot (the voices' romfs paths,
Longshot #1346, and the stepped character-shadow storage, Longshot #1256), and the mutex index lookup (`HOS_MUTEX_IX`
in `host/nn_os_sync.c`) was ported from `heydemoura/PS5_Longshot` PR #75 (based on `iaminto`'s ProsperoHookshot), credited below.

---

## Upstream: Longshot for PC

**[Longshot](https://git.magicbean.dev/MagicBeanDev/Longshot)** by MagicBeanDev is the PC version and this port's
upstream: the renderer, the runtime, the lifter and most of the fixes come from it. If you want to play on a PC, use
Longshot. Longshot itself grew out of NotRexed's [Hookshot](https://git.notrexed.dev/Hookshot/Hookshot).

What was taken from Longshot, release by release and PR by PR, is in the [Credits](#credits).

---

## Lossless frame generation

**Optional since 4.5.0.** The game runs at its own 60 now, and that is the way to play. Frame generation makes a frame between each two of the game's:

- **from 60 up to 120** on a 120 Hz TV. Experimental: untested on my hardware;
- **from a locked 30 to 60**, as this port did before 4.5.0. The GPU has twice the time for a frame then, which is room for a higher render scale. It looks smooth, but it doesn't feel like 60 so I'd avoid it.

Two makers are there: AMD FSR 3.1's, built in, and Lossless Scaling's, read from **your own** `Lossless.dll`. Nothing of Lossless Scaling is included.

**Supported:** the `Lossless.dll` of Lossless Scaling **3.3** (LSFG 4, since 4.0.1) and of **3.2.2 and earlier** (LSFG 3.1). The title
uses whichever your DLL has.

It is not Lossless Scaling as it runs on a PC. On top of the manual work already done for FSR 3.1's frame generation (the HUD
kept out, fades, speech bubbles, menus, cuts and pacing), it was heavily reworked and optimized for this game to take away
ghosting and judder:

- The world stays straight in camera turns, placed by the game's own camera and depth.
- The hero and other characters follow their own motion: no second, half-transparent hero.
- Trees, gravestones and statues close to the camera no longer leave a ghost.
- 180° turns keep the hero and his shield whole, at 60.
- A made frame takes 5.1 ms of the GPU's time at 1440p output with LSFG 4, 2.1 ms with FSR 3.1's. Only the one in use takes memory.

**To turn it on,** in the in-game menu (`Touchpad + Options`), **Graphics**:

1. **Frame generation** `2x`. It changes at once and is saved.
2. For 120: **Game frame rate cap** `Unlocked` and **Frame generation to 120 Hz** on. For 60 from a locked 30: **Game frame rate cap** `30 fps locked`.
3. For Lossless Scaling's: buy and install [Lossless Scaling](https://store.steampowered.com/app/993090/Lossless_Scaling/) on Steam, copy `Lossless.dll` from its install folder to
   `/data/homebrew/PPSA93339/lossless/Lossless.dll` (make the `lossless` folder), start the title, and set **Frame generation by** to `Lossless Scaling`.

Without the file, AMD FSR 3.1 makes the frames. Everything that was made and fixed, with numbers and switches, is in
**[LOSSLESS.MD](LOSSLESS.MD)**.

**With frame generation on:**
- Keep the Upscaler on **AMD FSR 3.1** or **AMD FSR 4**. With Off, it gets only the camera's motion, not the characters': the hero and NPCs ghost on the made frames.
- See-through glowing effects (a dead ghost's soul, the guide's halo, some flames) can ghost or double with FSR 3.1's when they move fast: they are particles with no motion of their own for it to follow.
  Lossless Scaling's works from the picture itself and usually follows them better.
- Fast 180° turns with Lossless Scaling's can show a few stray pixels around the hero for a moment.

---

> [!CAUTION]
> **Files in the title folder that can't be deleted.** Some files the title creates on the console, mostly in
> `cache/` (the shader cache, `longshot_swap.bin`), can refuse to be deleted or overwritten over FTP because of the
> permissions they were created with. Set the folder's permissions to `777` recursively, then delete:
>
> - **FileZilla (or a similar FTP client):** right-click the folder → *File permissions…* → numeric value `777`,
>   tick *Recurse into subdirectories* → *Apply to all files and directories* → OK. Then delete the files.
> - **A shell on the console:** `chmod -R 777 /data/homebrew/PPSA93339` and then `rm` what you need to remove.
>
> Only do this **inside `/data/homebrew/PPSA93339`**. Never change permissions on system folders or anything
> outside your homebrew folders. Close the title before you delete anything from it.

## Install and play

> **Build it from your own copy.** This port ships no game data; you build it from a game you own and dumped yourself.
> Distributing it already built with the game included (a PKG, FPKG or an archive of the whole project) is piracy and is
> not supported. Please keep the credits intact. See [Distribution and repacking](#distribution-and-repacking).

### What you need

- **The game:** your own dump of title `0400486024DEC000`, version 1.1.1 (v131072), dumped by yourself as a `.nup` file. Since 3.0.0 the builder doesn't hash check the game file by default
  (it runs with `--skip-hash-check` and says so when it starts): players with good dumps were told theirs was wrong.
  A damaged dump shows up in the game itself, as crashes or wrong pictures. These are the hashes of a good one:
 
  MD5:e5b85cea14686c5c6c75d05d57cb78a3
  SHA-256:a6c3a78cc8eae635b70c8cf8c4871685fa1fb204279169f30efbb62ab9e98be5

  Other versions are not tested. If builds fail in random places or the game crashes where it didn't before, the
  PC's memory may be returning wrong bytes: test it (MemTest86) and turn off memory overclocking (XMP/EXPO) before
  trusting a build (Including this because my own RAM was going bad while working on this)
- **The console:** a **base PS5** (disc or digital) on a jailbroken firmware. **kstuff and ShadowMount (ShadowMountPlus) are
  mandatory**: the title does not start without them. The Pro has more memory and native mesh shaders; this port does
  not target it. FALLBACK MESH SHADERS AS COMPUTE SHADERS ARE USED HERE, BUT THERE IS A MECHANISM THAT SHOULD ALLOW PRO TO USE NATIVE SHADERS.
- **The PC:** 64-bit Linux, Windows 10/11 with WSL2 (Ubuntu), or plain Windows 10/11 (`build.cmd`, no WSL). At least
  8 GB of memory for the build (the builder runs one compile per 6 GB), about 10 GB of free disk space, and 30–120
  minutes depending on your machine.

### Build the title

1. Download the release zip (`longshot-oberon-4.6.0.zip`) from the [Releases](../../releases) page. On plain Windows,
   skip to [Build on Windows](#build-on-windows-no-wsl).
2. Unzip it **inside Linux or WSL** (your Linux home folder, not a Windows drive: it builds several times faster there).
   On WSL, open *Ubuntu* and run:
   ```bash
   cd ~
   cp /mnt/c/Users/<you>/Downloads/longshot-oberon-4.6.0.zip .
   sudo apt install -y unzip    # if unzip is missing
   unzip longshot-oberon-4.6.0.zip
   cd longshot_oberon
   ```
3. Build, giving it your game file (a Windows path is under `/mnt/<drive>/`):
   ```bash
   bash build.sh /mnt/d/Games/game.nup
   ```
   Or copy `game.nup` into the `longshot_oberon` folder and run `bash build.sh` with no game file: the `.nup` beside
   `build.sh` is used.
   Options: `--jobs N` (files compiled at once; fewer if the build is killed for memory), `--out DIR` (also copy the
   finished folder there). An interrupted build continues where it stopped when you run it again. If one file's
   compile crashes (clang killed for memory), run the same command again: only what failed is compiled again.
   `build.sh` builds with the release's tested settings (`RX_FP_NATIVE=2`, `GAME_LIFT_FAST=1` and the shipped profiles), as
   `build.cmd` does; set one empty (`RX_FP_NATIVE= bash build.sh`) to build without it.

The result is `dist/PPSA93339`. Everything in it that was made from your game (`eboot.bin`, `image.bin`,
`longshot_shaders.bin`, `prompts/`, `loading_icon.bin`) is yours alone: don't share it.

Each build puts the shipped `longshot_env.txt` and `longshot_options.ini` (the menu's settings) into `dist/PPSA93339`. If the ones there were different (your own
edits), they are kept beside them as `longshot_env.previous.txt` and `longshot_options.previous.ini`.

**Updating?** Unzip the new release over your old `longshot_oberon` folder, or into a fresh one, and build as usual: files that only an older release had are left alone and
never built (since 4.6.0; before that, they could stop the build). See [HOW_TO_BUILD.md](HOW_TO_BUILD.md#updating-from-an-earlier-release).

### Build on Windows (no WSL)

The same release zip builds on plain Windows: its `deps\windows\` folder carries LLVM 18.1.8, Python 3.12 and the build's
helpers for Windows, so nothing is installed. Unzip the release zip anywhere (a short path such as `C:\longshot` is best),
copy `game.nup` into the `longshot_oberon` folder, beside `build.cmd`, and double-click `build.cmd`. About an hour the
first time. The title folder is `longshot_oberon\dist\PPSA93339`; the window and `build.log` end with where to put it and
`eboot.bin`'s sha256. Options (`--jobs 3`, `--out DIR`) go in a one-line `build_args.txt` beside `build.cmd`, or after
the game file on a command line (`build.cmd D:\Games\game.nup --jobs 3`). An interrupted build continues where it stopped
when you run it again. From the same zip and game file, `build.cmd` and `build.sh` make the same `eboot.bin`.

### Build on macOS

Community-maintained and **unconfirmed/untested by the maintainer** (Linux/WSL and Windows are the tested builders). The same release zip builds on Apple Silicon macOS using Homebrew's toolchain instead of the Linux binaries in `deps/`.
The PS5 payload SDK, PS5_Vulkan, FFmpeg and zstd still come from the zip. Allow 10 GB of free disk space and
30–120 minutes for the first build.

```bash
brew install llvm lld coreutils python@3.12
unzip longshot-oberon-4.6.0.zip
cd longshot_oberon
"$(brew --prefix python@3.12)/bin/python3.12" -m venv .venv
.venv/bin/python -m pip install -r requirements.txt      # capstone, unicorn, numpy, zstandard, lz4, and the prompt tools
bash build.sh "/path/to/your/game.nup"
```

`build.sh` finds Homebrew's `clang`, `llvm-ar`, `llvm-objcopy`, `llvm-profdata` and `lld` itself, sets `SDKROOT`
from `xcrun`, picks up `.venv/bin/python` automatically (or `PS5_PYTHON` if set), and builds a Mach-O
`work/tools/ps5-native-tool` from the bundled `deps/PS5_Vulkan/tooling/native` sources automatically when the bundled
binary is Linux ELF (or uses `PS5_NATIVE_TOOL` if set). `zbic.so` and `liba64emit.so` are also built from source on
first use, and `ps5/tools/link.sh` falls back to the bundled `libclang_rt.builtins-x86_64.a` when Homebrew Clang does
not ship the Linux-target archive. The result is the same `dist/PPSA93339` the other two builders produce. For more
options and troubleshooting, see [HOW_TO_BUILD.md](HOW_TO_BUILD.md).

### Put it on the console

1. Copy the whole `PPSA93339` folder to `/data/homebrew/PPSA93339`.
2. Copy your game file, named `game.nup`, to one of these (the first one there is used):
   - `/data/homebrew/PPSA93339/game.nup`: in the title folder itself, so everything is in one folder;
   - PS5_Lichii's or Eden's rom folder, if it is there already;
3. Start **Longshot Oberon** from the home screen (ShadowMountPlus puts it there) or from your homebrew launcher.
ALSO TESTED - GAME LAUNCHES FROM EXPANSION SSD (EXT1) UNTESTED ON EXTERNAL SSD

### First start

The first start translates every shader of the game into `/data/homebrew/PPSA93339/cache/` (about 6.8 GB, 1.5 hours).
The title closes itself when it's done, because the translation's memory isn't given back. Start it again to
play. Later starts load from the cache. The cache is rebuilt only when a build changes the shader translator, and each
build prints its stamp (`2ad58d0865030a27`, unchanged since 1.2.0: a cache prepared by 1.2.0 stays valid).

The first start or two after that can show a **black title screen**: right after the cache is built the console reads it
for the first time, and the title screen can finish loading before its background has. Press a button and the title
menu should come up; if not, close the title and start it again (it can take two or three tries). Loading a save on
these first starts can also be slower than usual. It's back to normal after that, and nothing needs to be deleted.

Coming from the old `PPSA99024` Hookshot folder? Move its `cache/` into `PPSA93339/` and you keep the prepared shaders.
Then rename `hookshot_env.txt` to `longshot_env.txt`: this build reads only the new name.

**Bringing saves over?** Copy them into `PPSA93339/user/save/` and make sure the title can write them. A transfer tool
that copies them as another owner (root, read-only) leaves the game on "Saving..." for good. Since 3.0.1 the title takes
such files over itself when it can, and otherwise says so in its log; over FTP, `chmod -R 777` on `user/save/` fixes it.

---

## Addons: mods and button prompts

The title reads *romfs* mods from its `mods/` folder (`mods/<name>/romfs/...`, as emulators lay them out). A folder whose
name starts with `_` is skipped, so renaming a folder turns a mod on or off. The builder puts these in `mods/`:

| Mod | On by default | What it does | Measured |
|---|---|---|---|
| `PerfCombo` | yes | Sun-shadow reach 200 m with two cascades (`gsys/ModelSceneConfigParam`), and NPC shadows that fade out at 13–16 m (`System/GameGraphics/LocalDepthShadowParam`) | Lighter shadow work in busy scenes; MainField's sun shadows fade by 200 m anyway |
| `_PerfShadow500` | no | Sun-shadow distance of the first cascade 3000 → 500 (`gsys/ModelSceneConfigParam`) | 2,500–2,999 draws: 30.7 → 34.3 fps; lighter scenes unchanged |
| `_PerfShadow200` | no | The same at 200 | Further, more visible cut |
| `_PerfShadowLite` | no | 200, and two shadow cascades instead of three | Untested |
| `Saturation115` | yes | Turns on the game's own (shipped but disabled) colour-correction step, at saturation 1.15 with a neutral tint (`agl/ColorCorrectionParam`) | Visual only |
| `_Saturation130` | no | The same at 1.30 | Visual only |

Use one shadow mod (PerfCombo or one PerfShadow) and one saturation mod at a time: each group replaces the same file.
WARNING: Mods have largely been untested. This is very experimental.

**PS5 button prompts.** The builder runs Longshot's prompt generator on your game files. It redraws the game's button
icons (dialogue, hints, menus, the flute notes, the pause-menu controller) for other controllers from Kenney's CC0
Input Prompts, and writes them to `prompts/`. `longshot_options.ini` ships with `button_prompts=4`: PS5 icons. They
follow your button bindings.

---

## Settings

### In-game menu (`Touchpad + Options`)

Press **Touchpad + Options** (Touchpad click + Start) on your DualSense at any time to open and close the in-game settings menu. The menu comes from upstream [Longshot](#upstream-longshot-for-pc) (Dear ImGui) and is tailored for the base PS5 in 3.1.0: PC-only and boot/OOM-breaking rows are hidden, and everything you change is saved straight to `longshot_options.ini`.

| Tab | What's available on PS5 |
|---|---|
| **Graphics** | **Output resolution** (1080p / 1440p; applies on restart and switches the PS5 HDMI display mode), **Render scale** (`1.00` down to `0.35` in `0.05` steps, default `0.90`, **live**), **Upscaler** (`Off` / `AMD FSR 3.1` / `AMD FSR 4`, default AMD FSR 4, **live**), **Sharpness** (`0–100`, default `30`, **live**), **Reactive mask** (`On`/`Off`, default `On`, **live**; FSR 3.1's), **Frame generation** (`Off` / `2x`, default `Off`, **live**), **Frame generation by** (`FSR 3.1` / `Lossless Scaling`, **live**) and **to 120 Hz** (see [Lossless frame generation](#lossless-frame-generation)), **Game frame rate cap** (`30 fps locked` / `Unlocked`, default `Unlocked`, **live**), **CRT filter** & lines, **HDR** (`Off` / `Expanded` / `Native`, applies on restart; with its paper white, peak brightness and contrast, **live**; see [HDR](#hdr)), **Anisotropic filtering**, **Shadow resolution** |
| **Audio** | **Volume**, **Speaker layout** (`Auto`, `Stereo`, `5.1`, `Mono`; channel layout changes apply on restart), **Microphone** (`Off` / DualSense mic for the flute), **Controller speaker** (`Off` / `On` / `On, and the TV`, default `Off`, **live**) and its volume |
| **Gameplay** | **FPS counter** (level, corner, size, details), **Menu size**, **Field of view**, **Text speed**, **Text size**, **Skip title screen**, **Game language**, **Menu language** (Chinese, Japanese and Korean drawn with Noto Sans CJK since 3.3.0), **Skip opening** |
| **Controls** | **Disable camera centering**, **Invert camera X / Y**, **Camera speed**, **Stick dead zone**, **Rumble strength**, **HD rumble**, **Light bar** and **Trigger feel** (all three `Off` at first, **live**; see [Controller](#controller)), **Motion controls** (DualSense gyro on/off, X/Y sensitivity, invert, deadzone), **Button prompts**, **Layout preset & custom bindings** |
| **Debug** | **Debug tools** (4.0.0: these now work on the PS5): switch between the young and the grown hero, teleport, inventory editor, no-clip, free camera, movement speed, time of day, mark and return, cheats and damage taken |

### HDR

1. Turn HDR on in the console: Settings → Screen and Video → Video Output → HDR → On When Supported (or Always On). The TV's HDMI input has to take HDR too.
2. In the game's menu, Graphics → HDR: **Expanded** or **Native**. It goes in at the next start.
   - **Expanded** takes the game's finished SDR picture and gives its bright parts room above white. It is the safe choice, also for a TV with basic HDR.
   - **Native** takes the scene's light as the game works it out, before it is squeezed into SDR.
3. **HDR paper white** is how bright plain white is (200 nits; lower it if the picture looks washed out in a dark room), **HDR peak brightness** what your TV can reach
   (400 to 600 for a basic HDR TV), **HDR contrast** to taste. They move the picture at once, and show only while HDR runs.

If the row says "(not active)", its help line says why. Most often the console still has the title's old `param.json`: see [Status and performance](#status-and-performance).

### Controller

- **Controller speaker** (Audio tab): the guide's voice, the menus, money, hearts, bottles, the fishing rod and more from the DualSense itself, as Longshot's
  mod does it on a PC. **On**: most of them there alone. **On, and the TV**: from both.
- **HD rumble** (Controls tab): the game sends its fine vibration as four tones, two for each hand. The DualSense's voice coils play them as they are instead
  of the two motors standing in for them.
- **Light bar**: the hearts, green over yellow to red, with a slow beat on the last one.
- **Trigger feel**: R2 pulls like a string while the bow or the slingshot is drawn, has a click point while the hook is held, and resists while fishing.

All of these are off at first and cost nothing while they are.

### Files (`longshot_options.ini` and `longshot_env.txt`)

Two text files beside `eboot.bin` hold the settings. Most everyday options can be edited directly from the in-game menu above; edit the files over FTP only when you want to change an engine switch.

- **`longshot_options.ini`**: the in-game menu's saved options. The shipped defaults are: **1920×1080** output (`output_res=1920x1080`), **0.90** render scale (`render_scale=90`, 1746×982 upscaled to 1080p by AMD FSR 4), **Sharpness 30** (`sharpness=30`), **Reactive mask On** (`reactive_mask=1`), **AMD FSR 4** (`dlss=4`), **Frame generation Off** (`frame_generation=0`) and **Unlocked**, the game's own 60 (`frame_rate_cap=0`; both since 4.5.0), **FOV 100**, **DualSense gyro and mic on**, **PS5 button prompts** (`button_prompts=4`), FPS counter off.
- **`longshot_env.txt`**: the engine switches, `NAME=value` per line, `#` for comments. Resolution, render scale, sharpness, frame generation and the frame rate cap are not in it: they are the in-game
  menu's, live. The shipped file turns on the native 60 (`RX_VK_TURBO=1`), FSR 3.1 without its jitter (`RX_VK_FSR_JITTER=0`) and the quiet log (`HOS_KLOG=0`), holds the tested performance and texture values,
  and lists the opt-ins and an off switch for every newer part with a `#` in front. A line in the file wins over a built-in value (`NAME=0` turns one off).

**Going back to a locked 30 with frame generation,** the way it was before 4.5.0: set **Frame generation** `2x` and **Game frame rate cap** `30 fps locked` in the menu. To have the renderer as it was
then too, put a `#` in front of `RX_VK_TURBO=1` in `longshot_env.txt`. The premade profiles from before the in-game menu are in [OUTDATED_PREMADE_PROFILES](OUTDATED_PREMADE_PROFILES/), for
reference only.

**Lines you may change in `longshot_env.txt`:**

| Line | Meaning |
|---|---|
| `HOS_KLOG=0` | Quiet log, worth 1–2%. Set it to 1 when you want a log to send with a problem (read via the kernel logger) |
| `RX_VK_TURBO=1` | The native 60. A `#` in front: the renderer as it was before 4.5.0, for a locked 30 |
| `HOS_MENU_60=1` | The pause menu, map, quick menus and Load/Save/Autosave pickers at the game's own 60 (`0`: at 30 like the rest) |
| `RX_VK_MBLUR=0` | Motion blur on the 3D, 0–100. Off since 4.5.0: at 60 it is only GPU time. 15 is a light touch for a raw 30 |
| `HOS_HANDHELD_LOD=1`, `HOS_HANDHELD_FOLIAGE=1`, `HOS_HANDHELD_FOG=1` | The game's handheld LOD start distance, foliage and volume fog resolution, used docked too for GPU and memory room (`0`: the docked ones) |
| `HOS_SPRINT=0`, `HOS_SPRINT_TOGGLE=0` | Not in the file: add one to turn Sprint (L3) off, or to sprint only while L3 is held |
| `RX_VK_FG_FADEFIT=1` | Frame generation makes fades (area transitions, skipped cutscenes) as one model of the whole picture: no fragments, no stepping at 30. Keep it at 1 |
| `RX_VK_FSR_JITTER=0` | FSR 3.1 without its sub-pixel jitter (3.3.0): no effect layers dropping out for a frame. Remove it for the jitter |
| `#RX_VK_FSR4_JITTER=0` | Remove the `#` for FSR 4 without the camera's jitter: softer, but no effect layer can flicker with it |
| `#RX_VK_REACTIVE_DETAIL=30` | How strongly thin streaks (rain, sparks) are kept crisp under FSR (3.3.0; 30 built in, `0` off). Lower it if thin effects flicker |
| `#HOS_PS5_SAVE_PER_USER=1` | Remove the `#` for separate saves per PS5 user, all guests sharing one (3.3.0). Without it every user shares one save, as before |
| `#RX_VK_MINIMAL_LOADSCREEN=1` | Remove the `#` for the minimal start-up screen: black with the game's emblem loading icon in the corner (3.3.0) |

The rest of the file is marked "tested values, don't change": the memory settings (the texture reserve, whose 2048 crashes
a base PS5, and the texture budget) and the performance settings this port's numbers were measured with.

---

## Custom implementations

Built for this port, for the base PS5. Each has a switch to turn it off. They are listed by area.

### Memory: 12 GB for the game, the driver and every texture

- **Memory guard** (`host/ps5/win32_ps5.c`). At start a 128 MB *parachute* of memory is taken and held. Under the
  texture reserve (768 MB free since 2.0), new textures are made smaller. Under 384 MB (since 2.0) the renderer enters *emergency* mode and drops textures unused for a
  few frames. If memory still runs out, the parachute is handed back at once. Under 192 MB for 2 seconds after that, or
  under 64 MB at any point, the title saves its caches and closes itself. This is the reason a memory problem ends the
  game and never takes the whole console down. (`HOS_PS5_MEM_GUARD`, `_PARACHUTE_MB`, `_MEM_LOW_MB`, `_MEM_FLOOR_MB`)
- **Swap file, the cold store** (`HOS_PS5_SWAP`, Longshot Oberon in-house). Game memory untouched for 180 s while
  comfortable (`>= 1,024 MiB` free) is written to `cache/longshot_swap.bin` and its memory given back while free memory
  is under 1,536 MiB. In 3.1.0, **pressure-tiered cold storage** (`SWAP_PRESS_TIER`) steps the age down to 90 s under
  1,024 MiB and 60 s under the 768 MiB texture reserve (pausing for 3 s on any read-back outside emergency) so cold pages
  from earlier areas reclaim promptly during the town and flute transitions without thrashing active areas. It
  releases its lock while writing (`HOS_PS5_SWAP_YIELD`).
- **Dynamic decommitted-unit trimming under pressure** (3.1.0, `KEPT_PRESSURE`, Longshot Oberon in-house). Keeps up to
  256 MiB of decommitted guest units while free memory is comfortable (`>= 1,024 MiB`), and trims down to 64 MiB under
  1,024 MiB (32 MiB under 512 MiB or emergency) in 4 → 2 → 1 MiB aligned passes so idle guest units don't starve RADV.
- **Pre-zeroed direct memory & atomic scratch mapping** (3.1.0, `PS5_ZERO_BEFORE_MAP` / `SWAP_RO_RECLAIM_NOTE`, Longshot
  Oberon in-house). Newly committed and decommitted guest units are zeroed in a private VA outside RADV's address windows
  before mapping, using atomic `MAP_FIXED` replacement so no unmapped hole or multi-thread zeroing race can fault.
- **VRAM compaction wake after purges & fast on-screen texture restoration** (3.1.0, `PS5_COMPACT_PRESS` /
  `PS5_RESTORE_VISIBLE`, Longshot Oberon in-house). Compaction tracks actual PS5 direct-memory room (`< 1,024 MiB`) and
  wakes right after area or large budget purges instead of sitting on half-empty 16 MB blocks. When memory recovers above
  `restore_room`, pressed textures currently on screen (largest first, byte-paced like `TP6` and registered in
  `tp_remaking`) restore in seconds instead of minutes, and crushed `32×32` aux (normal/roughness) maps upgrade once to
  `512×512` immediately instead of staying stuck below 1,024 MiB.
- **Zero reclaim.** Every 20 seconds, game memory that held only zeros on two looks goes back to the pool. Memory
  handed to the GPU or to file reads is never touched. In early runs it gave back about 400 MB. (`HOS_PS5_ZERO_RECLAIM`)
- **Cold-memory meter.** It measured how much game memory stays untouched for 1, 5 and 10 minutes, which is what showed
  that a swap file would pay off. (`HOS_PS5_COLD`)
- **Texture reserve and budget.** 768 MB is always kept free for the game (1 GB before 2.0), the renderer's texture budget is 1,536 MB
  (1,280 before 3.2.0), and textures are capped at 1536 texels (1024 before 3.2.0; built in since 3.3.0). Anything over
  1536 is held back in code, because 2048 once crashed the whole console. (`HOS_PS5_TEX_RESERVE_MB`, `RX_VK_VRAM_MB`, `RX_VK_TEX_MAX_DIM`)
- **Dedicated images only at about 1 MiB and up, and only while memory is short.** An "every image dedicated" experiment
  at 2 MiB and up once crashed the console into safe mode, so this rule is fixed.
- **Textures don't age in pause and menu frames.** Opening the inventory no longer evicts the world's textures, which
  removed the unpause hitch. (`RX_VK_EVICT_PAUSE_AGE`)
- **Packed shader code freed** once a program is loaded: about 100–120 MB of heap. (`RX_VK_DROP_PACKED`)
- **Depth images never filled from game memory**, which never holds their contents. One 2400×2400 shadow map upload went
  from 36 ms to nothing. (`RX_VK_DEPTH_UPLOAD`)
- **Close after shader preparation.** The translation's heap is not given back, so a start that translated shaders
  closes cleanly instead of playing on with gigabytes missing. (`RX_VK_PS5_PREPARE_STAY=1` keeps playing)
- **Zero-filled data (.bss) kept under 176 MB**, with the check at the link. Above about 188 MB the console refuses
  to start the title, and on one firmware the refusal crashed the console's system process. Large tables live on the
  heap instead. (`PS5_BSS_LIMIT_MB`)
- **Pipelines of areas left behind let go** (2.0, `RX_VK_PIPE_AREAS=3`, `0` turns it off). A new area is recognised by a
  burst of new textures after a quiet load; the pipelines of the area three areas back are destroyed once the GPU is done
  with them, and the shader modules made again for them are let go after a minute unused (`RX_VK_PR_MODULES=0` keeps
  them). Heap growth per new area ~100–130 MB → ~24 MB over a 12-area session. (Idea: me!)
- **Smaller GPU imports** (2.0, `RX_VK_IMPORT_CHUNK_MB=2`). The game's memory handed to the GPU is imported in 2 MB
  pieces instead of 16: memory pinned by imports 2.0–3.1 GB → 1.2 GB, which is what ended the blurry-market textures.
- **Less heap churn** (2.0, `RX_VK_HEAP_KEEP`, `RX_VK_HEAP_KEEP2`). zstd contexts and shader-module buffers kept per
  thread, video frames' 3 MB buffers recycled, written-page lists and the skinned-draw list reused: about 4 GB less
  allocated and freed a session, and less memory stranded inside the heap.
- **Texture eviction that follows free memory** (2.0, `RX_VK_EVICT_SLIDE`): how long unused textures are kept slides with
  free memory, capped at 64 textures / 64 MB a pass, which halved the long frames of a 180° turn.
- **Kept-ready pipelines let go under pressure** (2.0, `RX_VK_KEPT_READY_PRESSURE_MB`) and rebuilt on a worker later.
- **More texture room on the base console** (3.2.0, Longshot Oberon in-house, measured over logged PS5 runs). Textures may be
  up to 1536 texels (`RX_VK_TEX_MAX_DIM=1536`, full-size 1365×1365 terrain arrays), the texture budget is 1536 MB
  (`RX_VK_VRAM_MB`) inside a 3072 MB render pool (`HOS_PS5_RENDER_MB`), compaction starts at 384 MB
  (`RX_VK_COMPACT_MB`), cold store aims for 1024 MB free (`HOS_PS5_SWAP_WANT_MB`, so nearby textures stay in memory
  during turns) and kept-ready pipelines are let go only under 960 MB (`RX_VK_KEPT_READY_PRESSURE_MB`).
- **Longshot 4.1 memory and texture work** (3.2.0, ported from Longshot v4.1.0 / nightly-1356, as also carried by
  ProjectReLink v0.7.9.5): SIEVE texture eviction (#2810, `RX_VK_EVICT_SIEVE`), a disk cache of ASTC alpha kinds and
  shared ASTC hashing (#3259, `cache/longshot_astc_kinds.bin`), dead GPU-import reclamation (#3438, `RX_VK_DEAD_IMPORTS`),
  overlapping memory-pool lookup and tracking (#3435) and merged readback refreshes (#3494).
- **Built-in defaults** (2.0). The tested memory and performance values are set in the title itself, after
  `longshot_env.txt` is read and never over a line in it.
- **Short-lived render targets in memory of their own** (3.3.0, `RTSMALL1`, Longshot Oberon in-house). The game gives each
  character near the camera a shadow map whose size changes every frame, about 49 images made and destroyed a second.
  Made between the frame's large targets, they left gaps those couldn't use: 31 blocks (496 MB) held 198 MB of images,
  and the textures went without that ~300 MB (evicted and rebuilt all the time: the hitches). Targets under ~2 MB now go
  to 8 MB blocks of their own. On the same route, frames over 40 ms went from 7.8 to 4.8 per 5 s with the 1536-texel
  textures. (`RX_VK_TARGET_SMALL_POOL=0` turns it off)
- **1536-texel textures built in** (3.3.0): a console whose `longshot_env.txt` lacked the line ran at 1024 unnoticed;
  1536 is now the default without it. `RX_VK_TEX_MAX_DIM=1024` still lowers it.

- **Memory given back while you play** (4.0.0, `PIN1`, `HOS_PS5_PIN_COUNT=0` turns it off, Longshot Oberon in-house). Every
  piece of game memory ever read from a file or handed to the GPU stayed marked as in use for the whole session, so the cold
  store could write out less and less (87% of its chunks blocked after a while) and free memory sank with play time. Uses are now
  counted and let go. Reading cold memory back is also about four times as fast (runs of up to 2 MiB).
- **A heap of its own for large blocks** (4.0.0, `BIGHEAP1`, `HOS_PS5_BIG_HEAP=0`, Longshot Oberon in-house): blocks of 16 KB to
  1 MB no longer leave holes between small ones, and their memory goes back when it is empty.
- **Packed shader code read when needed** (4.0.0, `LAZYDISK1`, `RX_VK_LAZY_FILE=0`, Longshot Oberon in-house): about 316 MB that
  were held in memory are read from the cache file instead.
- **Textures come back after a turn** (4.0.0, `TURNKEEP1`, `SMALLBACK1`, Longshot Oberon in-house): what was just on screen is
  kept longer, and textures made small while memory was short return to full size sooner.

### GPU: RADV on Oberon

- **AMD FSR 4 on the base console** (4.6.0, `F4L1`, `RX_VK_FSR4=0` turns it off). AMD has no FSR 4 for this GPU, which has neither the matrix units nor the dot product
  instruction it is made for. What runs is FSR 4.1.2 Lite, AMD's small INT8 network, as compute shaders whose dot products are made over into plain arithmetic: the picture
  is AMD's own bit for bit. It is built into the title, takes the same depth, motion and camera jitter as FSR 3.1, and feeds frame generation as FSR 3.1 does. See
  [`third_party/fsr4_lite`](third_party/fsr4_lite/NOTICE.md).
- **HDR10 with the driver as it is** (4.6.0, `HDR1`, `HOS_PS5_HDR=0` never asks for it). The driver registers its screen buffers as 8-bit SDR ones. HDR10's are the same four
  bytes a pixel in the same tiles under another format's name, so the link puts three small functions in front of the console's video calls, which name them HDR10 (`host/ps5/hdr_ps5.c`).
  If the console refuses, the same buffers go in as SDR at once, so there is always a picture.
- **Better textures** (4.6.0, `TQ1`, `TP7`). The console's GPU can't read the game's ASTC textures, so they are encoded anew on the GPU. Solid ones went into BC1; with memory to
  spare they now go into BC7, and both encoders were rewritten, for about 60% less error on test pictures. All of a texture's levels are made side by side in one go. `RX_VK_ASTC_BC7_ROOM_MB=0`: BC1 always.
- **The missing walls** (4.6.0, `TW1`, #68, #71). 4.5.0's leaner shaders looked up the game's pointers in a table that left out four gigabytes of its addresses, and
  walls, floors and plants whose data lay there were drawn white, black or not at all. The table covers them now. Only the pipelines of the shaders concerned are built once more.
- **Pools made ahead** (4.6.0, `DP2`, `RX_VK_DESC_POOL_SPARES=0`). Walking into a busy place made up to 300 descriptor pools in a few frames, between the draws. A worker makes them ahead now.
- **Mesh shaders as compute** (`RX_VK_FORCE_MESH_FALLBACK=1`, `RX_VK_FB_MULTI=1`). PS5_Mesa describes every PS5 GPU as
  GFX10.3, but the base console has GFX10.1-style primitive shaders and no mesh shaders, so the native task/mesh path
  hangs the GPU on the first 3D frame. Task and mesh programs run as compute shaders instead. A GPU-side gate draws their
  indirect draws record by record, which brings back the GPU-culled foliage.
- **The driver's NGG geometry path off** (`RADV_DEBUG=nongg`, set on every PS5; `HOS_PS5_NGG=1` keeps it). It is the
  same mismatch: with NGG on, long passes of lit draws stalled the GPU (the village gate, the night market's pine tree)
  until the console killed the title. Off, the hang was gone and the frame rate was unchanged.
- **GPU-hang watchdog.** After 3 seconds without a finished submission the title ends itself, with a GPU state dump in
  the log. (`RX_VK_GPU_HANG_SEC=3`). This also helps by not letting the console hard crash during any GPU hangs which
  could cause irreversible system corruption (reported by a tester on the early PS5_Hookshot - a crash caused a system restore)
- **Camera-turn textures, low resolution first** (2.0, `RX_VK_TEX_FIRST_SMALL_MB=24`). Past 24 MB of new textures in one
  frame, the rest are made at 256 texels and made again at their own size once the camera settles, largest on screen
  first. Real hitches dropped by about a third.
- **The exposure meter always read on time** (2.0, `RX_VK_METER_WAIT`). With late readbacks on, the meter's result could
  be a frame old and lit surfaces (water, glass under the guide's light) flashed in long sessions.
- **Reflection cubes redrawn in rounds** (2.0, `RX_VK_CUBEMAP_ROUNDS`): the two alternating cubes no longer go stale out
  of step, which made daytime water flash.
- **Async compute frame generation** (3.1.0, `RX_VK_FG_ASYNC=1`, `AC1`, Longshot Oberon in-house). Runs AMD FSR 3.1
  frame interpolation on the PS5's dedicated async compute queue (queue family 1) alongside graphics (queue family 0),
  taking ~3–4.5 ms/frame off the graphics queue as measured then.
- **FSR 3.1 reactive mask for water & effects** (3.1.0, `RX_VK_REACTIVE` / live menu toggle, Longshot Oberon in-house).
  Generates a reactive mask for water bodies, ripples, rain, smoke, fire and sparks so FSR 3.1 keeps them crisp without
  sizzling distant terrain.
- **PS5-safe in-game settings menu & live controls** (3.1.0, Longshot Oberon in-house on top of upstream Longshot's menu).
  Opened via `Touchpad + Options`, hides PC-only and OOM/softlock-prone options, and adds live PS5 controls for Render
  scale (`1.00–0.35` in `0.05` steps), Sharpness, Reactive mask, Frame generation (`Off` / `2x`), and Game frame rate cap
  (`30 fps` / `Unlocked`), plus restart-time Output resolution that switches the PS5 HDMI display mode automatically.
- **60 fps Load / Save / Autosave pickers & start-menu occlusion guard** (3.1.0, `MC1/G8` + `OCM1`, Longshot Oberon
  in-house). Runs the save/load/autosave pickers at native 60 fps under `HOS_MENU_60=1` and keeps occlusion queries armed
  across start-menu exits so world geometry never briefly unloads.
- **Refreshed console PGO profile** (3.1.0, `ps5/profiles/vk.profdata`, Longshot Oberon in-house). Re-recorded on a base
  PS5 for 3.1.0; updated profile-generation steps are in [PGO_AND_THINLTO.md](PGO_AND_THINLTO.md).
- **The ranch grass kept** (3.2.0, `LL1`, Longshot Oberon in-house). The mesh fallback's record buffer is 96 MB
  instead of 64: dense grass filled it in the colour pass, so blades drawn in depth were dropped in colour and showed
  the sky (white clumps in the horse's cutscene). Only the fallback programs are translated again; the rest of a prepared
  cache stays (`ps5/shader_stamp_pin.txt`).
- **Characters wait for their pipeline** (3.2.0, `RX_VK_CHAR_PIPE_SKIP=0`, Longshot Oberon in-house): a skinned draw is
  no longer skipped while its shader compiles, which flashed the hero white/cyan on entering water. Plus a missing compute
  barrier in the mesh-fallback indirect conversion.
- **Rain kept under FSR 3.1** (3.3.0, `REACTIVE5`, `RX_VK_REACTIVE_DETAIL`, Longshot Oberon in-house). The reactive mask
  gives thin streaks that stand above their surroundings (rain, sparks) a strength of their own (30 built in), so FSR no
  longer averages the graveyard's rain away. Broad layers (mist, water's surface, distant haze) keep the plain mask, so
  nothing far away warps.
- **Frame generation's fade model only for fades that move** (3.3.0, `FL3`, Longshot Oberon in-house). A dim that holds,
  like the old temple text box's spotlight, is no longer taken for a fade: the made frames' light shafts and walls
  flickered at 30 Hz while the box was up. Fades that move (a skipped cutscene, an area's fade) keep it.
- **FSR 3.1 without its jitter** (3.3.0, `RX_VK_FSR_JITTER=0` in the shipped `longshot_env.txt`). Some of the game's effect layers (the hall of light's platform glow, the shine on water) are
  drawn without the scene's jitter, and FSR dropped them for a frame several times a second. Edges are a touch less smoothed; Sharpness covers the softness.

- **Lossless close-up and crawl hole fix** (4.0.2, `JL1`, `RX_VK_LOSSLESS_TRUST=0` turns it off, Longshot Oberon in-house): the
  game fades out what comes close to the camera but keeps it in its depth and motion; the guide now checks that motion against
  the pictures before using it. See [LOSSLESS.MD](LOSSLESS.MD#ghosting-and-judder).
- **Less input delay with frame generation** (4.0.2, `QL1`, `RX_VK_ANTILAG_QUEUE` and `HOS_VI_SCREEN_RATE=0`, Longshot Oberon
  in-house): the 30 and 60 caps follow the screen's 59.94 Hz, and the swapchain no longer holds frames waiting to be shown.
- **A count draw of zero draws nothing** (4.0.2, `UP4244`, from upstream #4244, `RX_VK_COUNT_ZERO=0` turns it off).
- **Lossless Scaling 3.3 and its LSFG 4** (4.0.1, `LSG6`, `RX_VK_LOSSLESS_VERSION=3` keeps 3.1 with the new DLL, Longshot Oberon
  in-house): the new DLL carries its shaders only as Direct3D bytecode, so the title translates them on the console. See
  [LOSSLESS.MD](LOSSLESS.MD#lsfg-4-lossless-scaling-33).
- **Lossless Scaling frame generation** (4.0.0, `LSG1` to `LSG5`, Longshot Oberon in-house, after lsfg-vk). See
  [Lossless frame generation](#lossless-frame-generation) and [LOSSLESS.MD](LOSSLESS.MD).
- **The frozen water town** (4.0.0, `FBRUN1`, `RX_VK_FEEDBACK_RUNS=0`, Longshot Oberon in-house): its snow is drawn in long
  runs that read the picture they write, and each draw got a pass of its own. Such runs now stay in one pass, and the mesh
  fallback's draws go in batches (`FBATCH1` to `FBATCH3`, after Longshot #3490): GPU 42–47 → about 14 ms a frame.
- **The ice cave flicker** (4.0.0, `BANKCACHE1`, Longshot Oberon in-house): a shader could be handed old words of a cached uniform
  bank, so the icicles lost their light every other frame.
- **Fades to black and Game Over under frame generation** (4.0.0, `FL4`, `FL5`, Longshot Oberon in-house): no white dots, outlines
  or flashing.

### CPU: the replay and the game's threads

- **Native thread-local storage** for the runtime and the renderer. The SDK's compiler wrapper emulates TLS, which made
  every access a library call. With native TLS each access is one load. It needed its own linker layout, because the
  console's loader rejects 64-byte TLS alignment. (`PS5_NATIVE_TLS`)
- **Native 60** (4.5.0, `RX_VK_TURBO=1`, Longshot Oberon in-house). The game and the renderer work on two frames at once, in the order the console itself does it, each on cores of its own. A draw that is much like
  the last one goes a short way, what the next draws need is fetched ahead, the GPU's passes keep its caches, and frames are handed to the screen by a thread of their own. About 4.4 µs a draw now, from 8.4 in 3.0.0.
  Each part has an off switch in `longshot_env.txt`.
- **Renderer profile-guided optimisation for the console** (`PS5_VK_PGO`). A counting build writes its profile on the
  console (`host/pgo_rt.c`), and the release build is optimised with it: replay 11.2–11.6 → 10.7 µs a draw when it came in. The profile
  ships in `ps5/profiles/vk_render.profdata`.
- **ThinLTO for the renderer** (`PS5_VK_LTO=thin`): 10.7 → 10.1 µs a draw then.
- **The 4,157 hottest game functions at -O2** (Longshot's list of 680, and what a console run showed beside them), split into 16 pieces so they compile in parallel.
- **Native floating point for the game's code** (2.0, `RX_FP_NATIVE=2` at build time since 4.5.0, `recomp/fp_native.py`): the lifted
  code's floats are the host's, without the FPSR bookkeeping the game never reads. The game's CPU stopped setting the
  frame rate.
- **The game's hot code built with the console profile too** (2.0, `PS5_PGO`): one recording on the console serves the
  game's hot chunks and the renderer (`ps5/profiles/vk.profdata`; the renderer has one of its own since 4.5.0).
- **Crash guards in the game's actor jobs** (2.0, `recomp/game_patches.py`): empty entries in the actor job lists are skipped
  instead of followed, which ended a crash on entering busy areas without slowing the game's threads.
- **Locked 30, paced like a console** (the menu's frame rate cap). The game steps exactly 1/30 s each frame, and the PS5's
  video output shows each frame for two vblanks through PS5_Mesa's flip-rate call. Movies keep their own rate.
- **Leaner replay** (3.2.0, ported from Longshot v4.1.0 / nightly-1356): lean descriptor pushes and bulk push-constant
  stores (#3048, #3328), a fast texture B-tree lookup (#3001), occlusion reports listed at submit time (#3493) and
  retired render targets cleaned up by the recorder (#3328).
- **Cheaper uniform and write-back lookups** (3.3.0, ported from Longshot #2899 and #2952): eight uniform-buffer gaps kept
  a thread instead of one (`RX_VK_UB_GAP8`), and a lock-free first check of the GPU-written pages
  (`RX_VK_WB_LEARN_FAST`). Same answers, less work a draw.
- **Movies decoded ahead** (3.3.0, `VAHEAD1`, `HOS_VIDEO_AHEAD`, Longshot Oberon in-house). The AV1 pictures were decoded
  on the game's movie thread when it asked for one, so a slow picture (a cut, a fast pan) stopped the movie on it: the
  title screen's ride stuttered at the same places every time. A thread of the decoder's own now keeps up to 8 pictures
  ready (`HOS_VIDEO_AHEAD=0`: as before). The opening movie: 0 pictures skipped, the longest gap 39 ms.
- **Adult forest maze sound crash** (3.2.0, Longshot #3474, `HOS_SOUND_QUEUE_LOCK`): the game's sound-stop queue is
  locked, so bursts of stopped sounds no longer corrupt its free list.
- **Memory compares 32 bytes at a time** (4.0.1, `FM1`, `HOS_FAST_MEMCMP=0` turns it off, after PS5_Mariachii): the C library's
  `memcmp` and `bcmp` on the console compared a byte at a time; the renderer compares a lot of state with them.
- **A thread of its own for GPU submits** (4.0.0, `SUBQ1`, `RX_VK_SUBMIT_THREAD=0`, Longshot Oberon in-house). The driver's submit
  call does not return while the GPU is busy, and the renderer waited behind it for 3–10 ms a frame in heavy scenes. It no longer does.
- **Pipelines kept** (4.0.0, `PIPEKEEP1`, `WAITK1`, `VSTAND1`, Longshot Oberon in-house): pipelines of an area are no longer thrown
  away and built again on returning to it, which was the largest cause of stutters in the open field. The ones draws waited for are
  remembered for the next start.
- **Cheaper texture updates and camera turns** (4.0.0, `PARTUP1`, `COLDRUN1`, Longshot Oberon in-house): only the changed rows of a
  large texture are uploaded, and the open field's 40 MB ground set takes 4–10 ms instead of 25–28 on a turn.
- **From Longshot's nightlies up to 1648** (4.0.0): part length by how far the GPU is behind (#3903), plainer recorder packets and a
  capped render target pool (#4025), character shadow maps that keep their image (#2895).
- **Quiet log** (`HOS_KLOG=0`): only errors and crash lines go out.
- **Game-file dump for data research** (`HOS_FS_DUMP`). It made the shadow and saturation mods possible.

- **The GPU's progress counted right** (4.6.0, `SEQ1`, `HOS_PS5_SEQ=0`). The driver works out how far the GPU is from two numbers, and read them in the wrong order. A thread
  paused between the two made the count jump to a huge value for the rest of the run: everything counted as finished at once, and memory was reused while the GPU still read it. Single
  flashing frames, a HUD gone for a frame, judder and some crashes came from that.
- **One thread counts the free memory** (4.6.0, `ROOM1`, `ROOM2`, #73). Finding out how much memory is free means walking the console's whole memory map, and the render thread did it four times a
  second. The memory guard's thread does it now, away from the renderer's cores, and what is taken in between counts at once: an area's first frames used to take 400 MB before anybody looked again.

### Picture, sound and DualSense

- **The controller's speaker** (4.6.0, `SPK1`, #55). A port of [@chulinx](https://github.com/chulinx)'s
  [branch](https://github.com/chulinx/longshot-oberon/tree/feat/ps5-dualsense-speaker), after upstream Longshot's controller-speaker mod: the sounds are told apart by their
  checksums, mixed on their own and played through the console's port for the pad. By the menu, live.
- **HD rumble, light bar and triggers** (4.6.0, `HAP1`, `host/ps5/pad_feel.c`, Longshot Oberon in-house). The vibration is played as sound through the console's vibration port, one
  channel a hand, with the strengths' curve of [RenHDrum](https://github.com/trzz1214/RenHDrum); the triggers read what the hero is doing where
  [Pulse of Time](https://github.com/Balemuni/pulse-of-time) finds it.
- **The sky fix.** New half-screen depth images start at "far" (1.0) instead of 0.0, so the open field clouds no longer
  drop out for single frames and  they no longer flash.
- **Depth-comparison dummy.** Empty shadow-map slots read as lit, not black: correct shading where the game binds none.
- **Native 5.1 surround sound** (3.1.0, by [@mtp-24](https://github.com/mtp-24)). Opens the PS5's 8-channel `sceAudioOut`
  port when 5.1 is selected (`Speaker layout` in the in-game menu or `HOS_AUDIO_CHANNELS=6`), with automatic downmix to
  stereo if the console refuses the 8-channel port or Stereo is chosen.
- **DualSense gyro for motion controls** (3.1.0, ported from [@morpheus302](https://github.com/morpheus302)'s
  [PS5_Grapnel](https://github.com/morpheus302/PS5_Grapnel/blob/v0.2.1/host/posix/hos_sdl_ps5.c)). Slingshot and bow
  motion aiming via `hos_sdl_pad_has_sensor`, `hos_sdl_pad_sensor_enable` and `hos_sdl_pad_sensor` on
  `scePadSetMotionSensorState` (`HOS_PS5_MOTION=0` turns it off).
- **DualSense microphone for the flute** (3.1.0, ported from [@morpheus302](https://github.com/morpheus302)'s
  [PS5_Grapnel](https://github.com/morpheus302/PS5_Grapnel/blob/v0.2.1/host/posix/ps5_mic.h), using
  [@mihawk-99](https://github.com/mihawk-99)'s `PS5_RetroArch` method). `hos_sdl_mic_*` on `sceAudioIn` (player 1's port,
  background capture thread, mute and silence states honoured, toggled from Audio → Microphone). Your voice never leaves
  the console.
- **Cutscenes follow their movie** (3.2.0, `MS1`, `HOS_MOVIE_SYNC`, Longshot Oberon in-house; reported by
  [@thisisdeta](https://github.com/thisisdeta), #24). When the AV1 decoder drops pictures to keep up, the cutscene's frame
  count now follows the picture on screen and reaches the movie's last frame, so the ending goes on to "The End" and the
  villain cutscene stays in step. `HOS_MOVIE_SYNC=0` turns it off.
- **Gyro aiming, Longshot's decomposition** (3.2.0, Longshot #2558): heading and tilt are taken apart and filtered
  (`HOS_MOTION_TAU`), so aiming no longer drifts diagonal.
- **PS5 touchpad prompts** (3.3.0, reported by [@valerian-constantin](https://github.com/valerian-constantin) and
  [@bluegaterune](https://github.com/bluegaterune)). The game's Minus prompts (the Threads of Time and others) show the
  touchpad, not the Create button, and the Basic Controls page draws its touchpad, d-pad and L/R lines on the right
  parts of the PS5 controller.
- **Chinese, Japanese and Korean in the settings menu** (3.3.0, reported by [@Master-Leee](https://github.com/Master-Leee)):
  Noto Sans CJK (OFL 1.1, `title/fonts/`), loaded only for the language in use, and for the names in the language rows as you get to them.
- **Separate saves per PS5 user** (3.3.0, opt-in, suggested by [@novais1st](https://github.com/novais1st)):
  `HOS_PS5_SAVE_PER_USER=1` gives each console user saves of their own and all guests one shared save; the saves from
  before go to the first user to start with it on. Off, every user shares one save, as before.
- **Minimal start-up screen** (3.3.0, opt-in, `RX_VK_MINIMAL_LOADSCREEN=1`): the shader and pipeline start-up screen as
  black with the game's own emblem loading icon in the corner, like a console title. The icon is made from your game
  file by the builder (`recomp/loading_icon.py` → `loading_icon.bin`) and never shipped.
- **Black props fixed.** The shader translator's guest page table now starts at the PS5 heap's address (16 GB), so the
  black boxes and props and the missing grass are gone.

### The builder

- `build.sh` and the bundled `deps/`. A self-contained clang/lld 18, Python 3.12 with the build's packages, and every
  PS5 library prebuilt, so a build needs nothing from the PC but bash and coreutils.
- It can check the game file (title, update and the hash of every file it reads; skipped by default since 3.0, see
  [What you need](#what-you-need)) and lifts the game with Longshot's hot list. It makes the shader list and
  the PS5 button prompts from the game's own files, builds with the console profile and ThinLTO, and lays out the title
  with the shipped settings and mods.
- Checked against the development build: from the same `.nup`, the builder produces identical game code, an identical
  shader list and identical prompts.
- **`build.cmd`, the Windows builder** (2.0): the same steps in Python (`ps5/win_build.py`, `ps5/tools/link.py`) with the
  Windows tools in `deps/windows/`. Builds are reproducible: source paths are relative to the tree, `__FILE__` is mapped,
  so Windows and Linux builds from the same zip make a byte-identical `eboot.bin` (checked for 2.0, every one of its 502 objects).
- **A faster start with the shaders ready** (3.2.0, by [@feliperugai](https://github.com/feliperugai), #26). The
  pipeline notes are read with positioned reads instead of ~117,000 seeks, and the bar moves on these starts:
  "Loading pipelines" 24 s at 0% → 12.7 s.
- **macOS builder** (3.2.0, by [@yimengfan](https://github.com/yimengfan), #28; untested by me). `build.sh` runs on
  Apple Silicon macOS with Homebrew's LLVM/LLD; see [Build on macOS](#build-on-macos).
- **The shipped `longshot_env.txt` on every build** (3.3.0): `build.sh` kept an existing one in `dist/`, so new
  defaults never reached it (`longshot_env.previous.txt` keeps the one it replaces). `build.cmd` always did.
- **Building over an old folder** (4.6.0, `SF1`, #63). The builder compiled every source file it found, also the ones an older release had left in the folder, and stopped at `host/oot_state_tap.c`. The folders name their files now
  (`sources.txt`), and what is not named is left alone. Checked over each of the 17 releases before this one: always the same list of files to build.
- **The game file found for you** (2.0): the `.nup` beside `build.sh` / `build.cmd` when none is named, and on the
  console `game.nup` in the title folder itself, besides PS5_Lichii's folders and `HOS_PS5_NUP`.

---

## My own manual fixes and tests

Everything here was found and confirmed by me playing on a base PS5 with a kernel log (klog) running: more than 150 logged runs.
Each change was TESTED AND FIXED on its own, with a backup and an off switch, and the logs are the evidence.

| Problem | What was seen | Cause | Fix |
|---|---|---|---|
| GPU hang on the first 3D frame | Black screen, console GPU reset | Native mesh shaders on a GPU without them (see above) | Mesh programs as compute (`RX_VK_FORCE_MESH_FALLBACK`) |
| Out of memory at the first area change | Opening the door to the first forest: free memory hit 5 MB, GPU protection fault, the system UI restarted | 7–8 GB of game memory plus the driver's buffers plus textures over 12 GB | Memory guard, zero reclaim, texture reserve, compaction with 16 MB image blocks |
| Whole-console crash | The console restarted | `RX_VK_TEX_MAX_DIM=2048` | Texture size capped in code: 1024, then 1536 since 3.2.0 (built in since 3.3.0); never over 1536 |
| Console into safe mode | Needed a system reinstall | Every image of 2 MiB and up given dedicated memory | ~1 MiB rule, only while memory is short |
| Black props, black boxes, missing grass | All over the world | Every pointer the shaders loaded from a game pool read 0: the translator's page table covered 64 GB and 508 GB, the PS5 heap is at 16 GB | Page table window at the heap's address (found by translating the programs offline and reading their SPIR-V) |
| Voices missing | Narration and voice lines silent | Romfs paths with `//` | Longshot #1346 |
| Title refused to start, console system process crashed | "Not enough flexible memory to load executable" | .bss over the console's flexible memory | Tables to the heap, 176 MB check at the link |
| Clouds flashing in the open field | Clouds gone for single frames | Recreated half-size depth images started at 0.0, so the clouds failed their depth test | The sky fix (see above). It took 30+ test runs: every other rule tried either whitened the world or broke after the old temple |
| White world frames | Single white frames, worst in the market | An experimental second read of the game's render conditions | That experiment switched off for good |
| The old temple light rays flashing | The rays flickered | An exposure-meter reading that came back zero reused a stale result | That hold switched off |
| GPU hang on lit draws | Freeze, then the title killed: the village gate route and the night market's pine tree | RADV's NGG geometry path on GC 10.1.3 | NGG off. Ruled out on the way, one run each: resolution, the breakable crates, cold store, VRAM compaction, texture eviction, the light-list loop, memory, occlusion queries, draw state, vertex data, any single program, shader loops, primitive binning |
| The game stops before "The End" (3.2.0) | After the credits, the grown hero alone in an empty scene; the villain cutscene out of step (#24, @thisisdeta) | The movie decoder dropped 102 of the last movie's 7,343 pictures to keep up, the cutscene's 7,343-frame timeline never caught up and never reached its last frame | The cutscene's frame count follows the picture shown (`MS1`) |
| White grass in the horse's cutscene at the ranch (3.2.0) | White/cyan clumps where grass should be | The mesh fallback's 64 MB record buffer filled in the colour pass of dense grass: blades written to depth were dropped in colour and the sky showed through | 96 MB buffer, only the fallback shaders translated again (`LL1`). Ruled out first: depth bias, LOD, foliage, mods, culling and barrier switches |
| A wall lighting up as you approach | One building lit far too bright | The lit shaders' local-light list held up to ~24,000 lights a cell | First held by `RX_VK_LIGHT_CAP`, which made water flash in long sessions; no longer seen with the later fixes, the cap off (`0`) |
| Camera-turn hitches | 30–100 ms frames when turning | Hundreds of textures uploaded in one frame | Layer-batched uploads, ASTC read in place (2.6 GB not copied a session), the upload budget, the ASTC decoder with LDS scratch |
| Unpause hitch | A stall after the inventory | Textures evicted as "unused" during the pause | Pause frames don't age textures |
| Docked 1080p in the market | Two memory emergencies | 130–450 MB more for the renderer at native 1080p | Since 3.0 the shipped setup is docked 1080p with the 3D at 0.9 (1746×982) upscaled by FSR 3.1, for much less memory; native 1440p costs another ~500 MB |
| Slow frames from the present | ~3 ms waiting on the present's copy | A submission of its own | The present's copy merged into the frame's last submission |
| Crash entering the town | A crash on the area's entry, in the game's actor jobs | An empty entry in an actor job list, followed | Empty entries skipped (2.0, the crash guards) |
| Water and glass flashing in long sessions | A light flash on reflective surfaces, also lit by the guide | The exposure meter's readback read a frame late | The meter always waits (2.0) |
| Daytime water flashing | Water flashed on some turns | The two alternating reflection cubes stale out of step | Cube faces redrawn in rounds (2.0) |
| Blurry market textures | Thousands of textures made small a session | 2–3 GB of game memory pinned by GPU imports | 2 MB import pieces (2.0): 2 a session |
| Heap growing with every area | ~100–130 MB more per new area | Pipelines and shader modules of every area visited kept | Areas left behind let go (2.0) |
| Neighbouring-area preload loop | A reload loop at the canyon gate | The preloaded neighbour's choice flickering | Longshot #1814 / #1870 and ReLink's "hold only a flip back" rule |
| Hitches with 1536-texel textures (3.3.0) | ~8 frames over 40 ms every 5 s, textures evicted and rebuilt all the time | Short-lived render targets fragmented their 32 MB blocks: 496 MB of blocks for 198 MB of images | Small targets in blocks of their own (`RTSMALL1`): 4.8 per 5 s |
| Title screen movie stuttering (3.3.0) | The ride across the open field stopped at the same places every time | The AV1 decode ran on the game's movie thread, a slow picture held it | Pictures decoded ahead on a thread of their own (`VAHEAD1`) |
| Rain fading under FSR (3.3.0) | The graveyard's rain gone while the camera held still | Thin streaks gave a reactive mask of only 0.02–0.04 | A boost for thin streaks (`REACTIVE5`) |
| The old temple text box flicker (3.3.0) | Light shafts and walls switching brightness every other frame | Frame generation's fade model applied to the box's uneven spotlight | Only fades that move use it (`FL3`) |
| The hall of light water and platform flicker (3.3.0) | A glow layer gone every 3, 3, 4 frames | FSR 3.1's 10-step jitter: effect layers without the scene's jitter dropped in 3 of its steps | `RX_VK_FSR_JITTER=0`. Ruled out first: frame generation, the reactive mask, occlusion queries, the reflection cube, late light records, 30 vs 60 fps |
| Lossless jelly up close and in crawl holes (4.0.2) | Shards and wobble on the walls near the camera, also near the hero's head | The game fades what is close to the camera out of the picture but not out of its depth and motion, and the guide moved the visible stone by them | The guide checks the game's motion against both pictures first (`JL1`) |
| Input delay with frame generation (4.0.2) | Frame generation felt late | The 30 cap ran a thousandth faster than the 59.94 Hz screen: the swapchain stayed full, each frame 2–3 refreshes behind | Caps at the screen's rate, presents wait for room (`QL1`) |
| Inventory editor not updating (4.0.1) | Unlock, relock and amounts shown only after closing and reopening the menu; an amount moved by one whatever the presses | Every edit went into one slot the game takes once a frame | Edits queued and the card updated at once (`INV2`) |
| Frozen water town at 16 fps (4.0.0, #47) | GPU at 42–47 ms a frame, 290–510 passes | The snow's draws each read the target they write, and each got a pass of its own | Such runs kept in one pass (`FBRUN1`), the mesh fallback in batches: about 30 fps, GPU about 14 ms |
| Icicles flickering in the ice cave (4.0.0, #47) | The icicles dark every other frame, also without frame generation | A cached uniform bank marked as checked although only its first part was: the icicles read another draw's light data | The cache remembers how much was compared (`BANKCACHE1`). Ruled out first: the light tables, culling, late readbacks, occlusion queries, barriers |
| Memory shrinking over a session (4.0.0, #45) | Free memory from about 1.5 GB to 630–900 MB, then blurry ground and hitches | Memory read from files or handed to the GPU stayed marked as in use for good | Uses counted and let go (`PIN1`), large blocks in a heap of their own |
| Below 30 in busy places (4.0.0) | 3–10 ms a frame lost while the GPU was not late | The driver's submit call blocks while the GPU works, and the renderer held a lock over it | Submits on their own thread (`SUBQ1`) |
| The hero see-through in 180° turns with Lossless (4.0.0) | the hero transparent, doubled, his shield juddering for a few frames | The picture moves too far between two frames to be followed | Those frames made from the game's motion and depth (`LSG5`) |
| Walls and floors white, black or missing (4.6.0, #68, #71) | Dungeon walls gone, with 4.5.0's leaner shaders on | The leaner shaders' check for the game's pointers was four gigabytes short, and what lay beyond was read as zeros | The second window of addresses added (`TW1`). Ruled out: the copies the console's order binds (a watch for exactly that never saw one) |
| Short stalls in busy places (while testing 4.6.0) | 57 to 58 fps where 60 held before, up to 8 ms at a time | The memory guard's thread went before the game's at every look, a game thread moved to the recorder's core, and the recorder waited for it: 226 times in 9 minutes | The guard on cores of its own, ahead only while memory is short (`ROOM2`) |
| Single flashing frames, judder, crashes (4.6.0) | A frame of the wrong picture or without the HUD now and then, the picture shaking, a crash after minutes | The driver read the two numbers its count of the GPU's progress comes from in the wrong order. A thread paused between them broke the count for the rest of the run, and memory was used again while the GPU still read it | The numbers read in the right order (`SEQ1`) |
| The title closing on an area change (4.6.0, #73) | Closed at 60 MB free while an area loaded | The free memory was up to a quarter of a second old, and the guard gave up at the same look at which its reserve would have saved it | What is taken counts at once, and the reserve goes first (`ROOM1`, `GUARD2`) |

Also measured and dropped, so nobody has to try them again: keeping textures longer (no gain at 4.0; since 4.6.0 they stay longer only while memory is free), tiered texture shrinking
(memory emergencies), a CPU core mask (9% slower), a descriptor fast path (not worth it).

---

## Build from source

The [release zip](#build-the-title) is this repository plus `deps/`. The build steps for every system are also in
[HOW_TO_BUILD.md](HOW_TO_BUILD.md). To build from a clone instead:

```bash
git clone https://github.com/rimidalv333/longshot-oberon.git
cd longshot-oberon
# take deps/ from the release zip of the same version (it holds the Linux and the Windows tools):
unzip -q ../longshot-oberon-4.6.0.zip 'longshot_oberon/deps/*' -d /tmp/lo && mv /tmp/lo/longshot_oberon/deps .
bash build.sh /path/to/game.nup    # or, on Windows, build.cmd
```

What `build.sh` runs, step by step, if you want to do it by hand (from the repository root, with
`deps/llvm/bin` and `deps/python/bin` first in `PATH`):

```bash
ulimit -s unlimited
export PS5_CLANG=$PWD/deps/llvm/bin/clang LLVM_CONFIG=$PWD/deps/llvm/bin/llvm-config \
       PS5_PAYLOAD_SDK=$PWD/deps/ps5-payload-sdk PS5_VULKAN=$PWD/deps/PS5_Vulkan \
       PS5_DEPS=$PWD/deps
# 1. the game's program out of the .nup, lifted to C with Longshot's hot list
python3 -I recomp/nup.py game.nup --only exefs --extract work/game
export RX_FP_NATIVE=2 GAME_LIFT_FAST=1
GAME_WORK=$PWD/work/lift A64_HOT_FUNCS=$PWD/ps5/profiles/hot_funcs_longshot_v4.txt A64_HOT_CHUNK=1 \
  python3 -I -X utf8 recomp/lift.py --standalone --write --exefs work/game/exefs --work work/lift
python3 -I recomp/split_hot.py work/lift/sa/gen 16
python3 -s -E recomp/game_patches.py work/lift/sa/gen
# 2. the shader list and the button prompts, from the game's files
python3 -I recomp/nup.py game.nup --only romfs --extract work/rx \
  --romfs-parts "Shader/,Layout2Shader/,Lib/,Movie/Ndve/,Effect/,Pack/ZsDic.pack.zs,System/Resource/,UI/Layout2Archive/,Font2/"
python3 -I recomp/shader_census.py work/rx/romfs --out longshot_shaders.bin
python3 -I recomp/prompt_assets.py --romfs work/rx/romfs --out prompts
python3 -I -X utf8 recomp/loading_icon.py --romfs work/rx/romfs --out loading_icon.bin   # the opt-in start-up screen's icon
# 3. compile and link: native floats for the game's code, the console profile and ThinLTO
PS5_PGO=$PWD/ps5/profiles/vk.profdata PS5_VK_PGO=$PWD/ps5/profiles/vk_render.profdata PS5_VK_LTO=thin \
  python3 -I ps5/build.py --jobs 4
```

Then copy `longshot_shaders.bin`, `prompts/`, `loading_icon.bin` and the contents of `title/` into `dist/PPSA93339/`.

**Where things are**

| Path | What |
|---|---|
| `host/` | The runtime that stands in for the Switch's OS and SDK; `host/ps5/` is the PS5 layer (memory guard, swap file, romfs from the `.nup`) |
| `gpu/vk/` | The Vulkan renderer and Eden's shader recompiler |
| `recomp/`, `third_party/a64-kit/` | The lifter, the patches applied to the lifted game, the `.nup` reader, the shader list and prompt tools |
| `ps5/` | The PS5 build (`build.py`), link (`tools/link.sh`; `tools/link.py` on Windows), the Windows builder's steps (`win_build.py`), title metadata and icon (`sce_sys/`), the console profile and hot list (`profiles/`) |
| `build.sh`, `build.cmd` | The builders, Linux/WSL and Windows, from the same release folder |
| `title/` | The settings and mods that ship in the title folder |

**Rules for changes**
- Don't change the *stamped* files (`gpu/vk/vk_shader.cpp`, `vk_bank.cpp`, `vk_state.h`, `gpu/vk/eden/`, `sirit/`,
  `compat/`) unless you mean to. Any change to them makes every console translate all its shaders again. (THIS CAN TAKE 1.5H AGAIN)
  The build prints the stamp.
- A new source file in `host/`, `host/ps5/` or `gpu/vk/` goes into that folder's `sources.txt` too (`python3 recomp/source_files.py --write` does it).
- Nothing that raises memory use goes in without a guard that backs off under the texture reserve.

---

## Credits

**This port** by [vladimir (rimidalv333)](https://github.com/rimidalv333) - developed with the help of Claude (Anthropic) & Neon (Gemini).

**Upstream and the projects ported from**

| Project | By | What was taken and how it was used |
|---|---|---|
| [Longshot](https://git.magicbean.dev/MagicBeanDev/Longshot) | MagicBeanDev and contributors | The base: renderer, runtime and lifter, merged at v3.0.0-rc.4 (`53f96d78`). Ported by hand since, through rc.6–rc.8, v3.0.0, v3.1, v3.2.0 and the nightlies up to nightly-805: #341, #391, #446, #472, #637, #903, #910, #923, #924, #936, #943, #952, #977, #1031, #1091, #1150, #1158, #1162, #1167, #1188, #1209, #1220, #1222, #1235, #1241–#1244, #1248, #1250, #1251, #1255, #1256, #1346, #1402, #1418, #1422, #1462, #1478, #1484, #1553, #1555, #1564, #1594, #1603, #1617, #1632, #1635, #1662, #1663, #1683, #1763, #1781, #1814, #1828, #1844, #1866, #1870, #2015, #2194, #2258, #2343, #2366; in 2.0: the exact ASTC decoder (#2314), the heap retry handing a full model heap's build to its parent (#2452), the static shadow map at reduced size (#1367, 75% on the PS5), command recordings handed over instead of copied (#1780), replay progress from the last timeline read (#1994), the background-bank throttle (#1642, included, off by default), and BC1 for finer opaque ASTC after #521's approach; in 3.2.0, from v4.1.0 / nightly-1356: #2558, #2810, #3001, #3048, #3259, #3328, #3435, #3438, #3474, #3493, #3494; in 3.3.0: #2899, #2952; in 4.0.0, from the nightlies up to 1648: #2895, #3374, #3490, #3664 (own version), #3903, #4025. Also its hot-function list, its button-prompt generator, and its Steam Deck findings (late readbacks, #238) |
| [Hookshot](https://git.notrexed.dev/Hookshot/Hookshot) | NotRexed and contributors | Longshot's own upstream; the a64-kit lifter and runtime (TOTKPort). The OptimizeChangeBank heap retry (`55d68e8cd6`, `65c1998222`) |
| [PS5_Hookshot](https://github.com/mihawk-99/PS5_Hookshot) | Mihawk-99 | The starting point: the first PS5 Hookshot release (`ps5-v0.1.0-beta.2`) and its PS5 build and link |
| [PS5_Longshot](https://github.com/heydemoura/PS5_Longshot) | heydemoura and contributors; mutex index idea by iaminto (ProsperoHookshot) | Mutex index lookup (PR #75, `HOS_MUTEX_IX` in `host/nn_os_sync.c`, after iaminto's ProsperoHookshot `3ed454af`) |
| [PS5_Grapnel](https://github.com/morpheus302/PS5_Grapnel/tree/v0.2.1) | [@morpheus302](https://github.com/morpheus302); mic `sceAudioIn` method by [@mihawk-99](https://github.com/mihawk-99) (`PS5_RetroArch`) | DualSense gyro motion controls (`hos_sdl_pad_has_sensor`, `hos_sdl_pad_sensor_enable`, `hos_sdl_pad_sensor` via `scePadSetMotionSensorState`, `host/posix/hos_sdl_ps5.c`) and DualSense microphone (`hos_sdl_mic_*` via `sceAudioIn`, `host/posix/ps5_mic.h`) |
| macOS builder | [@yimengfan](https://github.com/yimengfan) | `build.sh` on Apple Silicon macOS: Homebrew LLVM/LLD, BSD tools, per-platform helper rebuilds (#28) |
| Start-up loading | [@feliperugai](https://github.com/feliperugai) | Positioned reads of the pipeline notes and a moving bar on starts with the shaders ready (#26) |
| Reports and suggestions for 3.3.0 | [@valerian-constantin](https://github.com/valerian-constantin), [@bluegaterune](https://github.com/bluegaterune), [@Master-Leee](https://github.com/Master-Leee), [@novais1st](https://github.com/novais1st) | The touchpad prompts, the Basic Controls page, the CJK menu fonts and separate saves per user; see [CONTRIBUTORS.md](CONTRIBUTORS.md) |
| Reports and suggestions for 4.6.0 | [@jacks2k](https://github.com/jacks2k), [@ATLASHUB05](https://github.com/ATLASHUB05), [@RocketMandrake](https://github.com/RocketMandrake), [@cualquiercosa327](https://github.com/cualquiercosa327), [@Master-Leee](https://github.com/Master-Leee) | The flat-walls report (#68), the area-change memory guard diagnosis (#73), and the DualSense speaker, HD rumble, light bar and trigger requests (#21, #55); see [CONTRIBUTORS.md](CONTRIBUTORS.md) |
| [dpatzos' fork](https://github.com/dpatzos/longshot-oberon) | [@dpatzos](https://github.com/dpatzos) | The idea of a larger memo for the blocks a frame binds as copies (`gpu/vk/vk_memory.cpp`) |
| HDR10 on the PS5 | [KrisEnigma](https://github.com/KrisEnigma), punktfunk | The HDR10 pixel format's code and the title attribute (PS5_Mesa, branch `hdr10`); how the display's answer is read (`client-ps5`) |
| FSR 4 Lite outside Windows | [bbport](https://github.com/deadinside28/bloodborne_pc) (deadinside28), [FSR-4.1.1-linux](https://github.com/johnpanos/FSR-4.1.1-linux) (johnpanos), [beamng-fsr4-linux](https://github.com/Mob1K7105/beamng-fsr4-linux) (Mob1K7105), [ps5-vicefx](https://github.com/windystrife/ps5-vicefx) (windystrife) | The capture and translation of AMD's programs, and the code that runs them, which `gpu/vk/vk_fsr4_lite.cpp` is after; the last one showed that FSR 4 Lite works on a base PS5 |
| Controller speaker (PS5) | [@chulinx](https://github.com/chulinx) | The port of upstream's controller-speaker mod to the console's pad port (`248b3f6`) |
| [RenHDrum](https://github.com/trzz1214/RenHDrum) | Three-Dola | MIT. HD Rumble by RenHDrum: the strengths' curve, the time the tones take to follow and the ceiling that spares the voice coils |
| [Pulse of Time](https://github.com/Balemuni/pulse-of-time) | Balemuni | GPL-3.0. Where the hero's action is read, for the triggers |
| [KytyPS5](https://github.com/KytyPS5/KytyPS5) | pull request 843 | The type of the console's vibration port |
| 5.1 surround audio (PS5) | [@mtp-24](https://github.com/mtp-24) | Native 5.1 surround sound on PS5 (`sceAudioOut` 8-channel port with stereo fold-down fallback) |
| [PS5_Vulkan](https://github.com/mihawk-99/PS5_Vulkan) | Mihawk-99, BlackBearReloaded | The Vulkan bring-up on the PS5: the RADV link recipe, the clang wrapper, the title converter, `libc.prx` |
| [PS5_Mesa](https://github.com/mihawk-99/PS5_Mesa) | Mihawk-99, on Mesa | RADV, Mesa's Vulkan driver, built for the console (`0f86253`) |
| [PS5_Mariachii](https://github.com/mihawk-99/PS5_Mariachii) | Mihawk-99 | The idea of AVX2 `memcmp`/`bcmp` across the whole title (`platform/ps5/fast_mem.cpp`); ours (`FM1`, `host/ps5/fast_mem.c`) was written anew after it |
| [PS5 payload SDK](https://github.com/ps5-payload-dev/sdk) | John Törnblom; fork by Aleksei Kulaev | The platform layer the title is compiled and linked with |
| [ProjectReLink](https://github.com/pixl27/ProjectReLink) | pixl27 | Water-volume draws (`3af2a28`), pipelines by program (`e894874`), sync table (`b63c02a`), memory freed off the render thread (`4decf67`), retired pools (`d2c3497`), shared fallback buffers (`da8b11b`), native floating point in the lifter (`0a05c24`), upscaler sharpening before the HUD (0.7.9.3), the neighbouring-area rule (0.7.9.4), the parallel-snapshot idea (#102); 0.7.9.5 as the reference for the Longshot 4.1 ports in 3.2.0 |
| [HeyListen](https://github.com/Sacrappy/HeyListen) | Sacrappy | Texel copies without the virtual core (0.4.1), the exposure-meter fix (`33873659`, from Hookshot `53eb0441` by pixl27), kept descriptor pools (`6ed31109`) |
| [Rekarina](https://git.rekarina.dev/rekarina/rekarina) | Rekarina | Ideas only: reading the light-injection uniforms in place, early light results |
| [totk-pc-recomp](https://github.com/valentderah/totk-pc-recomp) | valentderah | Through Hookshot: the virtual cores' design and the host zstd decoder |

**Lossless frame generation**

| Project | By | What was taken and how it was used |
|---|---|---|
| [Lossless Scaling](https://store.steampowered.com/app/993090/Lossless_Scaling/) | THS | The frame generation and its shaders, read at run time from the player's own `Lossless.dll`. Nothing of it is included |
| [lsfg-vk](https://github.com/PancakeTAS/lsfg-vk) | PancakeTAS | Worked out which of Lossless Scaling's shaders reads and writes what: the knowledge `gpu/vk/vk_lossless.cpp` is based on. The code was written anew |
| Eden emulator, [PS5SX2](https://github.com/Swordpdf/PS5SX2) | Eden and PS5SX2 contributors | The ports through which that knowledge came here |

**Libraries and tools**

| What | License | Used for |
|---|---|---|
| Eden / suyu / yuzu shader recompiler, sirit | GPL-2.0+/GPL-3.0+ | Translating the game's shaders to SPIR-V |
| suyu's AArch64 → C translator | GPL | The lifter's instruction translation |
| AMD FidelityFX SDK (FSR 3.1), FSR API headers | MIT | The upscaler and anti-aliasing |
| AMD FSR 4.1.2 Lite (FSR SDK 2.4.0), made over | MIT | The FSR 4 choice of the Upscaler row (`third_party/fsr4_lite/NOTICE.md`) |
| dxil-spirv | MIT | Translated FSR 4 Lite's programs to SPIR-V |
| Dear ImGui | MIT | The in-game menu, FPS counter, start screen |
| Libertinus fonts | OFL 1.1 | The overlays' fallback font |
| Noto Sans CJK (JP, SC, TC, KR) | OFL 1.1 | The settings menu in Japanese, Chinese and Korean (`title/fonts/`) |
| Kenney Input Prompts | CC0 | The PS5, Xbox, Steam Deck and keyboard button prompts |
| libopus 1.5.2 | BSD-3-Clause | The game's Opus audio |
| zstd 1.5.7, zbic (Atmosphere-NX's ZBIC zstd) | BSD / GPLv2 | Game data and module decompression |
| FFmpeg, dav1d | LGPL-2.1+ / BSD-2-Clause | The game's AV1 movies |
| Vulkan-Headers, SPIRV-Headers, VulkanMemoryAllocator | Apache-2.0 / MIT | Building the renderer |
| Intel XeSS headers, libretro CRT shaders | MIT / per file | Carried from Longshot (not used on PS5) |
| LLVM/Clang 18.1.8 (Linux and Windows releases) | Apache-2.0 WITH LLVM-exception | The bundled compiler and linker |
| llvm-mingw, zlib 1.3.1 | Apache-2.0 WITH LLVM-exception / zlib | Building `a64emit.dll`, `zbic.dll` and `ps5-native-tool.exe` for the Windows builder |
| CPython 3.12 for Linux and Windows (python-build-standalone), capstone, unicorn, numpy, lz4, zstandard, fontTools, Pillow, astc-encoder-py, texture2ddecoder | Various (in `deps/python`) | The build's tools |

Every vendored component's provenance and license text is beside it: `third_party/*/PROVENANCE.md`,
`gpu/PROVENANCE.md`, `host/PROVENANCE.md`, and `deps/SOURCES.txt` in the release.

**Banner:** Oberon die photography by Fritzchens Fritz
([Tom's Hardware](https://www.tomshardware.com/news/amd-oberon-playstation-5-soc-die-says-cheese-to-the-camera)), beside a
blueprint drawing of the longshot.

This project contains no game code or data and is not affiliated with the game's publisher or with Sony. Build only from a game you own.

---

## License

Longshot Oberon is free software, licensed under the **GNU General Public License v3.0**, as Longshot and Hookshot are.
See [`LICENSE`](LICENSE). You may copy, change and share it under the GPL's terms. Anything you distribute that is built
from it must carry its source under the same license. Third-party components keep their own licenses, listed in
[Credits](#credits) and beside each component.

### Distribution and repacking

This is a port. It ships no game data, and the only lawful way to use it is the way it is meant to be used: you build it
yourself, from a copy of the game you own and dumped yourself, and run it on your own console. Building from your own dump
is encouraged - that is what the one-command build is for.

Distributing this project **already built** - as a PKG, an FPKG, or an archive of the whole project with the game included
distributes that copyrighted game to people who do not own it. That is piracy. It is not endorsed or supported by this
project's author, whatever form it takes.
