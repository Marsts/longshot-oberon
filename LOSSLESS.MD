# Lossless Scaling frame generation on the PS5

Since 4.0.0 the frame between each two of the game's frames can be made by **Lossless Scaling's** frame generation,
running on the base PS5 next to AMD FSR 3.1's. It is optional: since 4.5.0 the game runs at its own 60, which is the way to play. Frame
generation takes that 60 up to 120 on a 120 Hz TV (experimental), or shows 60 from a locked 30, as before 4.5.0.

Lossless Scaling works from the finished pictures alone. That makes it strong where a game has no motion data to offer
(smoke, sparks, water, leaves) and weak where a picture cannot be followed: fast camera turns, repeating patterns, edges of
things close to the camera. Longshot Oberon knows the game's camera, depth and character motion, so a guide of its own was
written around it. Lossless Scaling makes the frame, and the guide corrects it exactly where the pictures alone go wrong.

Nothing of Lossless Scaling is included in this project. Its shaders are read at run time from **your own**
`Lossless.dll`.

Both of its frame generations run: **LSFG 4**, from the DLL of Lossless Scaling 3.3, and **LSFG 3.1**, from the DLL of
3.2.2 and before. The title uses whichever your DLL has (see [LSFG 4](#lsfg-4-lossless-scaling-33)).

### Supported versions

| `Lossless.dll` of Lossless Scaling | Frame generation | Since |
|---|---|---|
| 3.3 (tested: 3.3.0, 6,267,904 bytes) | LSFG 4, or LSFG 3.1 with `RX_VK_LOSSLESS_VERSION=3` | 4.0.1 |
| 3.2.2 and earlier (tested: 3.2.2, 7,521,280 bytes) | LSFG 3.1 | 4.0.0 |

A later Lossless Scaling may change its shaders again. If it does, the menu row says the DLL is not one it can run and FSR 3.1
makes the frames.

---

## Setup

1. Get [Lossless Scaling](https://store.steampowered.com/app/993090/Lossless_Scaling/) on Steam and install it on a PC.
2. Take `Lossless.dll` from its install folder (Steam → right-click the program → *Manage* → *Browse local files*).
3. On the console, make a folder named `lossless` in the title folder and copy the file there:
   `/data/homebrew/PPSA93339/lossless/Lossless.dll`
4. Start the title and press **Touchpad + Options**. In **Graphics**, set **Frame generation** to `2x` and
   **Frame generation by** to `Lossless Scaling`.
5. For 120, leave **Game frame rate cap** at `Unlocked` and turn **Frame generation to 120 Hz** on. On a 60 Hz TV set the cap to `30 fps locked`:
   with the game at its own 60 there is nothing for a made frame to fill.

The choice is saved and changes at once, also while playing. If the file is missing, or is a version without the expected
shaders, the menu row says so and FSR 3.1 makes the frames as before. It was tested with the `Lossless.dll` of Lossless
Scaling 3.2.2 (7,521,280 bytes, LSFG 3.1) and of 3.3.0 (6,267,904 bytes, LSFG 4).

Keep **your DLL to yourself**: it is not part of this project and must not be shared with a build.

---

## What was made

### The frame generation itself

- **A new implementation for this renderer** (`gpu/vk/vk_lossless.cpp`). The DLL's shaders are taken out of it at start-up
  and their steps are written as a list, from which the order, the GPU barriers and the memory are worked out. Steps that
  do not depend on each other run side by side: 100 steps in 42 groups.
- **What it costs.** A made frame takes 5.1 ms of GPU time at 2560x1440 with LSFG 4 on the console, 2.1 ms with FSR 3.1.
  Up to 4.0.2 it was 12.8 and 5.5. Lossless Scaling's own steps are cheap, 2.7 ms of it; most was this project's own work around
  them: the guide that keeps the hero whole, the tracking of the HUD's pieces and the fades' fit. Those are written anew for
  the way the GPU reads memory, with the same result to the bit (`RX_VK_FG_LEAN=0`: as before). A made frame's time adds to
  the game's: the PS5 driver does not run its compute queue beside the graphics yet.
- **No memory wasted on switching.** About 50 MB of pictures at 1080p. Only the maker in use keeps its memory: FSR 3.1's
  images (about 87 MB) are let go once Lossless has taken over, and the other way round.
- **The HUD stays out of it.** The frame is made from the 3D without its HUD, and the HUD is laid over whole, so hearts,
  text and the minimap stay sharp.

### Ghosting and judder

- **The still world held straight in camera turns.** While the camera moves, walls, columns and steps are placed by the
  game's own camera and depth instead of being guessed. They no longer bend or wobble.
- **The hero and other characters held to their own motion.** A character's outline and place halfway between two frames come
  from the motion the game gives it. What lies behind is taken from the one frame that shows it, which ended the second,
  half-transparent hero beside the real one.
- **Objects close to the camera.** Tree trunks, gravestones and statues left a ghost at their edges when the camera moved
  past them. The depth of the frame before is now kept, so what a near object hides in one frame is taken from the other.
- **180 degree turns.** A snap turn moves the picture by up to a third of its width between two game frames, too far to
  follow by looking at it. The hero turned see-through, stood beside himself, and his shield seemed to judder. These few
  frames are now built from the game's motion and depth alone, so the hero and his shield stay whole and the turn stays at 60.
- **The guide's glow** moves with her instead of staying behind on the world.
- **Lock-on darkening.** The darkened edges of the screen while a target is locked no longer break off at the sides when
  the camera moves.
- **Close to the camera and in crawl holes** (4.0.2, `JL1`). When the camera comes close, the game fades out what would fill
  the screen (the hero's head, the walls and roots of a hole he crawls through) but still writes it into its depth and motion. The
  guide moved the stone you see by the motion of what you don't: shards and a strong jelly. It now checks the game's motion
  against the two pictures themselves, in the light of the place, and leaves what doesn't fit to Lossless Scaling; close to the
  camera, the game's motion is taken only where the pictures show it. Normal play keeps the guide as before.

### Input delay

The game ran its 30 a thousandth faster than the screen's 59.94 Hz takes frames, so the console's swapchain filled up and
every frame waited behind two or three others before it was shown. Since 4.0.2 (`QL1`) the caps of 30 and 60 follow the
screen's refresh, and frame generation's presents wait until no frame is still waiting for the screen before them. Frame
generation's frames reach the screen about 30 ms sooner.

### Shared with FSR 3.1's frame generation

These work the same whichever of the two makes the frame:

- **Fades** (area changes, skipped cutscenes, Game Over) are made as one model of the whole picture: no fragments, white
  dots or flashing, and no stepping at 30.
- **Speech bubbles and pickups** slide with their own motion, and icons that pass over them are no longer pulled along.
- **Menus, camera cuts and loading** show a clean real frame instead of a mix of two scenes.
- **Frame pacing:** every frame is shown on its own schedule. In the 4.0.0 test run 52 of 32,290 frames were late, 1.6 in
  1,000.

---

## How much it helps

Measured on test scenes whose true middle frame is known, with the camera turning around a character. The numbers are how
much of the area around the character is visibly wrong, with the camera's speed given as how far the picture moves between
two game frames:

| Camera speed (part of the picture's width) | With the guide, before the turn fix | 4.0.0 |
|---|---|---|
| 0.047 | 5.4 % | 5.4 % |
| 0.083 | 8.2 % | 8.2 % |
| 0.095 (about the fastest turn with the stick) | 8.4 % | 8.4 % |
| 0.107 | 18.4 % | 8.4 % |
| 0.131 | 20.3 % | 8.9 % |
| 0.180 | 24.6 % | 8.8 % |

Over a whole 180 degree turn the wrong area went from 16–20 % to 6.0–6.5 %. Without any guide 50–52 % of the
figure's pixels were off, 35–37 % with the earlier guide, and 26–27 % now (a stricter count that includes fine texture).

---

## LSFG 4 (Lossless Scaling 3.3)

Lossless Scaling 3.3 brings a new frame generation, LSFG 4, and its `Lossless.dll` carries its shaders only as Direct3D 11
bytecode, where the DLL of 3.2.2 also carried them as Vulkan's SPIR-V. So:

- **A translator of our own** (`gpu/vk/dxbc_spirv.cpp`) makes each shader SPIR-V at start-up, on the console, from your DLL.
  It covers what these shaders use and refuses anything else with the reason in the log. Their 16-bit math stays 16-bit,
  as in the DLL's own SPIR-V of 3.2.2. Checked against that SPIR-V shader by shader: within what the DLL's own 16-bit and
  32-bit versions differ by.
- **LSFG 4's chain** (`gpu/vk/lsfg4_chain.h`): at 1080p 296 steps over 8 sizes of the picture (328 over 9 with the motion
  at full size), the motion looked for both ways at each, a second motion at the three largest, and four maps of what each
  frame shows of the other. It was worked out for this renderer from what the DLL runs, and is checked against it at seven
  picture sizes. Its UI detection is not used: the frames it gets are already without the HUD.
- **3.1 from the new DLL too.** `RX_VK_LOSSLESS_VERSION=3` runs 3.1's chain from the same new DLL, through the translator.
- **With the DLL of 3.2.2 nothing changes:** the same SPIR-V, the same steps, the same memory, checked step by step.
- **The guide, the turn fix and all of the shared work** (fades, HUD, pacing) work the same on top of LSFG 4.

Measured offline (the renderer's own `vk_lossless.cpp`, on a PC's software Vulkan) on eight lab scenes whose true middle
frame is known, without the guide. The numbers are the part of the picture visibly wrong (more than 24 of 255 off):

| Lab scene | LSFG 3.1 | LSFG 4, motion at full size | LSFG 4, at 0.75 (built in) |
|---|---|---|---|
| lab12/001 | 2.40 % | 2.61 % | 2.46 % |
| lab3/002 | 1.67 % | 1.91 % | 1.83 % |
| lab10/004 | 5.82 % | 5.84 % | 5.90 % |
| lab12/004 (fast camera) | 6.21 % | 5.17 % | 4.63 % |
| lab5/002 | 0.19 % | 0.17 % | 0.18 % |
| lab3/001 (fast camera) | 21.21 % | 19.85 % | 20.35 % |
| lab3/000 (fast camera) | 14.93 % | 13.04 % | 13.15 % |
| lab4/002 | 1.31 % | 1.61 % | 1.62 % |

LSFG 4 is better where the picture moves fast (0.9 to 1.8 points less wrong at 0.75). On the calmer scenes it is a little
worse on four of the five, by 0.06 to 0.31 points. In lab3/000, 3.1 bends the sky into blobs and breaks a chain in the
foreground; LSFG 4 keeps both whole. With the DLL of 3.3 and `RX_VK_LOSSLESS_VERSION=3`: 2.41 %, 1.68 %, 5.85 % on the
first three.

**Cost.** LSFG 4 looks for the motion at 0.75 of the picture's size (half above 1200 lines): on these scenes it is as good
there as at full size, and it then needs about what 3.1 needs at full size: 2.2 billion shader instructions a frame against
3.1's 3.1, and 7 % more texture reads, but 296 steps in 72 groups against 3.1's 100 in 42. At full size
(`RX_VK_LOSSLESS_FLOW=1`) it needs a third more than 3.1. Its pictures take about two thirds of 3.1's memory (22 MB
against 35 MB offline; 3.1's are 50 MB on the console), and it asks for no more free memory than 3.1 before they are made
(at full size, 11 MB more). Its time on the console is still to be measured.

### How LSFG 4 was made to run here

Nothing of Lossless Scaling is in this project, so everything below happens on the console, from your DLL, at start-up.
How it was worked out:

- **Where the shaders are.** A `Lossless.dll` keeps its shaders as Windows resources, numbered. The DLL of 3.3 has the
  shaders of 3.1 under the same numbers as 3.2.2 (101 to 302, byte for byte the same programs) and LSFG 4's as 401 to 432.
  What a DLL holds decides what runs: with 401 to 432 present, LSFG 4.
- **Why a translator was needed.** The DLL of 3.2.2 also carried every shader as Vulkan's SPIR-V (16-bit and 32-bit sets
  beside the Direct3D ones), which the PS5's Vulkan takes directly. The DLL of 3.3 dropped them: only Direct3D 11 bytecode
  (DXBC, shader model 5) is left. `gpu/vk/dxbc_spirv.cpp` turns that into SPIR-V. It handles only the instructions and
  resources these compute shaders use, and refuses anything else with the reason in the log instead of guessing.
- **How the translator was checked.** 3.1's shaders exist in both forms in the DLL of 3.2.2, so every one of them was
  translated from its DXBC and compared, step by step on real pictures, with the DLL's own SPIR-V: the results are within
  what the DLL's own 16-bit and 32-bit versions differ by. That comparison found the one real bug on the way (the size query
  of a writable image read the wrong image's size, which warped LSFG 4's motion). It was also fed 32,000 deliberately damaged
  shaders: none crashed it, and every one it accepted came out as valid SPIR-V.
- **The chain.** Shaders alone are not a frame generation: which runs when, at what size, reading and writing which picture,
  with which constants, is the program around them. For LSFG 4 that order (296 steps over 8 sizes of the picture at 1080p) was
  recorded from the DLL's own code running in an emulator on a PC, then written down for this renderer
  (`gpu/vk/lsfg4_chain.h`) and checked against such recordings at seven picture sizes. One of its copies turned out to be
  the same picture as one already kept, so it reads that instead (16 MB less).
- **How the whole was checked.** The real renderer code (`vk_lossless.cpp`) was run on a PC's software Vulkan with the
  Vulkan validation and synchronization layers: no message. The same test with the barriers taken out finds 1,598 hazards,
  so the check is live. On the console its pictures take 30 MB, against 50 MB for 3.1.

lsfg-vk's earlier work on what Lossless Scaling's shaders read and write is what made this tractable; its 2.0 release was
not used.

---

## Switches

Nothing needs to be changed. These lines can be added to `longshot_env.txt` for testing:

| Line | Meaning |
|---|---|
| `RX_VK_LOSSLESS_VERSION=3` | LSFG 3.1 with the DLL of 3.3 (`4`, or not set: LSFG 4 where the DLL has it, else 3.1) |
| `RX_VK_LOSSLESS_MODE=light` | 3.1's lighter shader set: less GPU time, a little more ghosting (LSFG 4 has one set) |
| `RX_VK_LOSSLESS_FLOW=0.75` | The size the motion is searched at, 0.25 to 1. Built in: 3.1 full size at 1080p, 0.75 at 1440p; LSFG 4 0.75 at 1080p, 0.5 at 1440p |
| `RX_VK_LOSSLESS_GUIDE=0` | Lossless Scaling's frames exactly as it makes them, without the guide |
| `RX_VK_FG_LEAN=0` | The guide, the HUD's tracking and the fades' fit as up to 4.0.2: the same picture, several ms more of GPU time |
| `RX_VK_FG_LSG4=0` | Without the fixes for near objects, the lock-on darkening and the speech bubbles |
| `RX_VK_FG_LSG5=0` | Without the 180 degree turn fix |
| `RX_VK_LOSSLESS_TRUST=0` | Without the close-up and crawl hole fix (4.0.2) |
| `RX_VK_ANTILAG_QUEUE=1` | Allow one frame waiting for the screen (default 0: none; `off`: as before 4.0.2) |
| `HOS_VI_SCREEN_RATE=0` | The caps of 30 and 60 at exactly 30 and 60 fps, as before 4.0.2 |
| `RX_VK_LOSSLESS_DLL=<path>` | Another place for the DLL |

---

## Limits

- **2x only:** one made frame between each two of the game's.
- **A made frame is still a guess.** Very fast movement close to the camera can show small faults at edges, and a few stray
  pixels around the hero are possible in the fastest part of a 180 degree turn.
- **The Upscaler stays on AMD FSR 4 or AMD FSR 3.1** (AMD FSR 4 is the shipped default). It is what provides the depth and character motion the guide
  needs.

---

## Credits

- **Lossless Scaling** by THS: the frame generation and its shaders. They are not included here.
- **[lsfg-vk](https://github.com/PancakeTAS/lsfg-vk)** by PancakeTAS: worked out which of its shaders reads and writes what.
  That knowledge is what this implementation of 3.1 is based on. LSFG 4's chain and the bytecode translator were worked out
  and written for Longshot Oberon; nothing of lsfg-vk 2.0 is used.
- **The Eden emulator** and **[PS5SX2](https://github.com/Swordpdf/PS5SX2)**: the ports through which that knowledge reached
  this project. An early development version carried files from them; the released code was written anew.
- The guide (`fg_guide.comp`), the 180 degree turn pass (`fg_swing.comp`) and the PS5 integration were made for Longshot
  Oberon.
