/* extras.h - the controller extras (core/extras.c) and the radio card (core/radio.c, core/radiocard.c).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef NG_CORE_EXTRAS_H
#define NG_CORE_EXTRAS_H

#include <stdint.h>

#include "text.h"

#pragma GCC visibility push(hidden)

/* a station change of ours, for the card */
struct extras_station {
    uint64_t station; /* where it went; 0 = the radio went on: look at what it plays */
    uint64_t player;  /* what plays (extras_playing) */
    uint64_t at;      /* ticks */
    uint32_t key;     /* the station's name in the game's data: its picture's file name */
    char name[64];    /* as the game writes it */
};
/* what the radio plays */
struct extras_song {
    uint64_t station;
    uint32_t key, track; /* track 0 = a station between songs, or one without texts */
    char name[64], title[128], artist[128];
};

void extras_flip(void); /* at every flip: the controller's blob calls the core after the read from here on */
/* copies; 0 = being written now. seq changes with each new one, 0 = none yet */
int extras_station(struct extras_station *out, uint32_t *seq);
int extras_song(struct extras_song *out, uint32_t *seq);
void extras_song_until(uint64_t t); /* the song is asked for until then (ticks) */
uint32_t extras_key(uint64_t station);
uint64_t extras_playing(uint64_t player);

/* the radio card, at the flip (core/text.c). radio_step: what this frame shows of it into v; draw 0 = the layer cannot
 * draw its pictures, or it must not show now; done = the text layer's marker as the GPU wrote it. radio_laid: the
 * frame's passes, which read its pictures, end with marker seq */
void radio_step(struct text_view *v, int draw, uint64_t now, uint32_t done);
void radio_laid(uint32_t seq);

#pragma GCC visibility pop
#endif
