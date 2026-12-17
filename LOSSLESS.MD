# Lossless Scaling frame generation on the PS5

Since 4.0.0 the frame between each two of the game's frames can be made by **Lossless Scaling's** frame generation,
running on the base PS5 next to AMD FSR 3.1's. It is the preferred way to play: the game runs at a locked 30 and the TV
shows 60.

Lossless Scaling works from the finished pictures alone. That makes it strong where a game has no motion data to offer
(smoke, sparks, water, leaves) and weak where a picture cannot be followed: fast camera turns, repeating patterns, edges of
things close to the camera. Longshot Oberon knows the game's camera, depth and character motion, so a guide of its own was
written around it. Lossless Scaling makes the frame, and the guide corrects it exactly where the pictures alone go wrong.

Nothing of Lossless Scaling is included in this project. Its shaders are read at run time from **your own**
`Lossless.dll`.

---

## Setup

1. Get [Lossless Scaling](https://store.steampowered.com/app/993090/Lossless_Scaling/) on Steam and install it on a PC.
2. Take `Lossless.dll` from its install folder (Steam → right-click the program → *Manage* → *Browse local files*).
3. On the console, make a folder named `lossless` in the title folder and copy the file there:
   `/data/homebrew/PPSA93339/lossless/Lossless.dll`
4. Start the title and press **Touchpad + Options**. In **Graphics**, set **Frame generation** to `2x` and
   **Frame generation by** to `Lossless Scaling`.

The choice is saved and changes at once, also while playing. If the file is missing, or is a version without the expected
shaders, the menu row says so and FSR 3.1 makes the frames as before. It was tested with a `Lossless.dll` of 7,521,280 bytes.

Keep **your DLL to yourself**: it is not part of this project and must not be shared with a build.

---

## What was made

### The frame generation itself

- **A new implementation for this renderer** (`gpu/vk/vk_lossless.cpp`). The DLL's shaders are taken out of it at start-up
  and their steps are written as a list, from which the order, the GPU barriers and the memory are worked out. Steps that
  do not depend on each other run side by side: 100 steps in 42 groups.
- **Async compute.** The frame is made on the PS5's async compute queue, beside the game's own rendering. It costs about
  as much GPU time as FSR 3.1's frame interpolation (4.4 to 4.8 ms on the console, against 4.6).
- **No memory wasted on switching.** About 50 MB of pictures at 1080p. Only the maker in use keeps its memory: FSR 3.1's
  images (about 87 MB) are let go once Lossless has taken over, and the other way round.
- **The HUD stays out of it.** The frame is made from the 3D without its HUD, and the HUD is laid over whole, so hearts,
  text and the minimap stay sharp.

### Ghosting and judder

- **The still world held straight in camera turns.** While the camera moves, walls, columns and steps are placed by the
  game's own camera and depth instead of being guessed. They no longer bend or wobble.
- **Link and other characters held to their own motion.** A character's outline and place halfway between two frames come
  from the motion the game gives it. What lies behind is taken from the one frame that shows it, which ended the second,
  half-transparent Link beside the real one.
- **Objects close to the camera.** Tree trunks, gravestones and statues left a ghost at their edges when the camera moved
  past them. The depth of the frame before is now kept, so what a near object hides in one frame is taken from the other.
- **180 degree turns.** A snap turn moves the picture by up to a third of its width between two game frames, too far to
  follow by looking at it. Link turned see-through, stood beside himself, and his shield seemed to judder. These few
  frames are now built from the game's motion and depth alone, so Link and his shield stay whole and the turn stays at 60.
- **Navi's glow** moves with her instead of staying behind on the world.
- **Lock-on darkening.** The darkened edges of the screen while a target is locked no longer break off at the sides when
  the camera moves.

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

## Switches

Nothing needs to be changed. These lines can be added to `longshot_env.txt` for testing:

| Line | Meaning |
|---|---|
| `RX_VK_LOSSLESS_MODE=light` | Lossless Scaling's lighter shader set: less GPU time, a little more ghosting |
| `RX_VK_LOSSLESS_FLOW=0.75` | The size the motion is searched at, 0.25 to 1. Built in: full size at 1080p, 0.75 at 1440p |
| `RX_VK_LOSSLESS_GUIDE=0` | Lossless Scaling's frames exactly as it makes them, without the guide |
| `RX_VK_FG_LSG4=0` | Without the fixes for near objects, the lock-on darkening and the speech bubbles |
| `RX_VK_FG_LSG5=0` | Without the 180 degree turn fix |
| `RX_VK_LOSSLESS_DLL=<path>` | Another place for the DLL |

---

## Limits

- **2x only:** one made frame between each two of the game's.
- **A made frame is still a guess.** Very fast movement close to the camera can show small faults at edges, and a few stray
  pixels around Link are possible in the fastest part of a 180 degree turn.
- **The Upscaler stays on AMD FSR 3.1** (the shipped setting). It is what provides the depth and character motion the guide
  needs.

---

## Credits

- **Lossless Scaling** by THS: the frame generation and its shaders. They are not included here.
- **[lsfg-vk](https://github.com/PancakeTAS/lsfg-vk)** by PancakeTAS: worked out which of its shaders reads and writes what.
  That knowledge is what this implementation is based on.
- **The Eden emulator** and **[PS5SX2](https://github.com/Swordpdf/PS5SX2)**: the ports through which that knowledge reached
  this project. An early development version carried files from them; the released code was written anew.
- The guide (`fg_guide.comp`), the 180 degree turn pass (`fg_swing.comp`) and the PS5 integration were made for Longshot
  Oberon.
