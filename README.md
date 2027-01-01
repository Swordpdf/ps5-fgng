<p align="center">
  <img src="docs/readme/banner.png" alt="FGNG, FrameGen NextGeneration: frame generation for PS5 and PS5 Pro. 30 → 60, 40 → 120, 60 → 120 with MOTION, FSR 3.1 and LSFG 4.0" width="100%">
</p>

<p align="center">
  <a href="https://github.com/Swordpdf/ps5-fgng/releases/latest"><img src="https://img.shields.io/github/v/release/Swordpdf/ps5-fgng?style=flat-square&color=ff4fb8&label=release" alt="Latest release"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-965aff?style=flat-square" alt="License: GPL-3.0"></a>
  <img src="https://img.shields.io/badge/PS5%20%C2%B7%20PS5%20Pro-jailbroken-3fe0ff?style=flat-square" alt="PS5 and PS5 Pro, jailbroken">
</p>

<p align="center">
  <b>Frame generation for a PS5 game, on a jailbroken PS5 or PS5 Pro.</b><br>
  40 → 120 or 60 → 120 on a 120 Hz screen, 30 → 60 on a 60 Hz one. Set it from the game's own menu, or from your phone.
</p>

<p align="center">
  <a href="https://github.com/Swordpdf/ps5-fgng/releases/latest"><b>Download</b></a> ·
  <a href="#getting-started"><b>Getting started</b></a> ·
  <a href="#lossless-scaling-lsfg-40"><b>LSFG 4.0</b></a> ·
  <a href="docs/REFERENCE.md"><b>Reference</b></a>
</p>

## Highlights

| Feature | What you get |
|---|---|
| ⚡ **Two generators, switched live** | **MOTION** uses the game's own motion vectors and depth; **FSR3** is AMD FidelityFX FSR 3.1 frame interpolation. A second build runs **Lossless Scaling's LSFG 4.0**. |
| ✦ **A clean HUD** | The HUD and menus come from the real frame, through masks of the game's own UI layer. Prompts and markers move with the world. |
| ≋ **Even frames, VRR too** | Every frame goes to the screen at an even step, on 120 Hz, 60 Hz and VRR screens. |
| ☰ **Settings where you play** | A tab in the game's Settings menu, the game's hidden Graphics page, and a web page for your phone. |
| ↻ **Send once** | The loader stays in the background: every start of the game gets FGNG until the console restarts. |
| ⚙ **Patches built in** | Frame limit lifted, 120 Hz output, PSSR 35 % or 50 % on a Pro, no motion blur, vignette or lens flare, field of view, your own XML patches. |
| ▤ **Overlay and reports** | FPS counter, stats and a frame-time graph; `report.zip`, one file with what a bug report needs and no personal data; it goes to us by itself after each game, unless you turn that off. |

## How it works

<p align="center"><img src="docs/readme/how-it-works.png" alt="The game makes 40 frames a second; FGNG adds two frames between each pair and shows 120 a second, one every 8.3 ms" width="100%"></p>

## Settings

<p align="center"><img src="docs/readme/settings.png" alt="FGNG's settings: a tab in the game's own Settings menu, and every setting on a web page for your phone" width="100%"></p>

## Download

