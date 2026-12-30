/*
 * The arcade shelf (STATION_ARCADE_SHELF): Supermodel's shelf and NaomiStation. A game is a ROM set; what is known of it comes
 * from a game list, by its file's name: the host's inside another app (embed_game_info, STATION_EMBEDDED), else the
 * app's own (NaomiStation: src/core/naomi_games.c). The sets of one game (its releases and revisions) share `set`: one
 * game on the shelf, its sets offered as it starts.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef STATION_ARCADE_H
#define STATION_ARCADE_H

#include <stdbool.h>

typedef struct
{
    char title[96];    /* the game's name, without its version */
    char set[96];      /* the same for each of the game's sets */
    char version[96];  /* this set's ("Japan, Revision A"), "" for none */
    char maker[48];
    int year;          /* 0 unknown */
    int rank;          /* the order of the game's sets: 0 its main (parent) set, less for one that goes before it */
    char board[32];    /* its arcade board or system ("Model 3 Step 2.1", "Naomi 2", "Atomiswave") */
    char media[16];    /* what the game came on ("Cartridge", "GD-ROM"), "" when the board says it */
    char about[240];   /* a line about the game, for Details ("" for none) */
    char controls[48]; /* its cabinet's controls, English, a %d the number of buttons ("Joystick, %d buttons") */
    int buttons;
    int players;       /* how many play at once on one cabinet; 0 unknown (no "Players" pill on the shelf) */
    bool non_game;     /* not a game to play: a firmware or setup disc, a satellite unit (Settings > Library > Hide non-games) */
} ArcadeGame;

/* What the game list knows of the game at path (or of a file name); false when it isn't a game it knows. */
bool arcade_game_info(const char *path, ArcadeGame *out);

#if defined(STATION_NAOMI)
/* NaomiStation (src/core/naomi_games.c): a game aimed at the screen, with a light gun or a touchscreen; a touchscreen's */
bool naomi_game_aimed(const char *path);
bool naomi_game_touchscreen(const char *path);
/* a typing game: played with a USB keyboard */
bool naomi_game_keyboard(const char *path);
/* a driving game, its cabinet's a steering wheel or handlebars; the game's own buttons (BTN_*) for a steering wheel's
 * paddles, its gears for most, else L1 and R1 */
bool naomi_game_wheel(const char *path);
/* Samba de Amigo: played with maracas */
bool naomi_game_maracas(const char *path);
/* its ver. 2000, whose five player heights each have their own middle (naomi_maraca_middle) */
bool naomi_game_maracas_2000(const char *path);
/* Gun Survivor 2: a mounted gun, slid to walk and turned to look (naomi_gunstand_pad) */
bool naomi_game_gunstand(const char *path);
/* Virtual-On Oratorio Tangram: two levers, each with a trigger and a turbo button (naomi_twinstick_pad) */
bool naomi_game_twinstick(const char *path);
/* The controller as Virtual-On's levers, after the button mapping (naomi_game_buttons): the right stick is the right
 * lever, whose four directions Flycast reads from R1 (up), L1 (down), R2 (left) and L2 (right). The left one is the
 * D-pad, as in any game. */
void naomi_twinstick_pad(PadState *p);
/* OutTrigger: a joystick to walk and a trackball to aim, the left stick and the right one */
bool naomi_game_aimball(const char *path);
/* How far a stick's axis rolls the trackball this frame, slower near the middle; what is less than a whole step is kept in
 * rest for the next frame */
int naomi_aimball_roll(int16_t axis, float *rest);
/* A game's own places for its buttons (a driving game's gears on L1 and R1, Gun Survivor 2's trigger on R2): for each
 * button the one it presses in the game, NULL for a game without any. Settings' button mapping comes before it, and the
 * game menu's Buttons page replaces it. */
const signed char *naomi_game_buttons(const char *path);
/* The controller as Gun Survivor 2's gun, after the button mapping: the left stick slides it (walks and sidesteps), the
 * right stick turns it, and Options is its button too, which starts the game. deadzone: Flycast's for the sticks, %, taken
 * off each stick here, and added again for Flycast to take off. */
void naomi_gunstand_pad(PadState *p, int deadzone);
#define NAOMI_DEADZONE 15 /* Flycast's dead zone for the sticks, % (its default) */
void naomi_game_paddles(const char *path, int *left, int *right);
/* The force feedback of the cabinet's drive board (src/core/naomi_wheel.c): each effect as Flycast asks for it, from any
 * thread, and what they come to, sent to the wheel (plat_wheel_force) each frame the game runs */
enum
{
    NAOMI_WHEEL_STOP,
    NAOMI_WHEEL_TORQUE, /* a: -1 to 1, positive to the left */
    NAOMI_WHEEL_DAMPER, /* a: the most it may pull, 0 to 1, b: how fast it comes to it */
    NAOMI_WHEEL_SPRING, /* the same */
    NAOMI_WHEEL_SHAKE   /* a: strength, b: Hz, for ms */
};
void naomi_wheel_effect(int effect, float a, float b, unsigned ms);
void naomi_wheel_frame(void);
/* the wheel (-32768 to 32767) as a stick past Flycast's dead zone (%), which it takes off again: a wheel has none */
int16_t naomi_wheel_stick(int steer, int deadzone);
#endif

#if defined(STATION_ARCADE_ART)
/* Where a set's title screen (snap false) or gameplay picture (snap true) is downloaded from; false for a set not on
 * the list. NaomiStation: libretro-thumbnails' file, made a URL, or else ArcadeDB's by the set's name
 * (src/core/naomi_games.c, naomi_art.inc). ChihiroStation: ArcadeDB's (src/core/chihiro_games.c). */
bool arcade_art_url(const char *set, bool snap, char *url, size_t size);
/* ArcadeDB's scraper service, for a set's pictures (adb.arcadeitalia.net/service_scraper.php); after # the picture */
#define ARCADE_ART_ADB "https://adb.arcadeitalia.net/service_scraper.php?ajax=query_mame&game_name="
/* the address arcade_art_url gave made a picture's: ArcadeDB's service asked for its picture's (blocking: a worker
 * thread's, src/art.c); false when it has none */
bool arcade_art_resolve(char *url, size_t size);
/* true when the picture at `path` is nearly one colour, or mostly a mid grey: ArcadeDB's "title screen" of a game MAME
 * doesn't run (a black frame, the BIOS's "naomi multi system." screen or its NAOMI logo), not the game's (src/art.c) */
bool arcade_art_plain(const char *path);
/* a game drawn mostly in 2D (sprites and tiles), by its set or its parent's: Flycast's Automatic resolution gives it 2x */
bool arcade_game_2d(const char *set);
/* A set's picture from an art pack on the console or a drive (MAME's layout, as progettoSNAPS's packs: titles/<set>.png
 * and snap/<set>.png), not nearly plain: its path in `out`. Looked for in <data folder>/artwork, and on each drive in
 * <drive>/<the app's folder>/artwork and <drive>/artwork (src/art.c). */
bool arcade_art_pack(const char *set, bool snap, char *out, size_t size);
#endif

#endif
