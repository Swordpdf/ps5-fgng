/* versions_test.c - host test of one game at several versions and under several titles, with the real profiles and
 * patch tables (games/gta6/<version>): each profile's titles, its own patch table, and the players' XML entries judged
 * for the version that runs (loader/patch.c xml_for), the PS Patch System's file read for every title.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The version itself is picked in loader/inject.c (version_of: the profile whose register import has its shape in the
 * game's code), which builds only with the PS5 SDK; here each launch is given the profile it would pick. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../../common/ng_switch.h"
#include "../../loader/patch.h"

static int fails;
#define EXPECT(cond) \
    do { \
        if (!(cond)) { \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            fails++; \
        } \
    } while (0)

extern const struct ng_game *const ng_games[];
extern const unsigned ng_game_count;
extern const struct ng_game ng_game_gta6, ng_game_gta6_01_003_001;
extern const struct ng_patch_set ng_patch_set_gta6, ng_patch_set_gta6_01_003_001;

/* --- a stand-in game: zero, as large as the larger program; the patches find no stock bytes, the XML entries are
 * only judged (the PS Patch System's are listed at xml_patches 1, never applied) --- */
#define GAME_BASE 0x800000000ull
static uint8_t *mem;
static uint32_t mem_bytes;

static int rd(pid_t pid, uint64_t at, void *buf, size_t n)
{
    (void)pid;
    if (at < GAME_BASE || at - GAME_BASE + n > mem_bytes)
        return -1;
    memcpy(buf, mem + (at - GAME_BASE), n);
    return 0;
}

static int wr(pid_t pid, uint64_t at, const void *buf, size_t n)
{
    (void)pid;
    if (at < GAME_BASE || at - GAME_BASE + n > mem_bytes)
        return -1;
    memcpy(mem + (at - GAME_BASE), buf, n);
    return 0;
}

static const struct ng_patch_io io = { 1, GAME_BASE, rd, wr };

