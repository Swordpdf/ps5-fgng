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
VI-Patch's patches --> optional table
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
  text goes in; MOTION, FSR3 and the mix read that copy as the older frame. One exception: NG's mark over the game's
  VI, when it is all the layer draws, goes in without the copy (see The pause mark).

## Run time

1. **Launch** (`loader/inject.c` ng_inject_launch, `core/regstub.c`): the loader waits for the game's process and
   puts its blob on the game's display-buffer register import before the game registers. In that one call NG takes
   its work memory and adds its own scan-out buffers. In the same stop the loader applies the game patches
   (`loader/patch.c`, `games/gta6/patches.c`; VI-Patch's optional ones, `games/gta6/patches_vipatch.c`, each by its
   `patch_<id>` line in `settings.txt`, docs/PATCHES.md; the players' XML patches through `loader/xml.c`, each entry
   on or off by its `xml_<id>` line) and adds FGNG's menu tab (`loader/gametab.c`, all or none).
   `games/gta6/game.c` lifts the game's frame limit for the 120 Hz modes and Unlocked. The 120 Hz modes need a
   120 Hz screen, and the system says so only inside the game, at its first registration (`core/regstub.c` asks at
   every start, after the launch patches are in). The answer is kept for the next start (`loader/screen.c`,
   `state/screen.txt`): a 120 Hz mode on a screen known to have none starts as 30 to 60 (`ng_mode_launch`: no frame
   limit lifted, no 120 Hz asked, the patches' autos as for 30 to 60). A start that learns it only then runs as 30 to
   60 all the same (`ng_mode_run`, common/ng_launch.h): the core shows by it (`mode_run`), the banner and `status.txt`
   `mode_run=` say why; the game's frame limit stays lifted for that start, and the upscaler's and graphics' autos
   (code) stay until the next start. With the trial switch `limit_back=1` the loader also puts the game's frame step
   back (data, the profile's `unlock_data`) as the game's own writers store it, 1.0 / N; N (the profile's
   `step_count`) is not in the dump, so it is read, read only, at every start with the frame limit lifted
   (`status.txt` `frame_step_count=`) until the console shows what it is. An error code from the system's question is
   kept as "no 120 Hz": one failed question makes the next start a 30 to 60 one, and the start after it asks again. The setting `mode` is never changed. Patches made at the start
   from a setting's value (the render size, `render`) are data like the table's (`struct ng_patch_plan` `made`),
   checked and applied by the same rules. The console's model, the presets and the mode a start is made for are
   decided in the launch stop (`loader/main.c` decided, `loader/screen.c` ng_console_decide): the direct memory the
   loader reads is the console's only with a game running (before it, the very first start on a Pro took the base
   PS5's mode), and `state/console.txt` keeps the answer for a reading that is not plausible. A game whose "is a PS5
   Pro" check (`struct ng_game` `pro_check`) answers "no" already (`31 c0 c3`: another tool told it base PS5) takes
   the base PS5's side for that start, presets and patches; NG writes nothing to the check (no `pssr-on`), and
   `state/console.txt` is not written from that answer. There is no setting for it. `status.txt` `console=`. The
   check is read again in the probe's stops: a tool that writes it only after NG's launch stop (the PS Patch System
   may) is noted there (`loader/screen.c` ng_console_seen), but that start keeps the side the launch stop decided, as
   its mode, frame limit and patches are in already. The detection decides the side only for writers that run before
   the launch stop.
2. **Probe** (`core/probe.c`, `core/tests.c`): once the game draws, the core goes in on the flip slot
   (`core/stub.c` in the game's code padding, placed by `loader/place.c`): a probe shader 100 times, a copy test
   compared word for word, a tiling test, the display's frame time measured. With `intro=1` it goes in earlier, for
   the logo, and frame generation waits (`fg_hold`, see The intro).
3. **Stage** (`core/show.c`): before each flip of the game the core plans NG's passes into the game's own command
   buffer, then flips one or two added frames and the game's frame. `gen_pick` hands work memory to one generator at
   a time (MOTION, FSR3, LSFG; the mix when none can run). Every ring of per-frame tables has `FRAME_RING` (4)
   places: while that many of NG's frames are still on the GPU, a frame of the game is shown without NG's work
   (`ring_full` in the status), so no place is written while the GPU reads it. `core/layout.h` asserts that the GPU
   block's regions do not overlap. Pacing holds the game's thread on the flip queue
   (`queue`), at most 4 display frames a frame; a frame whose hold ran out is counted (`pace_full`), and with the trial
   switch `pair_drop` it shows the game's frame alone, ps5-mvfg's queued-pair drop. The timing is ps5-mvfg's EARLY one
   (the added frames and the game's frame k flip at frame k's own flip); his LATE timing is not ported. In Unlocked (`mode=3`) the stage does not start: the game's own flips pass at flip rate 0, with the
   text layer on them, and the game's rate comes back at `enabled=0` and at the stop. The upscaler's table entry (`core/applystub.c`) gives MOTION and FSR3 the game's motion and depth and
   tells NG when the world is shown.
   Anti-Lag (setting `anti_lag`, off by default as in ps5-mvfg) is ps5-mvfg's pre-input pacer v3 (`core/antilag.c`):
   the game's import of scePadReadState points at a blob in the code padding (`core/padstub.c`, `common/ng_pad.h`),
   which calls the core before each read of the controller. While the stage shows, the read waits until just in time
   for the GPU's end of the frame in flight or for the next flip the flip queue lets go. NG has no thread that waits
   for the GPU: a frame's end is taken at the last look at the stage's end marker that did not see it yet (at the
   flip, the queue's waits, the read and the wait's naps), so NG waits less than ps5-mvfg would, never more.
   `status.txt` `anti_lag=`, `game_pad=`.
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
| 0x000 .. 0x740 | `struct ng_shared` (`common/ng_inject.h`): settings, state, counters, sensors | loader and core |
| 0x740 .. 0x800 | `struct ng_webqr` (`common/ng_webqr.h`): the settings page's address, its code and its QR code's modules, for the screen | loader; the core counts its frames |
| 0x800 .. 0x9a8 | `struct ng_launch` (`common/ng_launch.h`): memory and display buffers from the launch, NG's menu block | launch blob, read by the core and the loader |
| 0x9c0 .. 0x9e8 | `struct ng_pad` (`common/ng_pad.h`): the controller read's blob, for Anti-Lag | loader, blob, core |
| 0xa00 .. 0xb90 | `struct ng_hitch` (`common/ng_hitch.h`): the hitch ring, 48 entries | core; the loader reads it |
| 0xc00 .. 0xc80 | `struct ng_text` (`common/ng_text.h`): the text layer's block | core and loader |
| 0xc80 .. 0xcd8 | `struct ng_live` (`common/ng_live.h`): the live render's mode and what the size blob saw | loader; size blob |
| 0xd00 .. 0xdd0 | `struct ng_ui` (`common/ng_ui.h`): the game's UI layer for the UI masks | loader names it, core reads |
| 0xe00 .. 0xef8 | `struct ng_apply` (`common/ng_apply.h`): the upscaler hook's words, the LOD bias's | apply stub, core, loader |
| 0xf00 .. 0xf90 | two game patches' own words (`NG_SPARE_PATCH_LO/HI`): nothing of NG's | the patched game |

Each header asserts at build time that its block ends before the next one. When the core leaves, the loader clears
its blocks (all but the launch block, which stays for the game's life: a later run of the loader finds NG's launch
there and attaches to it). The live render's block and the upscaler's piece also stay when the game's size entry
still points into that piece (below).

### Live render size (ps5-mvfg's Upscaling page)

On the game's TAA (base PS5, or a Pro with `upscaler=4`), settings `live_taa`, `live_render`,
`live_output`, `lod_bias` and `live_keep` change the render and output size while the game runs, as ps5-mvfg's
`upscale_live.inc` and `lod_bias.inc` do. The upscaler's piece in the padding holds a second blob, `core/sizestub.c`, after the apply
blob. `loader/live.c` (each tick of the resident loop) puts it into entry 10 of the TAA upscaler's table, the size
function, with the game held. The blob calls the game's function, then stores the wanted render and post scales
(never above the start's). A new mode is taken only inside the game's device reset, which the loader asks for by the
game's own request byte, under ps5-mvfg's conditions and retry rule (3 at once, then 12 every 5 s). Going back to 0
returns to the start's size through a reset, then takes the entry out. If no reset takes it, the entry stays ("stuck"),
and at the stop the piece and the block stay for the game's life. The core makes new frame sets when the image size
changes (`core/motion.c`).

`lod_bias=1` is the AUTO texture detail: the apply blob writes the sampler mode 1 before the game's apply while the
render is narrower than the output, and puts the game's own mode back after. Every game address is in the profile's
`live` places, each checked against the game's code (`proof`) before anything is written. At each game start, without
`live_keep`, the three size settings go back to 0 in `settings.txt`. All of it is off by default, and nothing turns it
on but a tester's lines in `settings.txt`: ps5-mvfg's base PS5 PERFORMANCE preset (the TAA from 1080p, kept) and his
Pro started on the game's TAA (`live_taa=1` at 720p) are left out until a console run proves the reset path.
`live_output=1` is post-chain scale 1.0, the display's size (3840 x 2160 on a 4K TV, 1920 x 1080 on a 1080p TV),
with the GPU memory budget lowered as ps5-mvfg lowers it; try it last.

The heat haze fix (ps5-mvfg #194, `haze_fix`, off by default): once after each change of the haze's distortion input,
and only after a reset that went through NG's size blob, the loader clears that image with the game held. It differs
from his: he clears on the render thread in the same frame, after a check that the image lies in one CPU-writable
mapping, and also after the game's own resets on PSSR. NG clears at its next tick, only where the live render is
usable, and writes the image by the system's debugger call only (`loader/inject.c` live_wr_sys), never by the
page-table way, which ignores page protection. Where that call cannot write (firmware 11.60), nothing is cleared and
`status.txt` says so. Each hold (a mode change, a clear) stops the whole game for a moment: a short hitch.

The size entry stuck at the stop: the upscaler's piece stays in the padding for the game's life. A later attach of
the loader to the same game then usually finds no room for a second piece (the padding has few free stretches that
large) and stops with NO_ROOM, saying so; frame generation comes back at the next game start.

Not ported: ps5-mvfg's L3+R3 effect fixes (its descriptor and memory re-point), so that effect may show tiles at a
lower render.

### Settings

`switches/switches.def` is the one table: USER (settings, a pause-menu row with `NG_MENU` under an `NG_SECTION`),
TUNE (tuning; rows too), DEBUG (debug build only; constants in the release build). From it come the C struct and parser
(`common/ng_switch.h`), the shader block, `docs/SWITCHES.md` and the menu rows (`tools/gen_gametab.py`). The loader
reads `settings.txt` over the defaults, then a `preset` sets what the file does not set itself. The core copies the
settings from `struct ng_shared` at each frame. Settings marked "at the next start" are read at the launch only.

### The settings page

`loader/web.c` serves NG's settings to a browser on the console's network: one page (`web/index.html`, with this
build's settings table put into it by `tools/gen_webui.py`, gzip, about 15 KiB of the loader) and a few answers:

| Request | Answer |
|---|---|
| `GET /` | the page |
| `GET /logo.bin` | NG's start-screen mark as the text pass gets it (`tools/gen_sunset.py`): the page draws it as its logo and its icon. The loader finds it inside the core's image, so it is carried once |
| `GET /api/state[?k=<code>]` | every setting of this build as JSON, each with "the preset sets it", the game's state, and whether the code is right |
| `POST /api/set?k=<code>&name=<setting>&value=<number>` | one setting, checked against the table, then `ng_settings_set`: the call a row of the game's menu makes. Answers as `/api/state` |
| `GET /status.txt?k=<code>`, `GET /report.zip?k=<code>` | the files as they are |

Nothing else of the console can be read or written through it: paths are these fixed names, a setting is a name of
the table with a number in its range. A change needs the page's code (6 digits, `web-key.txt`): a web page of
somebody else's that the player's browser has open cannot know it. After 5 wrong codes in a row no code is taken for a
minute. The address and the code are in `web.txt`, never in `status.txt` (which goes into a tester's report).

It takes no thread and no memory while it runs: one listening socket and up to 4 clients with fixed buffers (about
26 KiB of the loader's own data), none of them blocking, served from the loader's long waits in place of each sleep
(`ng_inject_idle`): the wait for a game, the loop while the core stays, the waits between games. Not in the stops of
the game's start, nor while the core is handed over. The game's memory is not touched by it at all.

**The QR code** (`web_qr`, the row "Phone Settings (QR Code)"): the loader makes the code of
`http://<address>:<port>/?k=<code>` (`common/ng_qr.c`: versions 1 to 4, level L, byte mode; read back in the build by
the test's own reader and by OpenCV's) and writes its modules, the address and the code into `struct ng_webqr` in the
game's spare data. The core draws it with what the text layer has: a box, three lines of text, and the code as a
picture in the place of the intro's sunset picture (`core/text.c qr_step`: only once the intro is over and no frame
in flight reads the place; from then on this core's intro is the outline), read bilinear by the same pass, no new
shader. The panel stands in the lower right of the frame, where the FGNG tab has nothing (`core/textinfo.c
qr_panel`). 10-bit frames have no picture pass: the panel shows the address and the code as text. The loader puts
`web_qr` back to 0 once a browser came with the code, after 90 s, or at once when there is no address to show.

### The pause-menu tab

`tools/gen_gametab.py` builds, at build time, the rows' records, texts and a small piece of code
(`games/gta6/gametab_gen.c`), with the game's places taken from `games/gta6/gametab.py` (NG's own choices) and
`games/gta6/gametab_vipatch.py` (facts learnt from VI-Patch, the method's source). The tab is "FGNG Settings"; its rows
come in the order of the `NG_MENU` lines, each under the header of the `NG_SECTION` line above it (a section is the
records' section key `ng_sec_<id>` with an order counting down from 0x7FFFFFFF in line order). The first `BASE_ROWS`
(20) rows go in game memory proven zero on the console, as before; the rest go in NG's menu block (below). The
generator refuses a page of more rows and section headers than `PAGE_ROWS_MAX` (64; a header is counted as a row,
since the console has not shown that it takes none). At the launch the loader writes
code into the code padding and data into those places, checks every byte first, and hooks three sites: the text
lookup, the tab list and the page register. A fourth site, the game's texture lookup, is hooked only with
`pause_image` 1 or 2 (route `NG_GT_IMAGE`, below under "The pause image"). While the game runs the loader writes the settings into the rows before
the page is built and reads the rows back only after that, so nothing the game does while it builds reaches
`settings.txt`. The game writes a row's value word as soon as the player steps the row, without X (seen on the console
2026-12-09 on a number row and an on/off row); the loader takes a change after two equal reads, about a second.

NG's menu block holds the rows past the first 20: their value words, row blocks, records, and the text objects and
strings of their titles and descriptions (`common/ng_gametab.h`, the head at +0 with the magic "FGNGMEN1"). Their
text keys are one run from K0 = joaat("fgng_menu_keys"), title and description of each row, so the text piece
answers them with one range compare; the generator refuses a run that wraps, holds 0 or meets an image key. The
loader asks for it at the launch stop (`struct ng_launch` `menu_bytes`, only when NG takes its own blocks at this
start and the rows have FGNG's own tab); the launch blob takes it at the game's first register call with the same
direct-memory call as NG's other blocks (type 12, aligned to 128 KiB, read and write for CPU and GPU) and never
frees it, since the game's menu may point into it for the game's life. One word publishes it: the code's word MENU in
NG's data (`MCALLS` beside it counts the builds of FGNG's page that added the block's rows). The loader checks the
address the blob gives (not in the image or the shared block, aligned, the size it asked), that the block reads all
zero, writes its content with the settings' values, reads all of it back, and only then, with the Settings menu
closed and the game's row pool holding every row, header and 16 rows to spare, writes MENU, last. The code reads the
block only through MENU: while it is 0 the register piece adds the image's rows alone and the text piece answers no
block key, so every refusal leaves the 20 rows working (`status.txt` `game_menu_block=` says taken or refused and
why, its size and how many rows are on). A later run of the loader never fills a block: it takes the block's rows
over only when MENU is the block the launch block names and the block holds what this build would write, values
aside. Not proven on the console yet: that a section header takes no pool row (hence the cap counts it), and the
whole block path (`work/reports/settings-tab-recipe.md`, its console probes).

A row with named values is a number with the names in its description, unless it borrows a list. The game's Stepper
rows show their option by name through an option list: a map from option index to a text key, found by the list id
in the row's kind attribute (`work/reports/lists-design.md`, route C4). A list that no screen of the game shows can be
borrowed: the row gets kind 2 (Stepper), the list id and its range, and NG's text hook answers the list's text keys
with FGNG's option names, as it answers NG's own keys. Nothing more is written into the game. The lists are the game's
run-time data, so `games/gta6/gametab.py` `BORROWED_LISTS` (list id: the text keys of options 0, 1, ...) is filled
only from the read-only console probe `runs/listprobe.py` (the registry of lists, every tab's rows taken away, keys
that only one list uses), with lists of 2 to 5 options; empty, every row is as before. A named row takes the first
free list of exactly its option count, in the page's order, and only a row `BORROW_ROWS` names (one of the first 20:
a block row never takes a list): Generator alone until its
screen check on the console (`lists-design.md` 4.2 step 8). The generator refuses every list id the game's own row
attributes name in its code and those the console's census saw (`LISTS_TAKEN`), and a key that two lists share or
that is one of NG's own. NG answers a borrowed key wherever the game
asks for it, so a key the game also uses outside the lists would show FGNG's name there: the probe cannot see such
uses. `status.txt` `game_menu_lists=` names the rows that have a list.

The tab piece also adds a second tab "FGNG Graphics" with the game's own Graphics page (a page with no tab on PS5);
FGNG's rows stay in the tab "FGNG Settings". It is always there while NG runs (the owner's decision after its console
run of 2026-12-09): `menu_graphics` is a DEBUG switch with default 1, a constant in the release build; only the debug
build can set 0 to compare. Every row of a page is taken from the
game's row pool (80 rows on the console), and a full pool stops the game. The Settings screen builds one page at a
time and frees the rows of the page before, so the pool must hold the largest page: the whole Graphics page takes
about 115 rows. At the launch stop, only while the game has not made its pool yet, the loader puts in a patch that
makes the pool 3 times larger. While the game runs it reads the pool and turns the tab on (a word of NG's code) only
while no row is in use (the Settings menu is closed): with the whole page when the pool holds it and a margin, else
without the game's first Graphics structure (80 rows), whose page word it sets to 0 first. After each build of the
Graphics page it reads the pool again and turns the tab off for the game's life when more rows are in use than it
counted. `status.txt` says which (`game_menu_graphics=`), and whether the pool was made before the launch stop
(`game_menu_pool_start=`). The page ids, the pool's layout and the patch are in `games/gta6/gametab.py`.

The game's PS5 text data has no titles for the Graphics page's rows, so NG's text hook answers their title keys with
English titles (`games/gta6/graphics_titles.py`, `docs/GRAPHICS_TITLES.md`). The tab shows only the 55 rows of use on
a PS5, each with a range (the owner's decision of 2026-12-09): each time the loader turns the tab on it writes 21 words
of the game's own data (route `NG_GT_PRUNE`): page words set to a page id no page has, member records pointed at an
attribute object of NG's per row, two level bounds raised to the PS5's level 4, and an object of NG's with a u32 bound
for Anisotropic Filtering. NG's objects (code `ovr_get` in `games/gta6/gametab_caves.S`) pass every question on to
the game's own object; a hidden row's object gives the page id no page has only to the member add's page question,
so the game's settings code sees the row as it ships. Each word is written only where the game's bytes or NG's are read; a write
that fails puts the game's bytes back and refuses the tab. The DEBUG switch `menu_graphics_all` writes the game's
bytes back (every row). The
image's texts, FGNG's own and these, are one key list, lowest key first and padded with 0xFFFFFFFF to a power of
two; the text piece finds a key by bisection (at most 34 instructions for a key that is not NG's, then the menu
block's range compare). The generator refuses a title key twice or one that is any other key NG answers.

### The intro

With `intro=1` NG shows its logo, NG's mark FGNG, large in the middle of the screen while the game shows black at its
start (the logo movie skipped by `skip_intro`), and fades it in and out (`core/textinfo.c` intro, ti_intro_step). It
is the same mark that takes the place of the game's VI on its pause menu (see The pause mark): outline capitals in the
VI's pink, RGB 255 131 185, with sharp corners. The letters are a distance field of 236 x 72 bytes after the glyphs in
the font file (`tools/gen_font.py`, NG's own geometric capitals as polygons, nothing of the game's). Each letter's
stroke is made there as a polygon too: the letter's shape less the same shape moved in by 2 field texels on every
side, its corners mitred (each side's line moved in, the next side's line cut there; a short side of a round part
that turns round when moved in is dropped). Each byte is the distance to the strokes' edges, 16 steps a field texel,
below 128 inside a stroke, and the pass fills what is inside with a soft edge one frame texel wide. So the corners are
sharp inside and out, as the VI's, at any size, only as soft as the field's bilinear reading (about one field texel).
Here the logo is about a third of the frame wide (1180 x 360 texels at 4K: 5 texels a field texel, a stroke of 10).

When NG can first draw: without the logo the loader puts the core in 10 s after the game's first display
registration (the launch; `debugger_wait` more while a debugger payload runs), the probe and the copy and tile tests
take some seconds more (the console's blackbox of 2026-12-09: about 7 s from "the core is told to go" to "the core
runs and stays"), then `MEASURE_FLIPS` frames of the game: on the console the logo came too late for the black
screen. So with `intro=1`, at a start NG launched, the core goes in early: as soon as the game's flip import is linked
(the PLT links it at the game's first flip, of its black screen; before that the probe would take the slot for
another tool's hook), within 10 s of the launch, else the usual way. It goes in with the flip's hook alone and
`struct ng_shared` `fg_hold` 1: the probe and the two tests run, then the core stays in `NG_COPY_HELD`, where the text
layer alone draws on the game's own flips (`core/show.c`, `core/text.c` text_side, the copy into block 2 kept as when
paused). No flip rate, no added frame, no generator memory, no banner (the logo keeps the time limit of a hooked game
while held, as the upscaler's hook is not in yet). Frame generation keeps the waits of before, counted from the
launch's end (`loader/life.c` ng_life_hold_step: 10 s, then `debugger_wait` while ps5debug's port is taken); then, in
one stop, the loader puts in the upscaler's entry (with the UI layer's notes) and the controller read, writes
`fg_hold` 0, and the core measures and shows as before, the logo up through the measure (`loader/inject.c`). Their
place in the code padding is found when the core goes in and held meanwhile with `0xcc` bytes (`loader/place.h`
ng_place_hold), so a tool that looks for zero bytes over the waits finds it taken; at the release the blobs go in only
when every held byte is still NG's, else frame generation comes without the two hooks (`status.txt`
`upscaler_hooked=`, `game_pad=`), and the end clears only the bytes NG put there. What
`debugger_wait` keeps away from the moment a debugger's tool writes into the game (ps5-mvfg: his module's memory,
shaders and hooks at the world's first frames crashed the game) stays away from it: the core's own memory (its region
and GPU block) is taken over the black screen, long before the world, and the upscaler's and the controller's hooks,
the flip rate, the stage and the generators' memory still come only after the waits. 10-bit frames (registered 0x81)
while held: no logo (`NG_INTRO_DEPTH`): their depth is decided only on the stage (`core/hdr.c`). `status.txt`
`core_early=` says whether the core went in early and when frame generation came; `text_intro=` ends with whether NG
could draw before frame generation. How long the game stays black after the launch is not in any log yet. So the
logo never assumes black: from its first frame it is laid out
unseen (alpha 0) and the pass counts, under the logo, one texel in 8 x 8 of the frame as it was before the pass drew,
only 3 field texels or more off the strokes (outside the letters or inside them), where the pass leaves the frame as
it is (so a buffer the game shows again without drawing it, which still holds NG's logo, is not counted as the game's
picture), into binding 4 (a place for each target in the frame's ring place; `core/text.c` seen_read reads it back
when that ring place comes round again): the black texels into its word 0, the others into word 1, so the samples are
the two together. (Until 2026-12-09 the core read word 0 as the samples, so "lit" was lit / black: the console's
"lit 229222 of 1000", "413400" and "7491" were 2063, 2067 and 1828 lit of 2072 samples, one 4K frame under the old
logo. `tests/host/inject_text.h`'s stand-in now counts as the shader does, with a picture of 159 lit and 1 black of
each 160: "lit 993 of 1000", which the old reading made 159000.) More than 1 in 64 not black is the game's own picture
(ti_picture). Black at a measurement: the logo fades in. The game's own picture at the first look: NG keeps looking,
unseen, and the logo still comes when black follows within 3 s of the first look (the game's first frames may hold a
picture before its black screen), three measurements of black in a row (a short dip to black between two of the
game's pictures, as between splash cards, is not its black screen); the picture all that time, the world already
running, or no answer within 1 s: no logo. Shown, it stays until three measurements in a row see the game's picture, but 2 s at least;
until the world runs (the upscaler in each frame for 1.5 s), at once; or until the time limits of before (120 s, 10 s
without the upscaler's hook). The world's check needs 1.5 s of the upscaler's calls and the fade takes 0.8 s, so the
logo can sit over the world for up to about 2.3 s, as the small logo before it did. A dark picture (fewer than 1 in 64
texels above 0.1) counts as black: a dark loading screen keeps the logo until the world or the time limit. In HDR the
0.1 applies to the encoded 10-bit value and is not calibrated (the deferred HDR test). A buffer the game shows again
without drawing it gets the logo again over the one before, at the same place: no change once the logo is fully in;
while it fades, the logo is mixed in twice there and looks a little brighter for that frame. A refusal keeps its line
under the logo. `status.txt` `text_intro=` says why it ended (or `not over yet`), how long it was up (or `never
shown`), how long after NG could draw the game's picture came while the logo was up, and the last measurement and the
first (NG's first look), each per 1000.

The font's place holds 32 KiB: the glyphs take 15 KiB and the field 16.6 KiB (416 bytes are left), so a larger field
needs a new place.

The sunset look (`intro_style=1`, the default: the owner chose it; 0 is the outline; a USER switch with no menu
row): the same logo as bold filled capitals with a sunset inside them, in the same place, as high, with the same fade
in and out and the same measurement of the black screen. The picture is made at build time by `tools/gen_sunset.py`
(Python standard library only, no picture file; the Makefile makes `build/text_sunset.bin` as it makes the font): the
mark's own letters (`tools/gen_font.py` mark_letters) set closer, 9 design units apart in place of 14.5; inside them a
sky from deep violet through magenta and pink to orange and gold, a large pale sun low in the N, a low far shore with a
few small hazy far palms, a sea from gold through peach and rose to deep violet with ripple lines and a broken trail of
light under the sun, three near palms nearly black, each a little different in tone; a thin pale line round every
letter. A part of a palm (a frond, or a trunk with its crown) shows only in the letter it grows from, and in another
letter only when that letter holds 45 % of it: no lone frond tips across a gap. `gen_sunset.py --png out.png --size
WxH` draws the same scene at any size for a person to look at.

The picture is 564 x 180 texels of one byte, an index into 256 colours RGBA8 already multiplied by their alpha, with a
head of four words: 102,560 bytes (`core/text.h` TEXT_PICTURE_*). Why so: the letters stand 160 texels high, as the
outline's letters do in the intro on a 1080p frame (320 frame texels at 4K), so on a 1080p frame a picture texel is a
frame texel and at 4K two, read bilinear by the pass (the edges then as soft as a 1080p picture on a 4K screen). RGBA8
at that size would take 406 KiB, at the 4K size 1.6 MiB; 256 colours found by a median cut of the picture's own colours,
the picture dithered onto them (Floyd-Steinberg), keep its gradients free of bands at a quarter of RGBA8's size. Index 0
and 1 draw nothing; 0 also means nothing of the picture within 3 texels. Its place: NG's GPU block 0x1a0000 ..
0x1bffff, the last 128 KiB of FSR3's region, which FSR3 never used (its places end at 0x17c800; `core/layout.h` asserts
the borders, `tests/host/layout_test.c` BREAK 7 and 8). `core/text.c` ready copies it there once with the font, when
the block is large enough, the file is as `core/text.h` says and the 8-bit pass has its binding 5; else the intro shows
the outline whatever `intro_style` says. The core image and the loader carry the picture too (102,560 bytes more).
The grid's words 242 and 243 hold its box (`core/textinfo.c` intro: as high as the outline's box, 1128 x 360 layout
texels in the middle, on an even layout texel), word 244 the palette index whose alpha fades it, and the outline's
words are 0 then. The pass (`shaders/text/text.comp` picture) reads the index of the nearest texel and the four around
the point (five words and four colours a frame texel, only inside the box) and lays the colour over the frame with the
fade: about 406,000 frame texels at 4K, 101,520 at 1080p, only while the intro is up. Its measurement of the frame is
the outline's: one texel in 8 x 8, only where the nearest picture texel has index 0, so never under what the pass draws
(`tests/host/text_test.c` reads the picture as the shader does: none of its samples lies under the picture; 2133
samples at 4K, 515 at 1080p, about as many as the outline's 2072). Only on 8-bit frames: the 10-bit pass has no
binding 5, and its colours would need their own mapping to the 10-bit encoding (as the text's paper white), not done;
on 10-bit frames the intro shows the outline.

### The pause mark

With `pause_mark=1` (the default; a USER switch with no menu row) the front page of the game's pause menu shows NG's
mark FGNG at the top left in place of the game's VI, in the VI's style: the same pink outline of the same stroke, the
letters' left and top edges where the VI's are and as high, the G over the VI's I. Measured on a console capture (4K
output, looked at as 1920 x 1080): the VI's stroke 2.85 texels, its box x 32.6 to 157.8 and y 45.7 to 138.0, on a flat
panel of RGB 24 24 36 that fills the left 544 texels; the menu's entries start at y 230. NG's mark runs to x 361.
Everything scales with the output's height (`core/textinfo.c` ti_mark: 16:9 outputs up to 3840 wide; on any other the
VI's place is not known and there is no mark).

NG does not read the game's state for it. In each frame the layer draws into (while `pause_mark=1`, 8-bit frames,
the tile test passed, the text pass now runs into every frame shown), `core/text.c` runs the text pass twice into each
target: first as the probes, one group of 8 x 8 (its frame block's phase 1, `PROBE_BLOCK`), which reads 14 texels of
the frame as it is before anything of NG's is drawn into it: 4 pink probes (each the most pink of 3 texels down a
column at 1080p, 5 at 4K: near the line from the panel's colour to the pink, at least 70 % of the way), and 10 panel
probes (each channel within 14 of the panel's), 4 of whose colours make the cover's colour. Each probe that passes
adds one to word 2 of the target's counts. Then as the pass: inside the cover's box (the VI with 3 texels around it)
it paints the cover's colour and inside the field's box it draws the mark, both only when all 14 passed. The probes'
run is its own dispatch, done before the pass starts (the dispatch's flush), so every group of the pass decides from
the frame as it was, though the pass itself draws over probe texels (the mark, the counter's backing): there is no lag
and no frame of the CPU's in the decision. The cost: one group of 64 invocations and a dispatch more a target, and the
pass over both boxes (about 680 x 210 texels at 4K) where nothing else is drawn. With the mark alone in the grid
(`TEXT_MARK_ALONE`, set by `core/textinfo.c` ti_compose: no counter, banner or intro) and the probes failed, each group
of the pass reads one count and leaves before it reads the frame. With anything else in the grid each texel of the
pass reads the frame and runs the rest of the pass, as without the mark. A texel the pass leaves as it was is not
written back (in any frame, with or without the mark). The pass covers one box over everything it draws, so the mark at
the top left with the intro in the middle or a banner at the top right makes that box much larger (at 4K with the
intro about 2456 x 1180 texels in place of 1180 x 360, with a banner about the frame's width by 290 rows): this is
accepted, as both come only in the first seconds of a start and the counter sits at the top left over the mark
anyway; a dispatch of its own for the mark would cost one more dispatch and flush a target in every frame. Nothing is
touched when the VI is not there: every probe must pass, the panel's
colour at 10 places and the pink at 4. The counter (`fps_counter`) and the intro draw over the mark; the probes read
the frame before either.

The probes sit where the VI and NG's mark look alike: the pink ones where the VI's stroke and the mark's lie on each
other (the V's top over the F's top, the I's top and bottom over the G's), the panel ones clear of both (inside the I,
between and inside the V's arms, around). So a frame with the mark in place of the VI, and an added frame made from
one frame of each (the generators' older frame may hold the mark: with the mark alone in the draft the game's frame
is not copied into block 2 first, as that copy costs a whole frame's bytes each frame), still pass, and the cover
hides whatever the generator put there; outside the cover the mark is drawn over the same texels again. A slightly
blurred added frame passes too: the pink probes take the best of a few texels, and the panel probes are 4 or more
texels off any stroke. Measured against the capture (a script outside the tree, as the capture is the game's picture):
the VI passes, a frame with the mark passes, a half and half mix of the two passes, the VI moved by 2 texels right,
left or down or by 1 each way passes, moved 2 up fails; the panel without the VI fails, black fails.

Not in 10-bit frames: the VI's colours there are not measured (`text_hdr` has no mark, and the CPU puts none in the
grid). `status.txt` `text=` counts the frames that got the mark (`mark N`).

### The pause image

`pause_image` (a USER switch, 0 to 2, default 0, no menu row, read at the game's start) changes the VI at its source
instead of painting over the frame (with it, leave `pause_mark=0`). The pause menu draws its VI from a texture of one
of the game's texture dictionaries: key 0xF12C8D5E71C5119B, hash 0x8803478E (joaat of its name, "index_options_main").
Every request for it goes through the game's texture lookup at 0x8CF0D10, which takes the dictionary key in rdx and
the hash in ecx. With 1 or 2 the loader, in the launch stop after the rest and on its own, writes the code's word
IMG_MODE and then a jump and 4 nops over the lookup's first 9 bytes into the piece `img_hook`, all or none, and only
where those 9 bytes are `55 53 44 8b 15 27 17 aa 05`, as the game ships them. The piece passes every other request:
it replays the 3 instructions it took (push rbp, push rbx, mov r10d from the texture store's count) and goes back to
0x8CF0D19 with every register as it came.

- `pause_image=1`, the proof: for the VI's request the piece sets ecx to 0x22160851, one of the same dictionary's row
  icons, and goes on into the game's own lookup. The menu then shows that icon in the VI's place.
- `pause_image=2`: once the loader has built NG's own texture object (IMG_OBJ not 0), the piece answers the VI's
  request with it as the lookup's own end does (0x8CF0DF2): ecx the flags, xmm1 the rectangle turned, rsi the
  object, edx and r9d 0, r8d 0x3FFFFF (no dictionary slot to hold), then into the game's image maker 0x8CF0E10. Before
  it writes the hook the loader checks the bytes of that end and of the maker's two slot checks.

The tick builds NG's object once the pause menu's dictionary is loaded (the first opening of the pause menu may still
show the VI). It walks the texture store as the game does (the key's bucket, its chain of at most 64 entries, the
slot, the dictionary, its sorted hashes) and reads the VI's live texture object. Every byte of it that
`games/gta6/gametab.py` `IMG_OBJECT` marks must be as NG read it on the console, it must point at itself, its
descriptor must be the game's 8 words with its texels' address, and its name entry must be 8 zero bytes and a name
whose joaat is the hash. Then NG's texels (`tools/gen_pause_image.py`: FGNG in NG's outline letters, BC7 in the
game's tiling, 260 x 256), the descriptor with their address, a copy of the name entry and NG's object go into the
second half of NG's menu block (asked for at 256 KiB only with `pause_image=2`, else at the 128 KiB the rows need; the
image's part must read all zero), each read back. These writes go through the system and stay in the CPU's cache,
which the GPU does not see, so the loader asks NG's core to flush that part of the block (`struct ng_shared`
`flush_req`; the core answers at its next frame, only for bytes inside the menu block, in `flush_done`), and only
then writes IMG_OBJ, last. While the core does not answer, the game keeps its VI. NG's object holds no pointer into
the game's dictionary, so it stays right when the dictionary is unloaded. A check of the live texture that fails is
read again at the next tick (the dictionary is unloaded when the menu closes, and one tick can read it half taken
down); the same failure on two ticks in a row, or anything else not as expected, refuses stage 2 for the game's life:
IMG_OBJ stays 0 and the game shows its own VI. `pause_image_step` (debug builds) picks the picture: 0 the mark, 1 a copy of the game's own VI
texels (the screen must look as before), 2 a test card (a frame round the whole texture and the VI's box filled).

`status.txt` `pause_image=` says what the loader did (off; not in, and why; or the hook, with how often the VI was
asked for and answered, and for 2 whether NG's image is waiting, refused and why, or ready). At NG's stop, with the
game held, the loader writes IMG_MODE 0 and puts the game's 9 bytes back, only where the site holds NG's (read up to 3
times, `loader/undo.h`; a write that went in part way is written again, up to 3 times). When the loader ends without
that stop (it stopped before the core went in, or the stop could not hold the game), it holds the game once more for
this alone. The piece and NG's object stay for the game's life. A later run of the loader writes no hook.

Not proven, and not checkable on the live object: how the game's renderer uses the descriptor pointer at +0x78 of the
texture object. If it copies the 8 words, NG's descriptor works. If it uses the pointer's address itself (an index
into the game's own pool of descriptors, which lies apart from the objects), NG's descriptor in NG's block is read as
something else, and the GPU may fault, which ends the game. The first console test of stage 2 therefore uses the
game's own texels (`pause_image_step=1`), so such a crash shows before any art (work/reports/vi-replace/design-18.md
2.6).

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
the single patches (field of view, weather, lighter shadows) and VI-Patch's optional patches (`docs/PATCHES.md`).

## Budgets (checked in the build once the parts exist)

- Release file under 5 MB.
- Memory under 350 MiB at 4K with two generated frames; aim 250 MiB.
- Frames shown and added delay not worse than the old build.
