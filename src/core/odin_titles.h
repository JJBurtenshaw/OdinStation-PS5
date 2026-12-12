/*
 * OdinStation: the MAME sets it plays, by their zip's name (src/library.c lists these and no other file, so a whole
 * MAME folder can be the games folder), and the name each is shown under. The Gaelco 3D and C82 boards' sets, as Odin's game
 * list (third_party/odin/odin-games.json) names them; a board joins here when cores/odin/odin_libretro.cpp runs it.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef STATION_ODIN_TITLES_H
#define STATION_ODIN_TITLES_H

#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <strings.h>

typedef struct
{
    const char *set;   /* the zip's name, MAME's */
    const char *title; /* Odin's game list's */
} OdinTitle;

/* The set a path names: its file name without the extension, when the extension is .zip or .7z; NULL otherwise */
static inline const OdinTitle *odin_title_of(const char *path)
{
    static const OdinTitle TITLES[] = {
        /* Gaelco 3D */
        {"radikalb", "Radikal Bikers"},
        {"radikalba", "Radikal Bikers (Atari license)"},
        {"footbpow", "Football Power (version 4.6, prototype)"},
        {"footbpow14", "Football Power (version 1.4)"},
        {"footbpow12", "Football Power (version 1.2)"},
        {"footbpow11", "Football Power (version 1.1)"},
        {"speedup", "Speed Up (version 2.20)"},
        {"speedup21", "Speed Up (version 2.10)"},
        {"speedup20", "Speed Up (version 2.00, 18 February)"},
        {"speedup20a", "Speed Up (version 2.00, 17 February)"},
        {"speedup12", "Speed Up (version 1.20)"},
        {"speedup10", "Speed Up (version 1.00)"},
        {"surfplnt", "Surf Planet (version 4.1)"},
        {"surfplnt40", "Surf Planet (version 4.0)"},
        {"surfplnt31", "Surf Planet (version 3.1)"},
        {"surfplnt30", "Surf Planet (version 3.0)"},
        {"surfplnt20", "Surf Planet (version 2.0)"},
        {"surfplnt12", "Surf Planet (version 1.2)"},
        {"surfplnt10", "Surf Planet (version 1.0)"},
        /* Gaelco C82 */
        {"rollext", "Rolling Extreme"},
        /* Gaelco PowerVR (Neon 250) */
        {"atvtrack", "ATV Track"},
        {"atvtracka", "ATV Track (set 2)"},
        {"gfootbal", "Gaelco Football"},
        {"smashdrv", "Smashing Drive"},
        {"smashdrvb", "Smashing Drive (UK)"},
        {"smashdrvs", "Smashing Drive (Spain, Portugal)"},
        /* SEGA Hikaru (the shared sets hikaru and mie aren't games) */
        {"airtrix", "Air Trix"},
        {"airtrixo", "Air Trix (original)"},
        {"braveff", "Brave Firefighters"},
        {"pharrier", "Planet Harriers"},
        {"swracer", "Star Wars Racer Arcade"},
        {"sgnascar", "NASCAR Arcade"},
        {"sgnascaro", "NASCAR Arcade (original)"},
        {"von4", "Cyber Troopers Virtual-On Force"},
    };
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    const char *dot = strrchr(base, '.');
    if (!dot || (strcasecmp(dot, ".zip") != 0 && strcasecmp(dot, ".7z") != 0))
        return NULL;
    const size_t len = (size_t)(dot - base);
    for (size_t i = 0; i < sizeof(TITLES) / sizeof(TITLES[0]); ++i)
        if (strlen(TITLES[i].set) == len && strncasecmp(base, TITLES[i].set, len) == 0)
            return &TITLES[i];
    return NULL;
}

static inline bool odin_title_known(const char *path)
{
    return odin_title_of(path) != NULL;
}

#endif
