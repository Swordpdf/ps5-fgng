/* extras.h - the controller extras (core/extras.c).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef NG_CORE_EXTRAS_H
#define NG_CORE_EXTRAS_H

#include <stdint.h>

#pragma GCC visibility push(hidden)

void extras_flip(void); /* at every flip: the controller's blob calls the core after the read from here on */
#pragma GCC visibility pop
#endif
