## LIMITS REACHED

This port runs close to several of the base PS5's limits. They are listed here so it's clear why some settings are what
they are, and where future work has the least room. Updated for 4.6.0. Where no other release is named, the figures are from one
logged session with it: 8 minutes at native 60, 1440p output with the 3D at 0.80 (2048×1152) by AMD FSR 4, seven area changes.

| Limit | Where it is now | What it means |
|---|---|---|
| **One replay thread** | About 4.4 µs a draw (8.4 in 3.0.0). 9.6 ms a frame outdoors (median, 1,500 draws and more), 15.9 ms in the heaviest place seen (4,627 draws, 57.9 fps), of the 16.7 a frame has at 60 | The first limit native 60 meets. It held up to about 4,100 draws a frame |
| **GPU time** | 12.1 ms a frame (median; 13.4 at the 90th percentile, 14.5 at most) of 16.7 | Enough for 1440p output with the 3D at 0.80, FSR 4 included (about 5 ms more than FSR 3.1 there). When the GPU does hold a frame up, the render scale steps down by itself |
| **CPU time** | 13 logical CPUs (6.5 cores) of Zen 2, 4 MB of L3 per 4-core cluster | Since 4.5.0 the game and the renderer have cores of their own. Another thread that wakes up on the renderer's cores costs a frame (the short stalls found while testing 4.6.0). Large tables and record walks miss the cache far more than on a desktop CPU |
| **Memory for the title** | 12,016 MiB, shared by the game, the driver and every texture. 1 to 2 GB free in play; 603 MB at the lowest, for a moment while an area loaded; 0 emergencies | 768 MB is kept free for the game (the texture reserve): under it, new textures are made smaller. Under 384 MB the renderer goes into emergency mode. Before the console itself would run out, the title saves its caches and closes |
| **Texture size** | 1536 texels at most (1024 before 3.2.0), built in since 3.3.0; anything over 1536 is held back in code | 2048 crashed the whole console |
| **Resolution** | Shipped: 1080p output, the 3D at 0.90 (1746×982) by AMD FSR 4. 1440p output with the 3D at 0.80 holds 60 too | The 3D at a full 1440p costs about 500 MB more memory, and ran short in the town when it was last tried (3.x) |
| **No mesh shaders** | Task/mesh programs run as compute | A different path, same geometry; costs CPU and GPU time a native path wouldn't |
| **No matrix units, no INT8 dot product** | FSR 4 runs as its small "Lite" network, its dot products made over into plain arithmetic | The full FSR 4 can't run on this GPU |
| **Shadows** | The console's own shadow resolution, the static shadow map at 75% | Higher costs memory the title doesn't have |
| **120 Hz** | Only with frame generation, from the game's 60. Not tested on a 120 Hz TV yet | The game's own frame takes most of the 16.7 ms there are |
| **Executable's zero-filled data (.bss)** | 46 MB of a 176 MB ceiling (172 MB up to 4.0.2) | Used to be the tightest limit of all. The ceiling is still there, see below |

### Frame generation's limits

Since 4.5.0 the game runs at its own 60 and frame generation is optional: for a 120 Hz TV, or to show 60 from a locked 30. What Lossless
Scaling's changes and what stays a limit is in [LOSSLESS.MD](LOSSLESS.MD). Any made frame is a guess, so it can't be perfect:

- **It costs GPU time.** At 1440p output a made frame takes 2.1 ms with FSR 3.1's and 5.1 ms with LSFG 4, on top of the game's own frame: the driver
  doesn't run its compute queue beside the graphics yet. From 60 to 120 that is one for every frame of the game's.
- **See-through glowing effects** (a dead ghost's soul, the guide's halo, some flames and sparkles) are particles with no motion
  of their own: FSR 3.1 only has the motion of what's behind them, and they can ghost or double when they move fast. An
  experimental fix that shows them from the real frame (`RX_VK_FG_FX=1`) is in the code but off: it made the game judder
  when a ghost was on screen.
- **The hero right in front of the camera** (crawlspaces, the camera pushed into a wall) fades out but still writes depth,
  which gives FSR 3.1 wrong motion there. Most of it is guarded against; a little smear can remain.
- **A smoothed 30 can't feel like 60.** Every way of showing 60 images from a game that draws 30 is a guess of some kind. That is why the
  native 60 is the default.

### The .bss ceiling

The console maps an executable's zero-filled data (`.bss`: static tables, buffers and counters that start at zero) out
of the title's *flexible memory* when it loads the title. That pool is small and is shared with the homebrew payloads
already running (kstuff, ftpsrv, ShadowMountPlus, elfldr, klogsrv). With those loaded, about **188 MB** is left for a title.

- **Over it, the title doesn't start:** the system answers "Not enough flexible memory to load executable"
  (EXECFAIL 12). On the firmware used for this port, that failure **crashed SceSysCore: the whole console**, not just the title.
- **Where it stands:** **46 MB** since 4.5.0. Up to 4.0.2 it was 172 MB, 4 MB under the line. Most of it was the table that marks which of the game's
  pages were written: it covered 512 GB of addresses, and now covers the 64 GB the console uses.
- **The check stays:** the link refuses anything over **176 MB** (`PS5_BSS_LIMIT_MB`), which leaves room for the payloads and is checked at every
  build, so a too-big title is never made.
- **What it means for changes:** there is room again, but it isn't for spending. Anything bigger than a few hundred KB still belongs on the heap (allocated
  at start or on first use), not in `.bss`. If the link stops with `.bss ... is over PS5_BSS_LIMIT_MB`, that is the reason. Raising the limit is not the
  fix: it trades a build error for a console that won't start the title, or crashes.
- Running fewer payloads gives a little more room, but the port doesn't rely on that.
THIS WAS TESTED WITH SHADOWMOUNT, KSTUFF, FTPSRV, PLDMGR, ELFLDR & KLOGSRV RUNNING. HEAVY PAYLOADS LIKE ETAHEN OR OTHER DERIVATIVES UNTESTED WITH THIS TITLE RUNNING.
