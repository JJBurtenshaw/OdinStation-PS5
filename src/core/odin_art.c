/* OdinStation's title screens and gameplay pictures (src/core/arcade_art.h), as NaomiStation's: libretro-thumbnails'
 * MAME folder where it has the set, else ArcadeDB's pictures of MAME's set by its name. libretro-thumbnails has only
 * the Gaelco 3D games (Radikal Bikers, Speed Up, Surf Planet); ArcadeDB has the rest. */
#include "../SwanStationPS5.h"

#if defined(STATION_ARCADE_ART) && defined(STATION_ODIN)
#include "arcade_art.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#define ARCADE_ART_ADB "https://adb.arcadeitalia.net/media/mame.current/"
#define ARCADE_ART_LIBRETRO "https://raw.githubusercontent.com/libretro-thumbnails/MAME/master/"

static const struct
{
    const char *set;  /* Odin's */
    const char *mame; /* MAME's set name, for ArcadeDB (NULL: the same) */
    const char *file; /* libretro-thumbnails' MAME file, the same in Named_Titles and Named_Snaps ("" for none) */
} ART[] = {
    {"airtrix", NULL, ""},
    {"airtrixo", NULL, ""},
    {"braveff", NULL, ""},
    {"pharrier", NULL, ""},
    {"swracer", "podrace", ""},
    {"sgnascar", NULL, ""},
    {"sgnascaro", NULL, ""},
    {"von4", NULL, ""},
    {"atvtrack", NULL, ""},
    {"atvtracka", NULL, ""},
    {"gfootbal", NULL, ""},
    {"smashdrv", NULL, ""},
    {"smashdrvb", NULL, ""},
    {"smashdrvs", NULL, ""},
    {"radikalb", NULL, "Radikal Bikers (Version 2.02).png"},
    {"radikalba", NULL, "Radikal Bikers (Version 2.02, Atari license).png"},
    {"footbpow", NULL, ""},
    {"footbpow14", NULL, ""},
    {"footbpow12", NULL, ""},
    {"footbpow11", NULL, ""},
    {"speedup", NULL, "Speed Up (Version 2.20).png"},
    {"speedup21", NULL, ""},
    {"speedup20", NULL, ""},
    {"speedup20a", NULL, ""},
    {"speedup12", NULL, "Speed Up (Version 1.20).png"},
    {"speedup10", NULL, "Speed Up (Version 1.00).png"},
    {"surfplnt", NULL, "Surf Planet (Version 4.1).png"},
    {"surfplnt40", NULL, "Surf Planet (Version 4.0).png"},
    {"surfplnt31", NULL, ""},
    {"surfplnt30", NULL, ""},
    {"surfplnt20", NULL, ""},
    {"surfplnt12", NULL, ""},
    {"surfplnt10", NULL, ""},
    {"rollext", NULL, ""},
};

bool arcade_art_url(const char *set, bool snap, char *url, size_t size)
{
    if (!set || !url || size < 200)
        return false;
    for (size_t i = 0; i < sizeof(ART) / sizeof(ART[0]); ++i)
    {
        if (strcasecmp(ART[i].set, set))
            continue;
        if (ART[i].file[0])
        {
            size_t w = (size_t)snprintf(url, size, "%s%s/", ARCADE_ART_LIBRETRO, snap ? "Named_Snaps" : "Named_Titles");
            for (const unsigned char *p = (const unsigned char *)ART[i].file; *p && w + 4 < size; ++p)
            {
                if (isalnum(*p) || strchr("-._~", *p))
                    url[w++] = (char)*p;
                else
                    w += (size_t)snprintf(url + w, size - w, "%%%02X", *p);
            }
            url[w] = '\0';
            return true;
        }
        /* (the URL holds "arcadeitalia": a miss there is asked again next session, src/covers.c) */
        snprintf(url, size, "%s%s/%s.png", ARCADE_ART_ADB, snap ? "ingames" : "titles",
                 ART[i].mame ? ART[i].mame : ART[i].set);
        return true;
    }
    return false;
}
#endif
