/*
 * YmirStation - src/saturn_db.c on a PC: the Redump list's parsing and the helpers the shelf and the covers use.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 *   make test-saturn-db
 */
#include "saturn_db.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK_STR(got, want)                                                                                           \
    do                                                                                                                 \
    {                                                                                                                  \
        if (strcmp((got), (want)) != 0)                                                                                \
        {                                                                                                              \
            printf("FAIL %s:%d: got \"%s\", want \"%s\"\n", __FILE__, __LINE__, (got), (want));                       \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (0)

#define CHECK(cond)                                                                                                    \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(cond))                                                                                                   \
        {                                                                                                              \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                                     \
            ++failures;                                                                                                \
        }                                                                                                              \
    } while (0)

/* Entries in Redump's layout, including the awkward cases: several discs under one product number, two product
 * numbers on one disc, a revision listed before the original, a region list, and a rom line holding its own name. */
static const char DAT[] =
    "clrmamepro (\n"
    "\tname \"Sega - Saturn\"\n"
    "\tdescription \"Sega - Saturn\"\n"
    ")\n"
    "\n"
    "game (\n"
    "\tname \"Panzer Dragoon Saga (USA) (Disc 2)\"\n"
    "\tdescription \"Panzer Dragoon Saga (USA) (Disc 2)\"\n"
    "\tserial \"MK-81307\"\n"
    "\trom ( name \"Panzer Dragoon Saga (USA) (Disc 2).cue\" size 100 crc 00000000 )\n"
    ")\n"
    "\n"
    "game (\n"
    "\tname \"Panzer Dragoon Saga (USA) (Disc 1)\"\n"
    "\tserial \"MK-81307\"\n"
    "\trom ( name \"Panzer Dragoon Saga (USA) (Disc 1).cue\" size 100 crc 00000000 )\n"
    ")\n"
    "\n"
    "game (\n"
    "\tname \"Nights into Dreams... (USA) (Rev A)\"\n"
    "\tserial \"MK-81020\"\n"
    ")\n"
    "\n"
    "game (\n"
    "\tname \"Nights into Dreams... (USA)\"\n"
    "\tserial \"MK-81020\"\n"
    ")\n"
    "\n"
    "game (\n"
    "\tname \"Sakura Taisen (Japan) (Disc 1) (Rev A)\"\n"
    "\tserial \"GS-9037, GS-9037-01\"\n"
    ")\n"
    "\n"
    "game (\n"
    "\tname \"Guardian Heroes (USA, Europe)\"\n"
    "\tserial \"T-4507H\"\n"
    ")\n"
    "\n"
    "game (\n"
    "\tname \"No Serial Demo (Japan) (Demo)\"\n"
    ")\n";

int main(void)
{
    char out[256];

    /* product numbers */
    CHECK(saturn_serial_key(" mk-81086 ", out, sizeof(out)));
    CHECK_STR(out, "MK-81086");
    CHECK(!saturn_serial_key("SLUS_010.41", out, sizeof(out)));
    CHECK(!saturn_serial_key("   ", out, sizeof(out)));
    CHECK(!saturn_serial_key("T-1206G", out, 4)); /* doesn't fit */

    /* titles and regions */
    saturn_title("Panzer Dragoon Saga (USA) (Disc 1)", out, sizeof(out));
    CHECK_STR(out, "Panzer Dragoon Saga");
    saturn_title("Sakura Taisen (Japan) (Disc 1) (Rev A) [b]", out, sizeof(out));
    CHECK_STR(out, "Sakura Taisen");
    saturn_title("Nights into Dreams... (USA)", out, sizeof(out));
    CHECK_STR(out, "Nights into Dreams...");
    saturn_name_region("Guardian Heroes (USA, Europe)", out, sizeof(out));
    CHECK_STR(out, "USA");
    saturn_name_region("Sakura Taisen (Japan) (Disc 1)", out, sizeof(out));
    CHECK_STR(out, "Japan");
    saturn_name_region("Some Game (Disc 1)", out, sizeof(out));
    CHECK_STR(out, "");

    CHECK(saturn_region_code("USA", "") == 1);
    CHECK(saturn_region_code("Germany", "") == 2);
    CHECK(saturn_region_code("Japan", "MK-81086") == 3); /* the name's region wins */
    CHECK(saturn_region_code("", "T-1206G") == 3);
    CHECK(saturn_region_code("", "GS-9001") == 3);
    CHECK(saturn_region_code("", "MK-81086") == 1);
    CHECK(saturn_region_code("", "T-4507H") == 1);
    CHECK(saturn_region_code("", "MK-81086-50") == 2);
    CHECK(saturn_region_code("", "T-4507H-50") == 2);
    CHECK(saturn_region_code("", "") == 0);

    /* picture names */
    saturn_thumbnail_name("Sonic 3D Blast: Flickies' Island? (USA)", out, sizeof(out));
    CHECK_STR(out, "Sonic 3D Blast_ Flickies' Island_ (USA)");
    CHECK(saturn_without_disc("Panzer Dragoon Saga (USA) (Disc 1)", out, sizeof(out)));
    CHECK_STR(out, "Panzer Dragoon Saga (USA)");
    CHECK(!saturn_without_disc("Nights into Dreams... (USA)", out, sizeof(out)));

    /* the list -> the index */
    const char *dat = "test_saturn_db.dat", *index = "test_saturn_db.txt";
    FILE *f = fopen(dat, "w");
    CHECK(f != NULL);
    if (!f)
        return 1;
    fputs(DAT, f);
    fclose(f);
    int n = saturn_dat_index(dat, index);
    CHECK(n == 5); /* MK-81307, MK-81020, GS-9037, GS-9037-01, T-4507H */

    static const char *const want[] = {
        SATURN_DB_HEADER,
        "GS-9037\tSakura Taisen\t\t0\t\t\t0\t0\t0\t\tSakura Taisen (Japan) (Disc 1) (Rev A)\tJapan",
        "GS-9037-01\tSakura Taisen\t\t0\t\t\t0\t0\t0\t\tSakura Taisen (Japan) (Disc 1) (Rev A)\tJapan",
        "MK-81020\tNights into Dreams...\t\t0\t\t\t0\t0\t0\t\tNights into Dreams... (USA)\tUSA",
        "MK-81307\tPanzer Dragoon Saga\t\t0\t\t\t0\t0\t0\t\tPanzer Dragoon Saga (USA) (Disc 1)\tUSA",
        "T-4507H\tGuardian Heroes\t\t0\t\t\t0\t0\t0\t\tGuardian Heroes (USA, Europe)\tUSA",
    };
    f = fopen(index, "r");
    CHECK(f != NULL);
    char line[512];
    size_t i = 0;
    while (f && fgets(line, sizeof(line), f))
    {
        line[strcspn(line, "\n")] = '\0';
        if (i < sizeof(want) / sizeof(want[0]))
            CHECK_STR(line, want[i]);
        ++i;
    }
    CHECK(i == sizeof(want) / sizeof(want[0]));
    if (f)
        fclose(f);
    CHECK(saturn_dat_index("no-such-file.dat", index) == -1);
    remove(dat);
    remove(index);

    printf(failures ? "saturn_db: %d failures\n" : "saturn_db: all checks passed\n", failures);
    return failures ? 1 : 0;
}
