/*
 * SwanStationPS5 - reads the sectors of a .chd for RetroAchievements' game hash.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef SwanStationPS5_CHD_READER_H
#define SwanStationPS5_CHD_READER_H

/* Teaches rcheevos' disc hashing to open .chd (through libchdr, which the core already carries), so a .chd hashes the
 * same as the uncompressed disc image. Other images keep rcheevos' own reader. */
void ra_chd_reader_init(void);

/* The first 2048 bytes of a .chd disc's first track (its data, as a .iso has it): false when it can't be read, or with no
 * libchdr to read it (STATION_NO_CHD). MegaStation tells a Sega CD disc from a Sega CD 32X one by it. */
#include <stdbool.h>
#include <stdint.h>
bool ra_chd_first_sector(const char *path, uint8_t out[2048]);

#endif
