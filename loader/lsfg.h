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

#endif
