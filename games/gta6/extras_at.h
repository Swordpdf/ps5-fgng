/* extras_at.h - the places of GTA VI 01.002.001 the controller extras use (core/extras.c), from the game's base.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Found in this version's eboot for krismodh's patches on ps5-mvfg (github.com/krismodh/patches) and run there.
 * The radio's text route is from GTA-VI-Spotify-Radio's and VI-Patch's notes.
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

/* the radio */
#define AT_RADIO         0xdcec6c0u /* the manager: +0x40 the stations, +0x840 how many, +0xf98 the vehicle, +0x1006 in
                                     * one, +0x1007 at its wheel */
#define AT_RADIO_PLAYER  0x1daf710u /* (manager, 1): what plays: +0x1c0 its station, +0x3d7 on */
#define AT_RADIO_NEXT    0x5fff6c0u /* (): the next station, or the radio on */
#define AT_RADIO_TUNE    0x3249680u /* (player + 0x290, 1, 24 bytes by value): a station chosen */
#define AT_RADIO_STREAM  0x1b482b0u /* (station): what it plays: +0xbc, +0xc0 the songs' marks */
#define AT_RADIO_LOCK    0xe6b6f10u
#define AT_TEXT          0x1f6b340u /* (&block, key, 0, 0): a text object */
#define AT_TEXT_LOCK     0xe76b330u
#define AT_TEXT_VTABLE   0xa3b7d20u
#define AT_LOCK          0x1050u
#define AT_UNLOCK        0x1000u

#endif
