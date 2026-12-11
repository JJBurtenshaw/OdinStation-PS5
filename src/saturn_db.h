/*
 * YmirStation - what the shelf knows about Saturn discs, from Redump's list (libretro-database's
 * metadat/redump/Sega - Saturn.dat): each product number's name, title and region.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Plain C, no SDL: src/gamedb.c downloads the list and calls saturn_dat_index to turn it into the index it reads
 * (<root>/cache/gamedb.txt, the same line layout as DuckStation's, plus the Redump name and the region), and the
 * shelf and the covers call the helpers. tests/test_saturn_db.c tries them on a PC.
 */
#ifndef SwanStationPS5_SATURN_DB_H
#define SwanStationPS5_SATURN_DB_H

#include <stdbool.h>
#include <stddef.h>

/* The index's first line, the version of its layout (a PS1 index or an older Saturn one is rebuilt). */
#define SATURN_DB_HEADER "#saturn1"

/* A product number as the index keys it: upper case, without spaces ("mk-81086 " -> "MK-81086"). False when nothing
 * is left or it holds anything but letters, digits and dashes. */
bool saturn_serial_key(const char *serial, char *out, size_t size);

/* The title shown for a Redump name: without its bracketed tags.
 * "Panzer Dragoon Saga (USA) (Disc 1)" -> "Panzer Dragoon Saga". */
void saturn_title(const char *name, char *out, size_t size);

/* The region in a Redump name's tags: "USA", "Japan", "Europe" (or a European country), "Brazil", "Korea", "Asia",
 * "Taiwan"... as written; "" when it names none. */
void saturn_name_region(const char *name, char *out, size_t size);

/* The shelf's region for a game: 1 USA (and Brazil), 2 Europe, 3 Japan (and the rest of Asia), 0 unknown. From the
 * region of its Redump name when known, else from the shape of its product number ("T-1206G" Japan, "MK-81086" USA,
 * "MK-81086-50" Europe). */
int saturn_region_code(const char *region, const char *serial);

/* The file name libretro-thumbnails gives a picture of this Redump name (&*:`<>?\|" and / become _). */
void saturn_thumbnail_name(const char *name, char *out, size_t size);

/* The name without " (Disc N)": multi-disc games often have one picture for the whole set. False when it has none. */
bool saturn_without_disc(const char *name, char *out, size_t size);

/* Redump's .dat -> the index at `index_path` (written beside it, then renamed): one sorted line per product number,
 *   serial TAB title TAB genre TAB year TAB developer TAB publisher TAB min TAB max TAB flags TAB settings TAB name TAB region
 * with genre, developer, publisher and settings empty and the numbers 0 (Redump doesn't list them). A product number
 * several discs share keeps the best of them for its name: disc 1 or no disc, then no revision or prerelease tag,
 * then the shortest. Returns the number of product numbers, -1 when the .dat can't be read or the index written. */
int saturn_dat_index(const char *dat_path, const char *index_path);

#endif