| File | What it is |
|---|---|
| **ps5-fg-ng-1.0.1.elf** | **FGNG**, with MOTION and FSR3. For PS5 and PS5 Pro. |
| **ps5-fg-ng-1.0.1-lsfg4.elf** | FGNG with LSFG 4.0 in MOTION's place, once its pack is on the console ([below](#lossless-scaling-lsfg-40)). |
| **[fgng-lsfg4-kit-2.tar.xz](https://github.com/Swordpdf/ps5-fgng/releases/tag/v1.0.0)** | Makes that pack on your PC (in the 1.0.0 release, unchanged since), or use the [pack builder page](https://swordpdf.github.io/ps5-fgng/builder/). Neither holds any part of Lossless Scaling. |

Send one of the two ELF files, not both. Get them from the **[latest release](https://github.com/Swordpdf/ps5-fgng/releases/latest)**.

## Getting started

You need a jailbroken PS5 or PS5 Pro with an ELF loader on port 9021, and the game at version 01.002.001 or
01.003.001.

1. Close the game and send the `.elf` to port 9021, or put it in your payload manager's autoload.
2. Start the game. FGNG goes in at every start, and its logo shows after the loading screens.
3. Pause: Settings > **FGNG Settings**. The **AUTO** preset picks 40 → 120 on a Pro with a 120 Hz screen and 30 → 60
   on a base PS5.

**Updating:** close the game and send the new file. Your settings are kept. In
[Payload Manager](https://github.com/itsPLK/ps5-payload-manager), go to Settings > Manage Sources > Add Source and add
`https://raw.githubusercontent.com/Swordpdf/ps5-fgng/main/payloads.json`: each new release then shows up as an update.

**Coming from ps5-mvfg:** the two do not run together. Take ps5-mvfg out of your autoload, restart the console, then
send FGNG.

## Lossless Scaling (LSFG 4.0)

`ps5-fg-ng-1.0.1-lsfg4.elf` makes the added frames with Lossless Scaling's frame generation, in MOTION's place.
FGNG ships none of it: you make a file, the pack, on a Windows PC with WSL from your own copy of Lossless Scaling, with
the kit or the [pack builder page](https://swordpdf.github.io/ps5-fgng/builder/), and put it on the console as `/data/ps5-fg-ng/lsfg4.ngp`. The steps:
[docs/LSFG4.md](https://github.com/Swordpdf/ps5-fgng/blob/lsfg4/docs/LSFG4.md).

- For a 4K output only. It costs the game frames: 34 to 38 FPS on a PS5 Pro at PSSR 35 %, so 102 to 114 shown.
- No UI masks and no scene cut handling, as on a PC. No Lossless upscaling: the game's own upscaler stays.
- Do not share `Lossless.dll` or the pack.

## Problems and reports

FGNG writes `/data/ps5-fg-ng/report.zip` at the end of every game start and, once the game has closed, sends it to a
private channel of FGNG's developers by itself. A notification says so once, before the first one is sent. It holds no
account or user name, IP address or console id; the only thing added is a random number the console made up for itself.
To turn sending off: **Send Reports** on the settings page, or `report_send=0` in `settings.txt`. The file is still
written then, for you to add to a [report](https://github.com/Swordpdf/ps5-fgng/issues/new/choose).

Something went wrong? Say what in a [report](https://github.com/Swordpdf/ps5-fgng/issues/new/choose), with the report's number
from the notification. Before that, see the [known issues](docs/REFERENCE.md#known-issues).

## Building and the source

`make all` builds everything and runs the tests on a PC; the [reference](docs/REFERENCE.md#build) lists the tools.
`loader/` is the file you send, `core/` runs in the game, `shaders/` holds the generators' GPU code.

## Credits

FGNG is written by [bsk193](https://github.com/bsk193) and [Sword](https://github.com/Swordpdf). It follows
[ps5-mvfg](https://github.com/Swordpdf/ps5-fgng/tree/v0.9) (this repository, named ps5-mvfg, up to v0.9) and its
[contributors](https://github.com/Swordpdf/ps5-fgng/tree/v0.9#contributors): arctco's FSR3 and Anti-Lag pacer and
VibePorter's exact UI masks are carried here. FSR 3.1 comes from the AMD FidelityFX SDK (MIT). The game patches and
their authors, and VI-Patch (ZiZc3), the method of the menu tab: [reference, Credits](docs/REFERENCE.md#credits).
FGNG contains nothing of Lossless Scaling.

## License

GPL-3.0-or-later ([LICENSE](LICENSE)). The settings card's letters are Ubuntu Sans, under the Ubuntu Font Licence 1.0
(`assets/card_glyphs.LICENCE.txt`).
