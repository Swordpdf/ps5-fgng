# LSFG 4 (a graph pack)

This build line can make its added frames with Lossless Scaling's frame generation, LSFG 4.0, in MOTION's place.

FGNG carries nothing of Lossless Scaling. You make a file, the **pack**, on a PC from your own copy of Lossless
Scaling (Steam), and put it on the console. Without that file this build does what the build it comes from does.

State: checked on a PC. The pack's result is, byte for byte, the PC reference's at 3840 x 2160; the console side
runs against the stand-in game and GPU of `tests/host` (`make test-inject`). On consoles the first try-out (test1)
ran its passes on one tester's base PS5 and stopped at the game's command buffer on the others; test2 changes that
part (below). test2 itself has not run on a console.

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
| 8 | the game's command buffer had no room for its passes, 8 frames in a row (`detail`: the words free in the last of them; `room`, `need`, `no_room`, `grown`, `chunk` below); the pack starts again by itself (`retries`) |
| 9 | too little free memory beside what the game keeps (`detail`: MiB asked) |
| 10, 11 | the memory was refused |
| 12 | the memory lies where the pack's shaders cannot reach |

The rest of the line: `pack` the frame size the file is for, `file` and `fixed` its bytes in FGNG's GPU memory,
`memory` the bytes of the game's free memory it took, `passes` its GPU passes a frame, `generated` the frames of the
game it added frames to, `first` the frames it only filled its history in (a start, a pause, a scene it did not
see), `restarts`, `words` the command words of its last frame, `starts`.

The command buffer's part: `need` the free words a frame asks of the game's command buffer (the passes to the word,
a word for every four passes, and 1536 for the rest of the frame), `room` the words free at the last frame and
`room_low` the fewest of any frame, `no_room` the frames that went without the pack for it, `grown` the frames in
which the game was asked for a fresh chunk of the buffer, `chunk` the free words of the last such chunk, `retries`
the times the pack started again by itself after why 8.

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

## Seen on a console, and not known yet

Seen with test1, in the status lines of five testers (base PS5 and PS5 Pro): the file was found as the game
started, FGNG's larger GPU block and the work memory were given, the file was whole. Then, for most, why 8. The
game makes its flip in what the frame left of a chunk of its command buffer: 16,690 to 30,280 words were free
there, another number each frame, and test1 asked 31,735 for the flow scale 50 % pack and 29,079 for the 33 % one
(the most a pass can take, for each pass). MOTION ran, as it should.

On one base PS5 (33 % pack, HDR, 30 to 60) the buffer had that room for a while: the pack ran for 34 frames, later
for 444 in a row, and the tester saw a picture with nothing wrong and the game at its own 30 FPS. Its last frame was
19,895 words, the number counted on a PC.

What test2 does:

1. The passes are counted to the word: 22,005 words for the 50 % pack (22,072 with two added frames), 19,895 for
   the 33 % and 25 % ones. With the rest of the frame a frame asks 23,625 words for the 50 % pack and 21,507 for the
   others.
2. Where the chunk has less than that left, the game is asked for a fresh chunk, with its own function: what the
   game does itself when a chunk is full, and what MOTION and FSR3 do on the render thread. `grown` counts those
   frames, `chunk` is what the fresh chunk had free.
3. Where that is still too little, the frame goes without the pack. After 8 such frames in a row MOTION runs, and
   the pack starts again by itself once the buffer had the room in 240 frames of the game in a row (twice as many
   after each further stop, up to 3840; 240 again once it made 480 frames in a row).

Not known yet:

- the fresh chunk at the flip on a console: nothing of test2 ran on one. `grown` and `chunk` say what happened;
- GPU time, and with it the game's own frame rate (one report: 30 FPS kept with the 33 % pack on a base PS5);
- the picture with HDR output (the pack's shaders are the SDR ones; one report with HDR on: nothing wrong);
- the picture in general: the shaders are Lossless Scaling's, compiled for the PS5's GPU by `tools/ngsc`, compared
  against the PC reference on a PC, and seen by one tester for 15 seconds.

## The parts

| part | what |
| --- | --- |
| `common/ng_pack.h` | the pack's file format |
| `tools/ngpack.py` | writes a pack from a text and a folder of `.ngs` shader files |
| `gpu/ng_graph.c` | checks a pack and runs it (pure: `tests/host/graph_test.c`) |
| `core/pack.c` | the generator: the file, its memory, the game's frames, the command buffer |
| `tests/host/pack_test.h` | the generator against the stand-in game and GPU, with a made-up pack |
