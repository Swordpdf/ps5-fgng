# Architecture of FrameGen NextGeneration (PS5 FGNG)

## Parts and who owns what

```
PC, build time                         console, run time
--------------                         -----------------
.comp --glslang--> SPIR-V              loader (own process, resident)
SPIR-V --tools/ngsc--> .ngs              finds console, firmware, game -> game profile
switches.def --> C, GLSL, docs,          launch: memory, display buffers, game patches, FGNG's menu tab
                 menu rows               puts the core into the game; settings, status, hitches, report
ps5-mvfg's patches --> patch table     core (in the game)
Lossless.dll (user's) --> lsfg.ngp       flip hook, GPU layer, pacing, the stage, text layer, hitch ring
                                       generator (in the core): motion | fsr3 | lsfg, one at a time
                                         shader passes and their order; work memory taken when it starts
```

- **No shader compiler on the console.** Shaders are compiled on the PC into `.ngs` files
  (`common/ng_shader_file.h`): machine code plus the few numbers a dispatch needs. The render size is a run-time
  value in the frame block (`shaders/common/ng_frame.glsl`), so one compiled shader serves every size.
- **No Vulkan layer.** `gpu/` writes the GPU command words itself. Part 1 (`ng_gpu_words.c`) is pure and tested
  on the PC word by word. Part 2 (memory, submission, display) is console code.
- **One table of settings** (`switches/switches.def`), three classes: USER, TUNE, DEBUG.
- **A game is data** in `games/<name>/`: how to recognise it, where its hooks, frames and motion are, its patches.

## What the old tree taught (facts NG must respect)

These were read from ps5-mvfg (`main`, V0.10 TEST 5U). They are constraints of the console and the game, not
design choices.

Getting into the game:
- NG's own hooks change no game code: each is a pointer swap in the import table or a virtual table. The import
  table is read-only after start: the page must be made writable first. (The game patches and the pause-menu tab do
  change game bytes: only at the launch, with the game stopped, each only where the bytes are as the game ships
  them.)
- The game's code pages are execute-only. A stub placed in code padding cannot read data next to itself; every
  address it needs is patched into the instruction.
