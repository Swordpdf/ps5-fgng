/* extras.h - see extras.c. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef NG_LOADER_EXTRAS_H
#define NG_LOADER_EXTRAS_H

#include <stddef.h>

#include "../common/ng_switch.h"
#include "inject.h"
#include "preset.h"
#include "sensors.h"

/* the console model as the game patches see it (NG_MODEL_*), for the presets */
int ng_extras_model(void);

/* Twice a second while the core stays (r, s and cfg given), and about once a second while the loader waits for a
 * game (all NULL): the hitch ring, the sensor history, a report when one is asked for */
void ng_extras_tick(const struct ng_inject_result *r, const struct ng_sensors *s, struct ng_cfg *cfg);

/* the extras' lines for status.txt: preset, hitches, heat, the last report; returns the length written (< cap) */
int ng_extras_status(char *out, size_t cap);

#endif
