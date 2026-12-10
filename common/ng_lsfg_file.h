/* ng_lsfg_file.h - lsfg.ngp: LSFG's compiled shaders, made by the user on their PC from their own Lossless.dll.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * NG never carries Lossless Scaling's shaders. tools/lsfg_import.py reads the user's own Lossless.dll, takes its
 * SPIR-V modules out, compiles each one with tools/ngsc and writes this one file. The user copies it to
 * /data/ps5-fg-ng/lsfg.ngp. The loader checks it, the core reads it when LSFG starts (core/lsfg.c).
 *
 *   struct ngp_header
 *   struct ngp_entry  x module_count      (sorted by set, then by shader id)
 *   .ngs files                            (common/ng_shader_file.h), each on 16 bytes
 *
 * All values little-endian. body_sum is FNV-1a 64 of every byte after the header.
 * Pure: no library call, so the loader, the core and the PC tests use the same check.
 */
#ifndef NG_LSFG_FILE_H
#define NG_LSFG_FILE_H

#include <stdint.h>

#define NGP_MAGIC        0x31504647534c474eull /* "NGLSFGP1" */
#define NGP_VERSION      1u
#define NGP_MAX_MODULES  64u
#define NGP_MAX_BYTES    (16u << 20)

/* the shader sets (lsfg-vk's ids; the DLL holds each at id + 49) */
enum ngp_set { NGP_SET_PERFORMANCE = 0, NGP_SET_QUALITY = 1 };

struct ngp_header {
    uint64_t magic;         /* NGP_MAGIC */
    uint32_t version;       /* NGP_VERSION */
    uint32_t header_bytes;  /* sizeof(struct ngp_header) */
    uint32_t tool_version;  /* tools/lsfg_import.py's TOOL_VERSION */
    uint32_t dll_version;   /* the DLL's version as 0xAABBCCDD (3.2.2.0 = 0x03020200); 0 = not a known one */
    uint64_t dll_bytes;     /* the DLL's size */
    uint64_t dll_sum;       /* FNV-1a 64 of the whole DLL */
    uint32_t module_count;
    uint32_t sets;          /* bit per enum ngp_set: the sets inside */
    uint32_t ngs_magic;     /* NGS_MAGIC of the .ngs inside: the shader file format they were made for */
    uint32_t reserved;
    uint64_t body_sum;      /* FNV-1a 64 of the file after the header */
};

struct ngp_entry {
    uint32_t set;           /* enum ngp_set */
    uint32_t shader_id;     /* lsfg-vk's id (255 .. 302) */
    uint32_t offset;        /* of the .ngs, from the file's start; a multiple of 16 */
    uint32_t bytes;         /* of the .ngs */
    uint32_t spirv_sum;     /* FNV-1a 32 of the module as it is in the DLL */
    uint32_t spirv_bytes;
    uint32_t ngs_sum;       /* FNV-1a 32 of the .ngs */
    uint32_t reserved;
};

_Static_assert(sizeof(struct ngp_header) == 64, "ngp header");
_Static_assert(sizeof(struct ngp_entry) == 32, "ngp entry");

/* why a file is not used; the loader's and the core's status (struct ng_shared lsfg_file) */
enum ngp_why {
    NGP_OK,
    NGP_NOT_ASKED,      /* generator was not 2 when the game started */
    NGP_MISSING,        /* no /data/ps5-fg-ng/lsfg.ngp */
    NGP_UNREADABLE,     /* could not be read, or too big */
    NGP_NOT_NGP,        /* not an lsfg.ngp */
    NGP_OLD_FORMAT,     /* made by another version of the tool: make it again */
    NGP_DAMAGED,        /* its sum is wrong, or an entry points outside it */
    NGP_NO_SET,         /* the shader set the settings ask for is not inside */
    NGP_CHANGED,        /* the core read other bytes than the loader checked */
};

/* no file at all (none, or the loader did not look: generator was not 2 when the game started): generator 2 is then
 * generator 0 exactly (core/lsfg.c lsfg_absent); the loader's status line and its start notification say why */
static inline int ngp_absent(uint32_t why)
{
    return why == NGP_MISSING || why == NGP_NOT_ASKED;
}

#ifdef NGP_FNV64_COUNTED /* tests/host/lsfg_unit_test.c: the bytes hashed, over all calls */
extern unsigned long long ngp_hashed;
#define NGP_FNV64_COUNT(n) (ngp_hashed += (n))
#else
#define NGP_FNV64_COUNT(n) ((void)0)
#endif

static inline uint64_t ngp_fnv64(uint64_t h, const uint8_t *p, uint64_t n)
{
    NGP_FNV64_COUNT(n);
    for (uint64_t i = 0; i < n; i++)
        h = (h ^ p[i]) * 1099511628211ull;
    return h;
}
#define NGP_FNV64_START 0xcbf29ce484222325ull /* the standard FNV-1a 64 start, as tools/lsfg_import.py */

/* The header and entries of a file of `file_bytes` bytes, the first `have` of them at `p` (at least the header
 * and the entries). `body`: 1 = the whole file is at p, check body_sum too. 0 or enum ngp_why */
static inline int ngp_check(const void *p, uint64_t have, uint64_t file_bytes, uint32_t ngs_magic, int body)
{
    const struct ngp_header *h = (const struct ngp_header *)p;
    if (have < sizeof *h || h->magic != NGP_MAGIC)
        return NGP_NOT_NGP;
    if (h->version != NGP_VERSION || h->header_bytes != sizeof *h || h->ngs_magic != ngs_magic)
        return NGP_OLD_FORMAT;
    if (file_bytes > NGP_MAX_BYTES || h->module_count == 0 || h->module_count > NGP_MAX_MODULES)
        return NGP_DAMAGED;
    const uint64_t index_end = sizeof *h + (uint64_t)h->module_count * sizeof(struct ngp_entry);
    if (index_end > have || index_end > file_bytes)
        return NGP_DAMAGED;
    const struct ngp_entry *e = (const struct ngp_entry *)(h + 1);
    for (uint32_t i = 0; i < h->module_count; i++) {
        if (e[i].set > NGP_SET_QUALITY || !(h->sets >> e[i].set & 1) || e[i].offset % 16 || e[i].offset < index_end ||
            e[i].bytes < 64 || (uint64_t)e[i].offset + e[i].bytes > file_bytes)
            return NGP_DAMAGED;
        if (i && (e[i].set < e[i - 1].set || (e[i].set == e[i - 1].set && e[i].shader_id <= e[i - 1].shader_id)))
            return NGP_DAMAGED;
    }
    if (body && ngp_fnv64(NGP_FNV64_START, (const uint8_t *)p + sizeof *h, file_bytes - sizeof *h) != h->body_sum)
        return NGP_DAMAGED;
    return NGP_OK;
}

/* the entry of one shader of one set, or 0 */
static inline const struct ngp_entry *ngp_find(const void *p, uint32_t set, uint32_t shader_id)
{
    const struct ngp_header *h = (const struct ngp_header *)p;
    const struct ngp_entry *e = (const struct ngp_entry *)(h + 1);
    for (uint32_t i = 0; i < h->module_count; i++)
        if (e[i].set == set && e[i].shader_id == shader_id)
            return &e[i];
    return 0;
}

#endif
