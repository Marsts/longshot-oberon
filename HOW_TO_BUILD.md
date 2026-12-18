# How to build Longshot Oberon

> [!IMPORTANT]
> **kstuff and ShadowMount (ShadowMountPlus) are mandatory.** Both must be running on the console, or the title does not start.

This builds the PS5 title (`PPSA93339`) from **your own** game file. The release zip (`longshot-oberon-4.0.0.zip`)
carries the source and every tool the build needs; nothing is downloaded and nothing is installed (on macOS, Homebrew's
compiler is used instead, see below). All three builders make the same `dist/PPSA93339` from the same zip and game file.

## What you need

- **The game:** *LoZ OOT* for NS2, version 1.1.1 (title `0400486024DEC000`, v131072), dumped by yourself as a `.nup`
  file. A good dump: MD5 `e5b85cea14686c5c6c75d05d57cb78a3`,
  SHA-256 `a6c3a78cc8eae635b70c8cf8c4871685fa1fb204279169f30efbb62ab9e98be5`.
- **The PC:** 64-bit Linux, Windows 10/11 with WSL2 (Ubuntu), plain Windows 10/11, or Apple Silicon macOS. At least
  8 GB of memory, about 10 GB of free disk space, and 30–120 minutes.
- **The console:** a base PS5 on a jailbroken firmware, with **kstuff and ShadowMount (ShadowMountPlus) running: both are
  mandatory**. Also elfldr and an FTP server.

If builds fail in random places, test the PC's memory (MemTest86) and turn off XMP/EXPO before trusting a build.

## Linux or WSL

Unzip **inside Linux or WSL** (your Linux home folder, not a Windows drive: it builds several times faster there):

```bash
cd ~
cp /mnt/c/Users/<you>/Downloads/longshot-oberon-4.0.0.zip .   # WSL: from the Windows Downloads folder
sudo apt install -y unzip                                       # if unzip is missing
unzip longshot-oberon-4.0.0.zip
cd longshot_oberon
bash build.sh /mnt/d/Games/oot.nup                              # a Windows path is under /mnt/<drive>/
```

Or copy `oot.nup` into the `longshot_oberon` folder and run `bash build.sh` with no game file.

Options: `--jobs N` (files compiled at once; fewer if the build is killed for memory), `--out DIR` (also copy the
finished folder there). An interrupted or failed build continues where it stopped when you run the same command again.

## Windows (no WSL)

1. Unzip the release zip anywhere, preferably a short path such as `C:\longshot`.
2. Copy `oot.nup` into the `longshot_oberon` folder, beside `build.cmd`.
3. Double-click `build.cmd`. About an hour the first time.

The window and `build.log` end with where the title folder is (`longshot_oberon\dist\PPSA93339`) and `eboot.bin`'s
sha256. Options (`--jobs 3`, `--out DIR`) go in a one-line `build_args.txt` beside `build.cmd`, or after the game file
on a command line: `build.cmd D:\Games\oot.nup --jobs 3`.

## macOS (Apple Silicon)

Community-maintained and **unconfirmed/untested by the maintainer**; Linux/WSL and Windows are the tested builders. Allow 10 GB of free disk space and
30–120 minutes for the first build.

```bash
brew install llvm lld coreutils python@3.12
unzip longshot-oberon-4.0.0.zip
cd longshot_oberon
"$(brew --prefix python@3.12)/bin/python3.12" -m venv .venv
.venv/bin/python -m pip install -r requirements.txt
bash build.sh "/path/to/your/oot.nup"
```

`deps/llvm` and `deps/python` are Linux binaries and are not executed on macOS (only the bundled
`libclang_rt.builtins-x86_64.a` archive is reused at link time); the PS5 SDK, PS5_Vulkan, FFmpeg and zstd still come
from the zip. `build.sh` automatically uses `.venv/bin/python` when present (or `PS5_PYTHON` if set), builds a Mach-O
`work/tools/ps5-native-tool` from the bundled `deps/PS5_Vulkan/tooling/native` sources if needed (or uses
`PS5_NATIVE_TOOL` if set), and compiles `zbic.so` and `liba64emit.so` on first use.

The finished title is in `dist/PPSA93339`. The build resumes completed work if interrupted; run the same command again.

## Put it on the console

1. Copy the whole `dist/PPSA93339` folder to `/data/homebrew/PPSA93339`.
2. Copy your game file, named `oot.nup`, into `/data/homebrew/PPSA93339/` (or `/data/lichii/roms/oot/`, or
   `/data/prosperoeden/roms/oot/`).
3. Start **Longshot Oberon** from the home screen or your homebrew launcher.

The first start translates every shader (about 1.5 hours, once) and closes itself; start it again to play. The first
start or two after that can show a black title screen: press a button, or close the title and start it again.

**Optional, recommended (4.0.0): Lossless Scaling frame generation.** Copy your own `Lossless.dll` (from Lossless Scaling on
Steam) to `/data/homebrew/PPSA93339/lossless/Lossless.dll`, then choose it in the in-game menu (`Touchpad + Options`):
Graphics, **Frame generation by**. See [LOSSLESS.MD](LOSSLESS.MD). The build does not need it.

## Updating from an earlier release

You **do not** need to re-extract or recompile the whole game when updating:

1. Unzip the new release into a fresh folder (or over your previous folder).
2. If you unzipped into a fresh folder, move or copy your previous `work/` folder (and `oot.nup`) into the new `longshot_oberon/` folder before building.
3. Run `build.sh` or `build.cmd` as usual. Anything unchanged (`work/lift/`, `work/assets/longshot_shaders.bin`, and compiled game chunks) is reused automatically; only changed source files, updated prompts/assets, and the link run again (usually a few minutes).

4.0.0 translates the game's program to C again once (5 to 15 minutes), because one of its patches is new; the parts of it
that did not change are not compiled again.

On the console, keep your `cache/` folder (the shader stamp `2ad58d0865030a27` is unchanged) and your saves, and replace the rest of the title folder with the new `dist/PPSA93339`, including `longshot_env.txt`, `fonts/`, and `prompts/`. **Coming from a version before 3.3.0-bugfix, copy at least `eboot.bin`, `prompts/` and `fonts/` over.** Keep your `lossless/` folder if you have one. Your `longshot_options.ini` can stay. If you keep your own `longshot_env.txt`, compare it with the shipped one first: the builder leaves the one it replaced in `dist/` as `longshot_env.previous.txt`.

Everything in `dist/PPSA93339` that was made from your game (`eboot.bin`, `image.bin`, `longshot_shaders.bin`,
`prompts/`, `loading_icon.bin`) is yours alone: don't share it.

## From a git clone

```bash
git clone https://github.com/rimidalv333/longshot-oberon.git
cd longshot-oberon
unzip -q ../longshot-oberon-4.0.0.zip 'longshot_oberon/deps/*' -d /tmp/lo && mv /tmp/lo/longshot_oberon/deps .
bash build.sh /path/to/oot.nup      # or build.cmd on Windows
```

The manual steps behind `build.sh` are in the README's [Build from source](README.md#build-from-source).
