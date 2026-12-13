# How to build Longshot Oberon

This builds the PS5 title (`PPSA93339`) from **your own** game file. The release zip (`longshot-oberon-3.3.0.zip`)
carries the source and every tool the build needs; nothing is downloaded and nothing is installed (on macOS, Homebrew's
compiler is used instead, see below). All three builders make the same `dist/PPSA93339` from the same zip and game file.

## What you need

- **The game:** *LoZ OOT* for NS2, version 1.1.1 (title `0400486024DEC000`, v131072), dumped by yourself as a `.nup`
  file. A good dump: MD5 `e5b85cea14686c5c6c75d05d57cb78a3`,
  SHA-256 `a6c3a78cc8eae635b70c8cf8c4871685fa1fb204279169f30efbb62ab9e98be5`.
- **The PC:** 64-bit Linux, Windows 10/11 with WSL2 (Ubuntu), plain Windows 10/11, or Apple Silicon macOS. At least
  8 GB of memory, about 10 GB of free disk space, and 30–120 minutes.
- **The console:** a base PS5 on a jailbroken firmware with a homebrew environment (kstuff, elfldr, ShadowMountPlus)
  and an FTP server.

If builds fail in random places, test the PC's memory (MemTest86) and turn off XMP/EXPO before trusting a build.

## Linux or WSL

Unzip **inside Linux or WSL** (your Linux home folder, not a Windows drive: it builds several times faster there):

```bash
cd ~
cp /mnt/c/Users/<you>/Downloads/longshot-oberon-3.3.0.zip .   # WSL: from the Windows Downloads folder
sudo apt install -y unzip                                       # if unzip is missing
unzip longshot-oberon-3.3.0.zip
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

A community contribution (@yimengfan), tested by its author; Linux/WSL and Windows are the tested builders.

```bash
brew install llvm lld coreutils python@3.12
unzip longshot-oberon-3.3.0.zip && cd longshot_oberon
python3 -m pip install -r requirements.txt
```

`deps/llvm` and `deps/python` are Linux binaries and are not used; the PS5 SDK, PS5_Vulkan, FFmpeg and zstd still come
from the zip. PS5_Vulkan's `ps5-native-tool` is needed as a Mach-O binary: put one at
`deps/PS5_Vulkan/build/host/ps5-native-tool` (a macOS build of [PS5_Vulkan](https://github.com/mihawk-99/PS5_Vulkan)
makes one) or name it with `PS5_NATIVE_TOOL`. Then:

```bash
bash build.sh /path/to/oot.nup
```

## Put it on the console

1. Copy the whole `dist/PPSA93339` folder to `/data/homebrew/PPSA93339`.
2. Copy your game file, named `oot.nup`, into `/data/homebrew/PPSA93339/` (or `/data/lichii/roms/oot/`, or
   `/data/prosperoeden/roms/oot/`).
3. Start **Longshot Oberon** from the home screen or your homebrew launcher.

The first start translates every shader (about 1.5 hours, once) and closes itself; start it again to play. The first
start or two after that can show a black title screen: press a button, or close the title and start it again.

## Updating from an earlier release

Build from a **fresh unzip** of the new release zip. On the console, keep your `cache/` folder (the shader stamp
`2ad58d0865030a27` is unchanged) and your saves, replace the rest of the title folder with the new `dist/PPSA93339`,
including `longshot_env.txt`. Your `longshot_options.ini` can stay. If you keep your own `longshot_env.txt`, compare it
with the shipped one first: the builder leaves the one it replaced in `dist/` as `longshot_env.previous.txt`.

Everything in `dist/PPSA93339` that was made from your game (`eboot.bin`, `image.bin`, `longshot_shaders.bin`,
`prompts/`, `loading_icon.bin`) is yours alone: don't share it.

## From a git clone

```bash
git clone https://github.com/rimidalv333/longshot-oberon.git
cd longshot-oberon
unzip -q ../longshot-oberon-3.3.0.zip 'longshot_oberon/deps/*' -d /tmp/lo && mv /tmp/lo/longshot_oberon/deps .
bash build.sh /path/to/oot.nup      # or build.cmd on Windows
```

The manual steps behind `build.sh` are in the README's [Build from source](README.md#build-from-source).
