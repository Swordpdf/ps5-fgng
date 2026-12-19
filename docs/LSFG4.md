# LSFG 4 (a graph pack)

This build line can make its added frames with Lossless Scaling's frame generation, LSFG 4.0, in MOTION's place.

FGNG carries nothing of Lossless Scaling. You make a file, the **pack**, on a PC from your own copy of Lossless
Scaling (Steam), and put it on the console. Without that file this build does what the build it comes from does.

State: checked on a PC only. The pack's result is, byte for byte, the PC reference's at 3840 x 2160; the console side
runs against the stand-in game and GPU of `tests/host` (`make test-inject`). It has not run on a console.

## Use

1. Make `lsfg4.ngp` with the pack kit (its `README.txt` has the steps; it needs Windows with WSL, and your own
   `Lossless.dll` of the version with LSFG 4.0).
2. Put it on the console as `/data/ps5-fg-ng/lsfg4.ngp`, before the game starts: the file is looked for once, when
   FGNG starts in the game.
3. Settings > FGNG Settings > Generator = MOTION. With the pack in place LSFG 4 makes the added frames wherever
   MOTION would. Generator = FSR3 is FSR3 as always, so the Generator row switches between the two while the game
   runs.

To go back: Generator = FSR3 while playing, or delete the file and start the game again.

Do not share `Lossless.dll` or the pack: both are parts of Lossless Scaling.

## What status.txt says

`/data/ps5-fg-ng/status.txt` has one line for it:

    lsfg4=state 3 (on, in MOTION's place) why 0 (-) detail 0 file_at_start 1 pack 3840x2160 file 434172 ...

| state | meaning |
| --- | --- |
| 0 | not looked at yet |
| 1 | resting: Generator is FSR3 |
| 2 | waiting to start |
| 3 | on: its passes run |
| 4 | its memory was refused: MOTION runs |
| 5 | it cannot run here: MOTION runs |
| 6 | clearing its memory (a few frames at a start) |

| why | meaning |
| --- | --- |
| 1 | no `/data/ps5-fg-ng/lsfg4.ngp` when the game started |
| 2 | no room for it in FGNG's GPU memory (the larger block was refused) |
| 3 | the file is too large |
| 4 | the file could not be read |
| 5 | the file is damaged or not a pack (`detail`: the check's number) |
| 6 | the pack is for another frame size (`detail`: its width and height) |
| 7 | the pack does not fit FGNG's memory for it |
| 8 | the game's command buffer had no room for its passes (`room`: the words free, `no_room`: frames) |
| 9 | too little free memory beside what the game keeps (`detail`: MiB asked) |
| 10, 11 | the memory was refused |
| 12 | the memory lies where the pack's shaders cannot reach |

The rest of the line: `pack` the frame size the file is for, `file` and `fixed` its bytes in FGNG's GPU memory,
`memory` the bytes of the game's free memory it took, `passes` its GPU passes a frame, `generated` the frames of the
game it added frames to, `first` the frames it only filled its history in (a start, a pause, a scene it did not
see), `restarts`, `words` the command words of its last frame, `starts`.

Where the pack cannot run, MOTION runs as without the file, from the same frame or the next.

## What it costs

- Memory: FGNG's GPU block is 4 MiB with the file in place (2 MiB without), and the pack takes its work memory from
  the game's free memory, as FSR3 does: about 62 MiB at flow scale 50 %, 34 MiB at 33 %, 26 MiB at 25 %.
- GPU time: 332 passes a frame of the game at flow scale 50 % (300 at 33 %), and one more for each added frame.
  How long they take on the console is not known yet.
- The frame size is fixed in the pack: the kit makes packs for 3840 x 2160.

## What it does not have

LSFG 4 sees the game's finished frames and nothing else, as it does on a PC. FGNG's own helpers for MOTION and FSR3
do not reach it: no UI masks (the HUD and the minimap are part of the picture it moves), no scene cut handling (the
frame across a cut is a blend), no use of the game's motion vectors or depth.

## Not known yet (nothing here ran on a console)

- whether the game's command buffer has room for the passes (else: why 8, and MOTION runs);
- GPU time, and with it the game's own frame rate;
- the picture with HDR output (the pack's shaders are the SDR ones);
- the picture at all: the shaders are Lossless Scaling's, compiled for the PS5's GPU by `tools/ngsc`, compared
  against the PC reference on a PC.

## The parts

| part | what |
| --- | --- |
| `common/ng_pack.h` | the pack's file format |
| `tools/ngpack.py` | writes a pack from a text and a folder of `.ngs` shader files |
| `gpu/ng_graph.c` | checks a pack and runs it (pure: `tests/host/graph_test.c`) |
| `core/pack.c` | the generator: the file, its memory, the game's frames, the command buffer |
| `tests/host/pack_test.h` | the generator against the stand-in game and GPU, with a made-up pack |
