/* preset.h - see preset.c. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef NG_LOADER_PRESET_H
#define NG_LOADER_PRESET_H

#include <stddef.h>

#include "../common/ng_switch.h"

/* the values of the setting `preset` */
enum { NG_PRESET_NONE, NG_PRESET_AUTO, NG_PRESET_QUALITY, NG_PRESET_BALANCED, NG_PRESET_PERFORMANCE, NG_PRESET_COUNT };

/* After ng_cfg_parse: the preset's values go into every setting it sets that `text` (the settings file) does not
 * set itself. model: NG_MODEL_* (common/ng_patch.h). Returns how many settings it set */
int ng_preset_apply(struct ng_cfg *cfg, const char *text, unsigned len, int model);

/* 1 = the last ng_preset_apply set the setting `name` (the file did not set it itself) */
int ng_preset_sets(const char *name);

/* the status line of the last ng_preset_apply; returns the length written (< cap) */
int ng_preset_status(char *out, size_t cap);

/* A settings file for cfg: as ng_cfg_print with a head line. With a preset chosen in cfg, a setting a preset may set
 * is written behind a # when `text` (the file as it was; NULL = none) does not set it itself, so the preset stays in
 * charge; with none every line is active. Returns the length or -1 */
int ng_preset_print(const struct ng_cfg *cfg, const char *text, unsigned len, char *out, unsigned cap);

/* One setting of the settings file set to `value` on every line that sets it (the parser takes the last), every other
 * line kept as it is (a line is added when the file has none). Returns 0, or -1 when the file is 8192 bytes or more
 * or cannot be written (then it is unchanged) */
int ng_settings_set(const char *path, const char *name, int value);

/* A setting that asks for one thing once (report=1), seen set: put back to 0 in the file. Returns 1 = do it, 0 = it
 * was done already for this very file: when the file could not be changed (8192 bytes or more, not writable), the
 * file's size and time are kept in `o` and the same file asks for nothing more, so one request gives one run, not one
 * every tick. o->stuck: 1 while that is so */
struct ng_once {
    int stuck;
    long long sec, nsec, size;
};
int ng_settings_once(const char *path, const char *name, struct ng_once *o);

/* The settings file into cfg as it is written: the defaults and the file, no preset, nothing written. For a setting no
 * preset sets that must be known before the presets (as_base: the model they take, loader/extras.c). Returns the lines
 * not understood, or -1 = no file (cfg then holds the defaults) */
int ng_settings_read(const char *path, struct ng_cfg *cfg);

/* The settings file into cfg: the defaults, the file, the preset (ng_preset_apply). When the preset differs from the
 * one the last call of this run saw, the preset's lines of the file are put behind a # first, except those the same
 * edit changed, so a newly chosen preset decides them. Returns the lines not understood, or -1 = no file (cfg then
 * holds the defaults) */
int ng_settings_load(const char *path, struct ng_cfg *cfg, int model);

#endif
