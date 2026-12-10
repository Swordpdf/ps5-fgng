# LSFG (generator 2) in FrameGen NextGeneration (PS5 FGNG)

LSFG is Lossless Scaling's frame generation. ps5-mvfg runs it on the console from the user's own `Lossless.dll`;
NG does the same with the setting `generator=2` (or the row "Generator" of the pause-menu tab FGNG Settings).

State: built and tested on the PC with stand-in shaders only. LSFG has not yet run on a console with Lossless
Scaling's real shaders (see "What is not proven yet" at the end). NG carries nothing of Lossless Scaling: not in this tree, not in
the payload, not in a test. You make one file from your own copy on your PC and copy it to the console.

Lossless Scaling is a paid program. The file you make holds its shaders in the console's machine code. It is for
your own console: do not share it.

## What you need

- Lossless Scaling 3.2.2.0, bought and installed on a PC. Its `Lossless.dll` is in its Steam folder
  (`steamapps/common/Lossless Scaling/Lossless.dll`). This is the version ps5-mvfg was run with.
- This tree built on a Linux PC, at least `make ngsc` (NG's shader compiler, `docs/TOOLCHAIN.md` says what it
  needs), and Python 3.

## Make lsfg.ngp

```
make ngsc
python3 -I tools/lsfg_import.py /path/to/Lossless.dll -o lsfg.ngp
```

The tool:

1. checks the DLL's version by its size and hash. A version it does not know is refused. With `--allow-unknown`
   it is taken if every shader is where LSFG 3.1 has it and binds what ps5-mvfg's chain binds; NG's LSFG was never
   run with such a version, so expect a wrong picture.
2. takes LSFG's compute shaders out of the DLL (both shader sets: performance and quality; `--sets performance`
   takes one).
3. renumbers their bindings as ps5-mvfg does and compiles each one with `ngsc` for the console.
4. writes `lsfg.ngp`: a header with the DLL's size and hash, one entry per shader with its hash, and the compiled
   shaders. It prints only counts, sizes and hashes.

`python3 -I tools/lsfg_import.py --check lsfg.ngp` says whether a file is whole and what is in it.

If a shader does not compile, the tool says which and why. Nothing is written then.

## Put it on the console

Copy `lsfg.ngp` to `/data/ps5-fg-ng/lsfg.ngp` (next to `core.img`), set `generator=2` in the settings, and start
the game. The loader checks the file when the game starts, and only when `generator` is 2 then. A new file needs a
new start of the game.

