/* extras_at.h - the places of GTA VI 01.002.001 the controller extras use (core/extras.c), from the game's base.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Found in this version's eboot for krismodh's patches on ps5-mvfg (github.com/krismodh/patches) and run there.
 * The minimap's factor has its name from VISE's published notes.
 * The core only runs in this version: the loader checks the game's bytes before it goes in.
 */
#ifndef NG_GTA6_EXTRAS_AT_H
#define NG_GTA6_EXTRAS_AT_H

#define AT_SHARED        0xe7c7000u /* struct ng_shared (games/gta6/game.c shared_at): the base is the core's g less this */

/* the UI's command queue: what the script natives use from other threads (0x8c1b000) */
#define AT_UI_SYSTEM     0xe76f518u /* the system; its queue at +0x50, the byte at the queue's +0x800 is 1 while it runs */
#define AT_UI_PUSH       0x3e1a070u /* (queue, command): takes the lock, the command copies itself in through its table */
#define AT_UI_VTABLE     0xa2bc688u /* the table of the commands that open a page; its object size 0x18 before */
#define UI_VTABLE_WORDS  13u        /*   from there: the ten functions; [4] = the command's type, [12] = its copy */
#define UI_APP_MAP       0x8646b488u
#define UI_CONTEXT       0xd174b801u
#define UI_KIND          0x01c46ad2u

/* the minimap */
#define AT_MAP_MADE      0xafa9500u /* a byte: its manager is made */
#define AT_MAP_MANAGER   0xafaef78u /* +0x4a0: the scale's factor, a float scripts set (HUD::SET_RADAR_ZOOM), 1.0 */
#define AT_PEEK          0xafab5c0u /* the HUD's peek by D-pad Down: +0x8 its start, +0xc its length (ms), +0x10 its mode */
#define AT_UI_CLOCK      0xe791160u /* the clock of those, ms */

#endif