- Memory asked for late, from an injected thread, can fail. Memory is taken early or from a block taken early.
- Display buffers can be added only inside the game's own first buffer registration. To show its own frames NG
  must be there when the game starts. (A test that only draws into the game's own frame does not need this.)
- A write into another process must be split at page borders.

GPU:
- A shader reaches its resource table through a 32-bit pointer. Table, code and fence memory must lie in the
  4 GiB window whose upper address half is 2. Images may be anywhere.
- The CPU must flush its cache (clflush) over every table, code block and constant it wrote before the GPU
  reads it.
- A dispatch that reads what an earlier dispatch wrote needs the barrier between them (stale L1 cache lines
  otherwise: the picture is right where nothing moves and warped where it moves).
- Barrier fence values must rise and must not wrap.
- NG's commands run inside the game's own command buffer, in space reserved at the game's flip. A jump to a
  buffer in NG's memory faulted the GPU.
- Tiled images with mip levels have a measured layout table. NG uses single-level images only.
- Text and overlays on screen must never be in a frame a generator reads: the game's frame is still on screen
  when it is the older frame of the next added one. ps5-mvfg blended its overlays into its copy of the frame.
  NG's text layer (`core/text.c`) draws after the generator, and copies the game's frame into block 2 before the
  text goes in; MOTION, FSR3 and the mix read that copy as the older frame.

## Run time

1. **Launch** (`loader/inject.c` ng_inject_launch, `core/regstub.c`): the loader waits for the game's process and
   puts its blob on the game's display-buffer register import before the game registers. In that one call NG takes
   its work memory and adds its own scan-out buffers. In the same stop the loader applies the game patches
   (`loader/patch.c`, `games/gta6/patches.c`, the players' XML patches through `loader/xml.c`, each entry on or off
   by its `xml_<id>` line in `settings.txt`) and adds FGNG's menu tab (`loader/gametab.c`, all or none).
   `games/gta6/game.c` lifts the game's frame limit for the 120 Hz modes and Unlocked. Patches made at the start
   from a setting's value (the render size, `render`) are data like the table's (`struct ng_patch_plan` `made`),
   checked and applied by the same rules.
2. **Probe** (`core/probe.c`, `core/tests.c`): once the game draws, the core goes in on the flip slot
   (`core/stub.c` in the game's code padding, placed by `loader/place.c`): a probe shader 100 times, a copy test
   compared word for word, a tiling test, the display's frame time measured.
3. **Stage** (`core/show.c`): before each flip of the game the core plans NG's passes into the game's own command
   buffer, then flips one or two added frames and the game's frame. `gen_pick` hands work memory to one generator at
   a time (MOTION, FSR3, LSFG; the mix when none can run). Every ring of per-frame tables has `FRAME_RING` (4)
   places: while that many of NG's frames are still on the GPU, a frame of the game is shown without NG's work
   (`ring_full` in the status), so no place is written while the GPU reads it. `core/layout.h` asserts that the GPU
   block's regions do not overlap. Pacing holds the game's thread on the flip queue
   (`queue`). In Unlocked (`mode=3`) the stage does not start: the game's own flips pass at flip rate 0, with the
   text layer on them, and the game's rate comes back at `enabled=0` and at the stop. The upscaler's table entry (`core/applystub.c`) gives MOTION and FSR3 the game's motion and depth and
   tells NG when the world is shown.
4. **Resident loop** (`loader/main.c` tick, twice a second): settings read again (the preset applied,
   `loader/preset.c`), the pause-menu rows synced both ways, the core's blocks read, `status.txt` every 2 s, the
   hitch ring drained into `hitches.txt`, a report written when asked (`loader/extras.c`). The stop file, a game end
   or `enabled=0` end or pause the stage; the core gives its memory back, the loader waits for the next start.
5. **Between games** (`loader/life.c`, ps5-mvfg's auto-launcher and locks): one loader at a time (lock and process
   name; a newer send replaces an older one while no game runs). At each start, before anything is written:
   `auto_launch=0`, ps5-mvfg running, or a start before that went wrong (the marker `state/unhealthy`, made before
   the first write and removed after 300 shown frames, 300 of the game's frames with `enabled=0`, or a good end) leave the start alone. A game already running
   gets nothing written (TOO_LATE) unless it holds NG's own launch block. Every refusal is a system notification,
   rate-limited; `status-prev.txt` keeps the game before.

### The game's spare data (4 KiB, `shared_bytes` of the game profile)

| Offset | Block | Writers |
|---|---|---|
| 0x000 .. 0x800 | `struct ng_shared` (`common/ng_inject.h`): settings, state, counters, sensors | loader and core |
| 0x800 .. 0x988 | `struct ng_launch` (`common/ng_launch.h`): memory and display buffers from the launch | launch blob, read by the core |
| 0xa00 .. 0xb90 | `struct ng_hitch` (`common/ng_hitch.h`): the hitch ring, 48 entries | core; the loader reads it |
| 0xc00 .. 0xc70 | `struct ng_text` (`common/ng_text.h`): the text layer's block | core and loader |
| 0xd00 .. 0xdd0 | `struct ng_ui` (`common/ng_ui.h`): the game's UI layer for the UI masks | loader names it, core reads |
| 0xe00 .. 0xee8 | `struct ng_apply` (`common/ng_apply.h`): the upscaler hook's words | apply stub, core |
| 0xf00 .. 0xf90 | two game patches' own words (`NG_SPARE_PATCH_LO/HI`): nothing of NG's | the patched game |

Each header asserts at build time that its block ends before the next one. When the core leaves, the loader clears
its blocks (all but the launch block, which stays for the game's life: a later run of the loader finds NG's launch
there and attaches to it).

### Settings

`switches/switches.def` is the one table: USER (settings, a pause-menu row with `NG_MENU`), TUNE (tuning; rows
too), DEBUG (debug build only; constants in the release build). From it come the C struct and parser
(`common/ng_switch.h`), the shader block, `docs/SWITCHES.md` and the menu rows (`tools/gen_gametab.py`). The loader
reads `settings.txt` over the defaults, then a `preset` sets what the file does not set itself. The core copies the
settings from `struct ng_shared` at each frame. Settings marked "at the next start" are read at the launch only.

### The pause-menu tab

`tools/gen_gametab.py` builds, at build time, the rows' records, texts and a small piece of code
(`games/gta6/gametab_gen.c`), with the game's places taken from `games/gta6/gametab.py` (NG's own choices) and
`games/gta6/gametab_vipatch.py` (facts learnt from VI-Patch, the method's source). It places data only in game
memory proven zero on the console and refuses more rows than that holds (21 now). At the launch the loader writes
code into the code padding and data into those places, checks every byte first, and hooks three sites: the text
lookup, the tab list and the page register. While the game runs the loader writes the settings into the rows before
the page is built and reads the rows back only after that, so nothing the game does while it builds reaches
`settings.txt`. The game writes a row's value word as soon as the player steps the row, without X (seen on the console
2026-12-09 on a number row and an on/off row); the loader takes a change after two equal reads, about a second.

With `menu_graphics=1` (off by default) the loader also gives FGNG's tab the game's Graphics page id while the game
runs, so the game's own Graphics rows show in the tab. Every row of a page is taken from the game's row pool (80 rows
on the console), and a full pool stops the game. So the loader first sets the page word of the game's larger Graphics
structure (80 rows) to 0, which leaves it off the page, and then changes FGNG's page words. It does this only while
no row of the pool is in use (the Settings menu is closed) and when the pool holds FGNG's rows, the 33 Graphics rows
counted at most and a margin of 16. After each build of the tab it reads the pool again and gives the tab FGNG's own
page back when more rows are in use than it counted. The page ids and the pool's layout are in
`games/gta6/gametab.py`.

### Frame times

The stage takes one time stamp per shown frame (`show_t1`). The text layer's graph, the counter and the hitch
recorder (`core/hitch.c`) all use it. The hitch recorder's aim is the frame time of the stage's own flip rate (set
when the stage starts), so a mode changed while the game runs does not change it. While the stage is paused the
graph takes its own time stamps; no hitches are recorded then.

## Milestones

Each one ends with a test. A console test is asked for only when the PC cannot answer the question.

| | What | Proves | Test |
|---|---|---|---|
| M0 | Skeleton: settings table, two builds, shader pipeline, GPU words | the build and the rules of the tree | PC (done) |
| M1 | Probe: loader puts a minimal core into the running game; `shaders/probe/fill` runs 100 times into an image of NG's own, each result read back and compared | PC-compiled shaders run on the console; NG's words, table and memory rules are right; injection works | console (done on Pro; base open) |
| M2 | Frame path: launch hook, own display buffers, pacing; shows the game's frames unchanged, then doubled. Found: the system takes two flips in one command buffer of the game, so no present thread is needed; with the flip rate at 0 the game is held by NG's wait on the flip queue | display and timing without any generator | console (done on Pro, 2026-12-09) |
| M3 | MOTION, rule by rule, each with a picture check against the old build; UI masks, scene changes, the three modes | the generator | console (done on Pro, 4K 120 Hz SDR) |
| M4 | Memory by need, measured; budgets in the build | the reason NG exists | console (open) |
| M5 | Settings in the game's pause menu (FGNG's tab, no overlay menu), status, sensors; text layer, hitch log, report, presets | the user side | console (tab and two-way sync done on Pro; text layer, hitch log, report, presets not yet) |
| M6 | FSR3, then LSFG with its separate compiler module (`docs/LSFG.md`) | the other generators | console (FSR3 done on Pro in all three modes; LSFG with real shaders not yet) |
| M7 | Second game profile | "a game is data" | console (open) |

Not yet tested on a console in any milestone: HDR, other output resolutions than 4K, 60 Hz output, the base PS5,
and the single patches (field of view, weather, lighter shadows).

## Budgets (checked in the build once the parts exist)

- Release file under 5 MB.
- Memory under 350 MiB at 4K with two generated frames; aim 250 MiB.
- Frames shown and added delay not worse than the old build.
