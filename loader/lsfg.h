/* lsfg.h - see lsfg.c. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef NG_LOADER_LSFG_H
#define NG_LOADER_LSFG_H

#include <stddef.h>

#include "../common/ng_inject.h"

/* with generator 2: lsfg.ngp next to the core image checked, its path, size and sum into `s` (lsfg_file says why not) */
void ng_lsfg_hand(struct ng_shared *s, const char *core_path, const struct ng_cfg *cfg);

/* the status file's lsfg= line. Empty while generator is not 2 and LSFG was never asked for; one plain line when the
 * file is not there (generator 2 then runs MOTION, exactly as generator 0); else LSFG's state and counters */
int ng_lsfg_status(char *out, size_t room, const struct ng_shared *p);

/* the generator this start runs by the setting `generator` in `cfg`: 2 is 0 (MOTION) while the game started without
 * lsfg.ngp (common/ng_lsfg_file.h ngp_absent), as in the core (core/lsfg.c lsfg_absent, generator_setting). The start's
 * notification names it (loader/life.c ng_life_shown) */
int ng_lsfg_generator(const struct ng_shared *p, const struct ng_cfg *cfg);

/* the sentence the start's notification adds (loader/life.c ng_life_shown) when frame generation runs (`cfg`: on, not
 * Unlocked), the setting asks for LSFG and the game started without its file (ngp_absent: MOTION runs exactly as
 * generator 0); else "". The other refusals have the core's banner */
const char *ng_lsfg_note(const struct ng_shared *p, const struct ng_cfg *cfg);

#endif