static void put_file(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

/* an entry's state as ng_patch_xml_result gives it (0 not usable, 1 off, ...), -1 not listed; *why its reason */
static int xml_state(const char *name, const char **why)
{
    const char *nm, *w;
    for (int k = 0; ng_patch_xml_result(k, &nm, &w) >= 0; k++)
        if (!strcmp(nm, name)) {
            if (why)
                *why = w;
            return ng_patch_xml_result(k, NULL, NULL);
        }
    return -1;
}

/* the profiles: titles, versions, and each its own patch table */
static void profiles(void)
{
    EXPECT(ng_game_has_title(&ng_game_gta6, "PPSA38500") && !ng_game_has_title(&ng_game_gta6, "PPSA01547"));
    EXPECT(ng_game_has_title(&ng_game_gta6_01_003_001, "PPSA01547") && ng_game_has_title(&ng_game_gta6_01_003_001, "PPSA38500"));
    EXPECT(!ng_game_has_title(&ng_game_gta6_01_003_001, "PPSA3850") && !ng_game_has_title(&ng_game_gta6_01_003_001, "PPSA385000"));
    EXPECT(!strcmp(ng_game_gta6.version, "01.002.001") && !strcmp(ng_game_gta6_01_003_001.version, "01.003.001"));
    EXPECT(ng_patch_set_gta6.game == &ng_game_gta6 && ng_patch_set_gta6_01_003_001.game == &ng_game_gta6_01_003_001);
    /* no two profiles with a title in common at the same version, and their register imports apart: the loader tells
     * the versions of one title by that import's place */
    for (unsigned a = 0; a < ng_game_count; a++)
        for (unsigned b = a + 1; b < ng_game_count; b++)
            for (unsigned k = 0; k < NG_GAME_TITLES && ng_games[a]->title_ids[k]; k++)
                if (ng_game_has_title(ng_games[b], ng_games[a]->title_ids[k])) {
                    EXPECT(strcmp(ng_games[a]->version, ng_games[b]->version) != 0);
                    EXPECT(ng_games[a]->register_stub != ng_games[b]->register_stub);
                }
}

#define LINE(addr, value) "<Line Type=\"bytes\" Address=\"" addr "\" Value=\"" value "\"/>"
#define ENTRY(name, ver, lines) \
    "<Metadata Title=\"t\" Name=\"" name "\" AppVer=\"" ver "\" AppElf=\"eboot.bin\"><PatchList>" lines "</PatchList></Metadata>\n"

/* PPSA38500's PS Patch System file with entries for both versions, judged for the version that runs */
static void xml_versions(const char *dir)
{
    char sys[600], pattern[600], other[600], logf[600];
    snprintf(sys, sizeof sys, "%s/xml_prospero", dir);
    mkdir(dir, 0777);
    mkdir(sys, 0777);
    snprintf(pattern, sizeof pattern, "%s/%%s.xml", sys);
    snprintf(logf, sizeof logf, "%s/patches.txt", dir);
    char path[640];
    snprintf(path, sizeof path, "%s/PPSA38500.xml", sys);
    put_file(path, "<?xml version=\"1.0\"?>\n<Patch>\n<TitleID><ID>PPSA38500</ID></TitleID>\n"
                   ENTRY("for 01.002.001", "01.002.001", LINE("0x00500000", "11"))
                   ENTRY("for 01.003.001", "01.003.001", LINE("0x00500100", "22"))
                   /* one patch for both versions (the same lines: one id), listed once for each: the copy for the version
                    * that runs counts */
                   ENTRY("both", "01.002.001", LINE("0x00500200", "33"))
                   ENTRY("both", "01.003.001", LINE("0x00500200", "33"))
                   "</Patch>\n");
    snprintf(other, sizeof other, "%s/PPSA01547.xml", sys);
    put_file(other, "<?xml version=\"1.0\"?>\n<Patch>\n<TitleID><ID>PPSA01547</ID></TitleID>\n"
                    ENTRY("PPSA01547's", "01.003.001", LINE("0x00500400", "55")) "</Patch>\n");

    struct ng_cfg cfg;
    ng_cfg_defaults(&cfg);
    cfg.xml_patches = 1; /* the PS Patch System's entries: listed, not applied */
    const char *why = "";

    /* 01.003.001 (PPSA38500 or PPSA01547: one profile) */
    ng_patch_prepare(&cfg, NULL, pattern, logf, NULL);
    ng_patch_launch(&ng_game_gta6_01_003_001, &io, 16ll << 30, 0, ng_game_gta6_01_003_001.pad_lo, 1164);
    EXPECT(xml_state("for 01.003.001", &why) == 1);
    EXPECT(xml_state("for 01.002.001", &why) == 0 && strstr(why, "made for version 01.002.001, not 01.003.001"));
    EXPECT(xml_state("both", &why) == 1);
    EXPECT(xml_state("PPSA01547's", &why) == 1); /* both titles' files are read */

    /* 01.002.001: PPSA38500 only */
    ng_patch_prepare(&cfg, NULL, pattern, logf, NULL);
    ng_patch_launch(&ng_game_gta6, &io, 16ll << 30, 0, ng_game_gta6.pad_lo, 1164);
    EXPECT(xml_state("for 01.002.001", &why) == 1);
    EXPECT(xml_state("for 01.003.001", &why) == 0 && strstr(why, "made for version 01.003.001, not 01.002.001"));
    EXPECT(xml_state("both", &why) == 1);
    EXPECT(xml_state("PPSA01547's", &why) == -1); /* another title's file: not listed once the version is known */

    /* the inputs stamp follows every title's file */
    ng_patch_prepare(&cfg, NULL, pattern, logf, NULL);
    EXPECT(!ng_patch_inputs_changed());
    put_file(other, "<?xml version=\"1.0\"?>\n<Patch>\n<TitleID><ID>PPSA01547</ID></TitleID>\n"
                    ENTRY("PPSA01547's", "01.003.001", LINE("0x00500400", "5566")) "</Patch>\n");
    EXPECT(ng_patch_inputs_changed());
    unlink(path);
    unlink(other);
    unlink(logf);
    rmdir(sys);
}

int main(int argc, char **argv)
{
    char dir[512];
    snprintf(dir, sizeof dir, "%s", argc > 1 ? argv[1] : "/tmp/ng_versions_test");
    for (unsigned g = 0; g < ng_game_count; g++)
        if (ng_games[g]->image_end > mem_bytes)
            mem_bytes = ng_games[g]->image_end;
    mem = calloc(1, mem_bytes);
    if (!mem) {
        printf("FAILED versions_test: no memory for the stand-in game\n");
        return 1;
    }
    profiles();
    xml_versions(dir);
    ng_patch_reset();
    free(mem);
    printf("%s versions_test (%u profiles)\n", fails ? "FAILED" : "ok", ng_game_count);
    return fails != 0;
}
