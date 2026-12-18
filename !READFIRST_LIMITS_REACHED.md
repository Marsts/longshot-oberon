## LIMITS REACHED

This port runs close to several of the base PS5's limits. They are listed here so it's clear why some settings are what
they are, and where future work has the least room. Updated for 4.0.0 (measurements are from the release named beside them).

| Limit | Where it is now | What it means |
|---|---|---|
| **Executable's zero-filled data (.bss)** | **~172 MB of a 176 MB ceiling** (3.3.0 build) | See below. The tightest limit of all |
| **Memory for the title** | 12,016 MiB, shared by the game, the driver and every texture | 768 MB is kept free for the game (the texture reserve); under 384 MB the renderer goes into emergency mode. 0 emergencies in the 3.0.0 test runs; with 1536-texel textures (3.3.0) the lowest free memory on a logged route was ~630 MB, still no emergency. 4.0.0 gives used memory back while playing: never under ~1,060 MB free in its logged run |
| **One replay thread** | ~8.4 µs a draw (3.0.0 runs); a heavy frame is ~19 ms of replay plus ~11 ms of game work | The frame rate's limit at 2,500+ draws, not the GPU. Why a native 60 doesn't hold in busy places |
| **CPU time** | 13 logical CPUs (6.5 cores) of Zen 2, 4 MB of L3 per 4-core cluster | Large tables and record walks miss the cache far more than on a desktop CPU |
| **GPU time** | ~17.5 ms a game frame (median, 19.8 at the 90th percentile; 3.0.0 runs) with FSR 3.1 upscaling and frame generation, of the 33 ms a frame has at 30. Since 3.1.0 frame generation runs on the async compute queue, taking ~3–4.5 ms a frame off the graphics queue. 4.0.0: 14.7 ms (18.4 at the 90th percentile), with Lossless frame generation | Room at 30, which is what frame generation uses. Not enough for a second render of every frame (see below) |
| **No mesh shaders** | Task/mesh programs run as compute | A different path, same geometry; costs CPU and GPU time a native path wouldn't |
| **Texture size** | 1536 texels at most (1024 before 3.2.0), built in since 3.3.0; anything over 1536 is held back in code | 2048 crashed the whole console |
| **Resolution** | Shipped: docked 1080p, the 3D at 0.9 (1746×982) upscaled by FSR 3.1 | Native docked 1080p costs 130–450 MB more; native 1440p another ~500 MB. Both ran short in the market |
| **Shadows** | The console's own shadow resolution, the static shadow map at 75% | Higher costs memory the title doesn't have |

### Frame generation's limits

4.0.0 adds Lossless Scaling's frame generation beside FSR 3.1's; what it changes and what stays a limit is in
[LOSSLESS.MD](LOSSLESS.MD). The points below are about FSR 3.1's.

Since 3.0.0 the title shows 60 by making the frame between each two of the game's 30 with AMD FSR 3.1's frame interpolation, on the 3D
without its HUD. It's very good on the world and on characters (they have motion of their own: the skinned and the held
and moving props are tracked), but any made frame is a guess, so it can't be perfect:

- **See-through glowing effects** (a dead Poe's soul, Navi's halo, some flames and sparkles) are particles with no motion
  of their own: FSR 3.1 only has the motion of what's behind them, and they can ghost or double when they move fast. An
  experimental fix that shows them from the real frame (`RX_VK_FG_FX=1`) is in the code but off: it made the game judder
  when a Poe was on screen.
- **Link right in front of the camera** (crawlspaces, the camera pushed into a wall) fades out but still writes depth,
  which gives FSR 3.1 wrong motion there. 2.x/3.0 guard against most of it; a little smear can remain.
- **Rendered in-between frames** (drawing the game a second time at the midpoint, as Ship of Harkinian does) would have
  none of this, but a second replay costs about one more frame of GPU time (13–19 ms) and doesn't fit the 33 ms budget.
- **A smoothed 30 can't feel like 60.** Every way of showing 60 images from a game that draws 30 is a guess of some kind.
  The raw 30 profiles use a light motion blur (`RX_VK_MBLUR`) instead: every frame shown is a real one, pans don't step,
  but it still feels like 30. Motion blur can't hide hitches either.

### The .bss ceiling

The console maps an executable's zero-filled data (`.bss`: static tables, buffers and counters that start at zero) out
of the title's *flexible memory* when it loads the title. That pool is small and is shared with the homebrew payloads
already running (kstuff, ftpsrv, ShadowMountPlus, elfldr, klogsrv). With those loaded, about **188 MB** is left for a title.

- **Over it, the title doesn't start:** the system answers "Not enough flexible memory to load executable"
  (EXECFAIL 12). On the firmware used for this port, that failure **crashed SceSysCore: the whole console**, not just the title.
- **Where it stands:** the current build's `.bss` is about **172 MB** (3.3.0). The link refuses anything over **176 MB**
  (`PS5_BSS_LIMIT_MB`), which leaves room for the payloads and is checked at every build, so a too-big title is never
  made.
- **How it got there:** after one build crossed the line, the host's large tables were moved from static storage to
  the heap, which brought `.bss` back under the limit. That leaves about 4 MB of margin. Later additions are all on the heap
  or a few hundred bytes.
- **What it means for changes:** a new static array, a bigger fixed table or another large `static` buffer can push
  the title over. Anything bigger than a few hundred KB belongs on the heap (allocated at start or on first use), not in
  `.bss`. If the link stops with `.bss ... is over PS5_BSS_LIMIT_MB`, that is the reason. Raising the limit is not the
  fix: it trades a build error for a console that won't start the title, or crashes.
- Running fewer payloads gives a little more room, but the port doesn't rely on that.
THIS WAS TESTED WITH SHADOWMOUNT, KSTUFF, FTPSRV, PLDMGR, ELFLDR & KLOGSRV RUNNING. HEAVY PAYLOADS LIKE ETAHEN OR OTHER DERIVATIVES UNTESTED WITH THIS TITLE RUNNING.