`generator` can change while the game runs (`settings.txt`, or the row in the game's Settings menu > FGNG). LSFG takes its memory when it starts and gives it
back when another generator is chosen, once the GPU has finished LSFG's last frames; chosen again, it starts anew
(a few frames of NG's plain mix in between). The same holds for FSR3: one generator holds work memory at a time.

The core reads `lsfg.ngp` once, at LSFG's first start, 512 KiB a frame of the game (`state 6`, NG's plain mix is
shown meanwhile), so the game's flip thread never waits for the whole file. Its code stays in NG's GPU block and the
shaders' headers stay in the core, so a new start (chosen again, `mode` changed, another shown size) reads no file and
takes no memory for it. Only a change of `lsfg_perf` (the other shader set) reads the file again, at the next start.
A pause or stop during the read closes the file and gives its memory back.

## The LSFG Guard

LSFG makes its frames from the pictures alone, so the player can tear where she moves against the background. As in
ps5-mvfg (#153), after LSFG's frames NG runs the Character guard over them (`core/guard.c`): her silhouette is found in
the game's own motion and depth, she is taken from the newer game frame along her motion, and around her LPZ
Framegen's head fix puts back what LSFG left in neither game frame. It needs the game's upscaler (as MOTION does) and
its own memory (the game's render size: about 100 MiB at 2560 x 1440); without them LSFG runs without it. Its line
part in the status file: `guard 2 (on) <frames> frames <bytes> bytes`; 1 waits for the game's motion, 3 its memory
was refused, 4 the render size grew past its memory (until LSFG starts anew). The setting `guard` (debug build) turns
it off with MOTION's; the head fix has no setting of its own.

Without `lsfg.ngp` (or when the game was started with another generator, so the loader did not look),
`generator=2` is exactly `generator=0`: MOTION runs, nothing more is shown on screen, and the status file has one
plain line, for example:

```
lsfg=no lsfg.ngp in /data/ps5-fg-ng (docs/LSFG.md says how to make it): MOTION runs, as with generator 0
```

The start's notification names MOTION here, as the banner does, and adds: "LSFG needs lsfg.ngp in /data/ps5-fg-ng
at the game's start: MOTION runs in its place (Generator row: pick FSR3, or step it and back to MOTION)."

## Settings

| Setting | Values | What it does |
|---------|--------|--------------|
| `generator` | 2 | LSFG. 0 is MOTION, 1 is FSR3 |
| `lsfg_perf` | 1 (default) or 0 | 1: the performance set, two channels, as ps5-mvfg. 0: the quality set, four channels: less ghosting, more GPU time and about 16 MiB more memory at 1080p |
| `lsfg_flow` | 0 (default), 50 to 100 | The optical flow's size in percent of the picture. 0: 50 with two added frames, 100 with one, as ps5-mvfg. Lower is faster and less exact |

`mode` decides one or two added frames, as for the other generators. Two added frames ("40 to 120") need the
memory and passes of both, so LSFG takes more then.

## What you see

The first two frames after a start, a pause or a skipped frame fill LSFG's history (it compares three frames).
For those NG shows its plain mix; from the third frame on LSFG's frames are shown.

The status file has one line for LSFG:

```
lsfg=state 3 (on) why 0 () file 0 (ok) dll 3020200 set performance flow 100 asked 29360128 gpu 120896 generated 4190 warmup 2 passes 100 words 6455
```

- `state`: not started, off, waiting, on, refused, cannot run, or 6 reading `lsfg.ngp`. When it is refused or cannot run, MOTION runs in
  its place, and `why` says the reason in plain words.
- `file`: what the loader found: ok, no file, damaged, a file from another version of the tool, no set for
  `lsfg_perf`, or a file that changed after the loader checked it. Make the file again for any of these.
- `dll`: the DLL version the file was made from; 0 = a version the tool did not know.
- `asked`: the memory LSFG took (or asked for, when refused). `gpu`: the bytes of NG's GPU block its code and tables
  use (256 KiB are LSFG's).
- `generated`, `warmup`: frames with LSFG's added frames, frames that only filled the history.
- `passes`, `words`: GPU passes and command words of the last frame.

## When LSFG does not run

MOTION runs instead, and the game goes on. The reasons:

- no `lsfg.ngp`, or it is damaged, or of another version: make it again.
- too little free memory: the game keeps what it needs (`why 9`). LSFG takes about 28 MiB at 1080p or at 4K with
  two added frames (the flow at 50 %), more with the quality set or a larger flow.
- a shader that does not fit NG: its bindings, its size, or its code (the status says which).
- the display size changed after LSFG started: it gives its memory back and starts anew at the new size (a few
  frames of NG's plain mix in between). `mode` set to two added frames while LSFG ran with one: the same.
- the game's frames are 10-bit (HDR): LSFG is not used for them; MOTION runs, and the banner
  "LSFG CANNOT RUN HERE: MOTION IS USED" says so. The same banner shows when MOTION runs for a damaged file, too
  little memory or a shader that does not fit; not for a missing file.

## Why the console cannot make the file itself

The DLL's shaders are SPIR-V, a format for PC graphics drivers. The console's GPU needs its own machine code, and
NG has no shader compiler on the console: `ngsc` is a PC program built on a large compiler library. ps5-mvfg did
the conversion on the console with a compiler it carried inside its payload; NG keeps the payload small and does
that step once, on the PC. A console version of the importer could be built from the same library, but it is not
part of NG.

## What is not proven yet

These were tested on the PC with stand-in shaders compiled from NG's own code, never with Lossless Scaling's:

- that the real shaders compile with `ngsc` (their size, their use of shared memory, 16-bit math);
- that the real shaders, their tables and the per-frame tables fit the 256 KiB of NG's GPU block LSFG has;
- the picture itself: the stand-in GPU checks the order of passes, the inputs of each, the history and the times,
  not the pixels;
- the console's acceptance of the R8 images LSFG writes and of the white-border sampler;
- the command space: about 6,500 command words a frame with one added frame and 10,700 with two go into the game's
  own command buffer.
