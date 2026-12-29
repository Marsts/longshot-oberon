### The renderer profile (PGO) and ThinLTO

The frame rate is limited by one CPU thread replaying the game's draws through the renderer, so the renderer is built
with **profile-guided optimisation** (PGO) from a profile recorded **on the console**, and with **ThinLTO**.
`build.sh` does both by default, using the profile in `ps5/profiles/vk_render.profdata` (4.5.0; the game's hot functions take theirs from `ps5/profiles/vk.profdata`).

| Build | Replay cost per draw |
|---|---|
| No profile | 11.2–11.6 µs |
| With the console profile | 10.7 µs (about −6%) |
| Profile + ThinLTO | 10.1 µs (2,500–2,999 draws: 26.7 → 28.7 fps) |

Those are the figures from when it came in. With the work since, a draw takes about 4.4 µs (4.6.0).

**How it's used.** `ps5/build.py` reads two switches (`build.sh` sets both):
- `PS5_VK_PGO=<file.profdata>`: the renderer's own files (not Eden's recompiler, sirit or Dear ImGui) are
  compiled with `-fprofile-instr-use`, so clang knows which branches and calls are hot. An out-of-date profile is fine:
  functions that changed since it was recorded are simply optimised without it.
- `PS5_VK_LTO=thin`: the same files are compiled to LLVM bitcode and optimised together at the link. Small calls across
  files on the replay path can then be inlined. The linker's LLVM must not be older than the compiler; the bundled
  clang and lld are the same version (18.1.8).

**Recording a new profile** (after renderer changes, to get the full gain back):

1. Build a counting title:
   ```bash
   PS5_VK_PGO=gen bash build.sh
   ```
   (Run `bash build.sh` once first, so the lifted game is in `work/`.) To profile the game's hot chunks in the same recording as the renderer, run `PS5_PGO=gen PS5_VK_PGO=gen bash build.sh`. This title runs slower: it counts every branch.
2. Copy it to the console and tell it where to write the profile. `longshot_env.txt` doesn't accept paths, so use a
   `longshot_test_env.txt` in the title folder: copy your full `longshot_env.txt` into it (it replaces the normal
   file entirely) and add `HOS_PGO=/app0/vk.profraw`.
   With `HOS_PGO_PLAY=1` beside it nothing has to be done by hand (steps 3 and 4 fall away): the counts start once the game's
   world has been drawn for a couple of seconds, and the file is written after every 45 seconds of play. Play, close the
   game, copy the file.
3. Start the game and load your save. Create an empty file `/app0/vk.profraw.reset` (this drops the counts from
   loading), then play 10–15 minutes of normal play: the first forest, the open field, the market, a few area changes.
4. Create an empty file `/app0/vk.profraw.dump`. The title writes `/app0/vk.profraw`.
5. Copy `vk.profraw` to the PC and convert it:
   ```bash
   deps/llvm/bin/llvm-profdata merge -o ps5/profiles/vk_render.profdata vk.profraw   # the renderer's; vk.profdata: the game's, from a run with PS5_PGO=gen
   ```
6. Delete `longshot_test_env.txt` from the console and run `bash build.sh` again. The renderer recompiles with the
   new profile, and the build log says `ps5: the renderer built with the profile ...`.

Of the game's own code, the 4,157 busiest functions (Longshot's list of 680 and what a console run showed beside them) are
compiled at `-O2` with a profile of their own: `ps5/profiles/hot_funcs_longshot_v4.txt` and `ps5/profiles/vk.profdata`.
