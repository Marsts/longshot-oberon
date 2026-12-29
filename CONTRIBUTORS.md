# Contributors

People who reported, suggested or contributed changes to Longshot Oberon, by release. The upstream projects this port
builds on are credited in the README.

## 4.6.0

| Contributor | Contribution |
| --- | --- |
| [@jacks2k](https://github.com/jacks2k) | Reported flat/missing walls in 4.5.0 and pinned down `RX_VK_SPV_LEAN=0` as the trigger (#68), leading to the leaner-shader pointer-window fix |
| [@ATLASHUB05](https://github.com/ATLASHUB05) | Reported area-change closes with `CE-108255-1`, captured the kernel log, and diagnosed `mem_guard` checking `room < 64 MiB` before dropping the 128 MiB parachute (#73) |
| [@RocketMandrake](https://github.com/RocketMandrake) | Requested DualSense controller speaker audio support (#55) |
| [@chulinx](https://github.com/chulinx) | Ported upstream Longshot's controller speaker routing to the PS5 DualSense speaker port ([`feat/ps5-dualsense-speaker`](https://github.com/chulinx/longshot-oberon/tree/feat/ps5-dualsense-speaker), `248b3f6`), integrated into the Audio menu (#55) |
| [@cualquiercosa327](https://github.com/cualquiercosa327) | Suggested HD rumble (`RenHDrum`) and DualSense light bar / adaptive trigger feedback (`Pulse of Time`), and pointed out routing voice-coil haptics through `libSceAudioOut` (#21) |
| [@Master-Leee](https://github.com/Master-Leee) | Seconded controller speaker support and suggested porting `Pulse of Time` DualSense feedback (#55) |
| [@dpatzos](https://github.com/dpatzos) | Fork and audit (#75, [`dpatzos/longshot-oberon`](https://github.com/dpatzos/longshot-oberon)): larger copy-bind memo in `gpu/vk/vk_memory.cpp` |

Original upstream projects credited for 4.6.0 features:

| Project | Credit |
| --- | --- |
| AMD FidelityFX SDK 2.4.0 (MIT) & [dxil-spirv](https://github.com/HansKristian-Work/dxil-spirv) (HansKristian-Work, MIT) | AMD FSR 4.1.2 Lite shaders and weights, and DXIL-to-SPIR-V translation (`third_party/fsr4_lite/NOTICE.md`) |
| [bbport](https://github.com/deadinside28/bloodborne_pc) (deadinside28), [FSR-4.1.1-linux](https://github.com/johnpanos/FSR-4.1.1-linux) (johnpanos), [beamng-fsr4-linux](https://github.com/Mob1K7105/beamng-fsr4-linux) (Mob1K7105) | FSR 4 Lite shader capture, translation workflow, and Vulkan runner reference (`gpu/vk/vk_fsr4_lite.cpp`) |
| [ps5-vicefx](https://github.com/windystrife/ps5-vicefx) (windystrife) | Demonstrated FSR 4 Lite running on base PS5 hardware |
| [KrisEnigma](https://github.com/KrisEnigma) (`PS5_Mesa`, `hdr10`) & punktfunk (`client-ps5`) | PS5 VideoOut HDR10 pixel format code, `param.json` HDR title attribute, and display HDR capability query |
| [RenHDrum](https://github.com/trzz1214/RenHDrum) (Three-Dola, MIT) & [KytyPS5](https://github.com/KytyPS5/KytyPS5) (PR #843) | HD rumble strength curve, smoothing, and ceiling for DualSense voice coils, and PS5 vibration audio port type 10 |
| [Pulse of Time](https://github.com/Balemuni/pulse-of-time) (Balemuni, GPL-3.0) | Hero action offsets used for DualSense adaptive trigger feedback |

## 4.0.0

Lossless Scaling frame generation builds on the work of these projects (see [LOSSLESS.MD](LOSSLESS.MD)):

| Project | Credit |
| --- | --- |
| [lsfg-vk](https://github.com/PancakeTAS/lsfg-vk) (PancakeTAS) | Worked out which of Lossless Scaling's shaders reads and writes what, the knowledge the implementation is based on |
| Eden emulator and [PS5SX2](https://github.com/Swordpdf/PS5SX2) | The ports through which that knowledge reached this project |
| [Lossless Scaling](https://store.steampowered.com/app/993090/Lossless_Scaling/) (THS) | The frame generation itself, read from the player's own `Lossless.dll`; nothing of it is included |

## 3.3.0-bugfix

| Contributor | Contribution |
| --- | --- |
| [@Master-Leee](https://github.com/Master-Leee) | Reported stale `prompts/` not regenerating when reusing `work/` across upgrades (#31) and requested incremental reuse of `work/` across releases (#41) |
| [@fernandowiek](https://github.com/fernandowiek) | Clarified Apple Silicon macOS build setup (Python 3.12 `.venv`, Mach-O `ps5-native-tool`, and Homebrew LLVM `libclang_rt.builtins-x86_64.a` fallback, #38) |

## 3.3.0

| Contributor | Contribution |
| --- | --- |
| [@valerian-constantin](https://github.com/valerian-constantin) | Reported the Threads of Time and other Minus prompts showing Create instead of the touchpad on PlayStation controllers |
| [@bluegaterune](https://github.com/bluegaterune) | Pinned it down as the Create/Share icon, also on the Basic Controls page, which led to the touchpad and d-pad fixes on that page |
| [@Master-Leee](https://github.com/Master-Leee) | Reported garbled text and missing glyphs in the settings menu in Simplified and Traditional Chinese (now Noto Sans CJK for Chinese, Japanese and Korean) |
| [@novais1st](https://github.com/novais1st) | Suggested separate saves for each console user (now an option, `HOS_PS5_SAVE_PER_USER=1`: one save per PS5 user, all guests sharing one) |

## 3.2.0

| Contributor | Contribution |
| --- | --- |
| [@yimengfan](https://github.com/yimengfan) | Native macOS (Apple Silicon) build support for `build.sh`: Homebrew LLVM/LLD toolchain, BSD tool spellings, `zbic.so` / `liba64emit.so` rebuilt when the shipped Linux ones cannot load (#28) |
| [@feliperugai](https://github.com/feliperugai) | Faster start with the shaders already prepared: positioned reads of the pipeline notes and a moving loading bar ("Loading pipelines" 24 s at 0% → 12.7 s, #26) |
| [@thisisdeta](https://github.com/thisisdeta) | Reported the game freezing in the final cutscene instead of reaching "The End" (#24) |

## 3.1.0

| Contributor | Contribution |
| --- | --- |
| [@mtp-24](https://github.com/mtp-24) | Native 5.1 surround sound output on PS5 (`sceAudioOut` 8-channel port with stereo fold-down fallback) |
| [@morpheus302](https://github.com/morpheus302) | DualSense gyro motion controls (`hos_sdl_pad_has_sensor`, `hos_sdl_pad_sensor_enable`, `hos_sdl_pad_sensor` via `scePadSetMotionSensorState`) and DualSense microphone for the flute (`hos_sdl_mic_*` on `sceAudioIn`), ported from [PS5_Grapnel v0.2.1](https://github.com/morpheus302/PS5_Grapnel/tree/v0.2.1) |
| [@mihawk-99](https://github.com/mihawk-99) | `sceAudioIn` DualSense microphone capture method (`PS5_RetroArch`), used by `host/ps5/ps5_mic.h` |

## 3.0.1

| Contributor | Contribution |
| --- | --- |
| [@feliperugai](https://github.com/feliperugai) | Fix for Skip title screen pressing A after the save loaded (PR #17) |
| [@gaoxianglyx](https://github.com/gaoxianglyx) | Reported saves stuck on "Saving..." when imported with another owner or read-only (#16) |
| [@norweeg1](https://github.com/norweeg1) | Reported the Linux/WSL build failing with "comm: file 1 is not in sorted order" (#13) |
| [@TheMetallian666](https://github.com/TheMetallian666) | Credited for the reactive mask turned on in every profile (`RX_VK_REACTIVE=1`): rain and effects kept with FSR 3.1 |
