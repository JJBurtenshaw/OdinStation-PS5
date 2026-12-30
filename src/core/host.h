/*
 * SwanStationPS5 - libretro host for the statically linked SwanStation core.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef SwanStationPS5_HOST_H
#define SwanStationPS5_HOST_H

#include "../SwanStationPS5.h"
#include "../gamedb.h"

/* serial: the disc's (SLUS-00662), for the emulator choice and the memory
 * card; may be empty. */
bool host_load(const char *game_path, const char *serial, const Paths *paths, const Settings *settings,
               char *error, size_t error_size);
void host_unload(void);
/* Called over and over while a game loads on a thread of its own (NaomiStation: Flycast), with how far it is (0 to 1),
 * to draw a frame; NULL: the game loads on the calling thread, nothing drawn meanwhile */
void host_set_load_frame(void (*frame)(float progress));
bool host_loaded(void);
/* The core stopped the game on an emulation error it can't go on from: back to the shelf (no states of it are kept). */
bool host_core_stopped(void);
/* "SwanStation": the emulator of the loaded game */
const char *host_core_name(void);
/* The emulator a game would get with these settings ("SwanStation"). */
const char *host_emulator_for(const Settings *settings, const char *serial);

void host_set_pads(const PadState pads[SwanStationPS5_MAX_PADS]);
/* Port 1's device for the next host_load: 0 a pad, 1 GunCon, 2 Justifier. */
void host_set_gun(int device);
#if defined(STATION_SPLIT_SCREEN)
/* The players on a split screen for the next host_load (controls_split_players), 1 for none */
void host_set_split_players(int players);
/* How many of them a game for up to `game_max` linked players starts with; 1, no split screen, for a game that can't
 * link (game_max 0 or 1). For the core's code in host_load: the number stays the same until the next start. */
int host_split_players(int game_max);
#endif
#if defined(STATION_MD)
/* MegaStation: the multitap in port 1 for the next host_load (controls_md_multitap_for): 0 none, 1 the Team Player, 2 the
 * 4 Way Play */
void host_set_md_multitap(int tap);
#endif
#if defined(STATION_MD) && defined(STATION_VR)
/* MegaStation and PS VR2: the game's frames to the headset (on: Settings > PS VR2 on); the Sega VR headset in port 2
 * for the next game started (Nuclear Rush, with PS VR2 on), and where the player's head points (degrees turned right of
 * straight ahead, and up) */
void host_set_vr(bool on);
void host_set_segavr(bool on);
bool host_segavr(void);
bool host_segavr_waiting(void); /* the game waiting on the Sega VR headset after resetting it (run fast meanwhile) */
void host_segavr_head(float right, float up);
#endif
/* The console region the core is told while a BIOS starts with no disc ("NTSC-U", "NTSC-J", "PAL"); NULL for the settings' own. */
void host_set_region_override(const char *region);
/* The disc of a multi-disc game the next host_load starts on (0 is the first); -1 leaves it to the saved one. */
void host_set_initial_disc(int index);
/* Other controllers for the next host_load: 0 pads, 1 NeGcon in every port, 2 a mouse in port 1. */
void host_set_special(int device);
bool host_analog_mode(int port); /* the controller in this port is in analog mode (the core said so) */
void host_apply_devices(const Settings *settings); /* the controller types, while a game runs */
/* Known fixes for the next host_load (GDB_* from gamedb.h): settings the game breaks with. */
void host_set_fixes(unsigned flags, const GameInfo *info);
/* How hard the game is rumbling this player's controller now, 0..1. */
float host_rumble_level(int port);
void host_run_frame(void);
/* Run-ahead: frames run only to show the future are silent and don't rumble. */
void host_set_speculative(bool on);
uint64_t host_run_worst_us(bool reset); /* the longest core->run on this thread since the last reset */
uint32_t host_frames_new(void);      /* the core's frames so far: the game's own... */
uint32_t host_frames_repeated(void); /* ...and the ones that repeat the last (a 30 fps game on a 60 fps core) */
void host_reset(void);
void host_apply_settings(const Settings *settings); /* takes effect without reloading */

double host_fps(void);
bool host_frame_ahead(void); /* a heavy game run a frame ahead on the emulation thread */
int host_sample_rate(void);
float host_aspect(void);
/* Latest frame; returns NULL when the core has not produced one yet. */
const void *host_frame(int *width, int *height, size_t *pitch, int *pixel_format,
                       bool *fresh);

bool host_save_state(const char *path);
bool host_load_state(const char *path);
/* Save states in memory (rewind, quick resume). */
size_t host_state_size(void);
bool host_serialize(void *buffer, size_t size);
bool host_unserialize(const void *buffer, size_t size);
/* The latest frame scaled to w x h RGBA (save-state thumbnails). */
bool host_capture(uint8_t *rgba, int w, int h);
/* One asynchronous thumbnail at a time: -1 failed, 0 pending, 1 ready. */
int host_capture_begin(uint8_t *rgba, int w, int h);
int host_capture_poll(uint8_t *rgba, int w, int h, bool wait);
/* Folder the core reads fan-translation patches from (before host_load). */
void host_set_patches_dir(const char *dir);

/* For RetroAchievements */
struct retro_memory_map;
const struct retro_memory_map *host_memory_map(void);
void *host_memory_data(unsigned id); /* retro_get_memory_data of the running core */
size_t host_memory_size(unsigned id);

/* Where the in-game menu's Screenshot keeps the game's picture (embedded_screenshot; OdinStation's app_game_screenshot):
 * SHOT_SHELF the game's picture on the shelf (as a cover picked by hand), SHOT_DETAILS its gameplay picture in
 * Details, SHOT_SAVE a new file in <root>/screenshots */
enum
{
    SHOT_SHELF,
    SHOT_DETAILS,
    SHOT_SAVE
};

#if defined(STATION_EMBEDDED)
/* the host app's game, under the in-game menu (main.c's station_embedded_menu): its states, reset and picture */
bool embedded_host_active(void);
bool embedded_host_can_save(void);
bool embedded_host_in_test(void);
#endif
#if defined(STATION_EMBEDDED) || defined(STATION_ODIN)
/* the game's buttons, for the in-game menu's Buttons (OdinStation: the core's list, main.c) */
int embedded_buttons_count(void);
/* Screens (a game on two): 0 for a game on one, else 1 (the left one shown) or 2 (both); set: both or the left */
int embedded_screens(void);
void embedded_screens_set(bool both);
/* The in-game menu's Screenshot: the game's picture as the menu opened over it (its letterbox left out), saved where
 * asked: SHOT_SHELF the game's picture on the shelf (as a cover picked by hand), SHOT_DETAILS its gameplay picture in
 * Details, SHOT_SAVE a new file in <root>/screenshots. False (and why, in msg) when it couldn't be. */
bool embedded_screenshot(int where, char *msg, size_t size);
const char *embedded_button_name(int index);
int embedded_button_get(int index);
void embedded_button_set(int index, int choice);
int embedded_button_choices(int index); /* 0 the pad's buttons, 2 Off and On */
void embedded_buttons_reset(void);
bool embedded_host_save_state(const char *path);
bool embedded_host_load_state(const char *path);
void embedded_host_reset(void);
bool embedded_host_capture(uint8_t *rgba, int w, int h);
#endif

int host_disc_count(void);
/* NaomiStation, a game on linked boards (F355 Challenge): its screens, 1 (the Twin), 2 (two players in split screen, the
 * Twin's, Virtual-On's or SlashOut's, always side by side) or 3 (the Deluxe, Challenge 2); 0 for a game on one board.
 * What is shown, kept from one game to the next (Settings.f355_view): the first four are src/platform/vk/vk_wall.h's;
 * with one screen all but the main board's show it. host_multiboard_views: there is more than one of them to pick from
 * (Virtual-On's and SlashOut's cabinets have one board each: nothing else to show). */
enum
{
    MULTIBOARD_CABINET,  /* the three screens as they stand in the cabinet, the side ones turned */
    MULTIBOARD_CLOSE,    /* the same from closer */
    MULTIBOARD_ROW_GAPS, /* in a row, a gap between */
    MULTIBOARD_ROW,      /* in a row, edge to edge */
    MULTIBOARD_MIDDLE,   /* the middle one alone */
    MULTIBOARD_MAIN,     /* the main board's picture: its start, its errors and its test menu */
    MULTIBOARD_VIEWS
};
int host_multiboard_screens(void);
bool host_multiboard_views(void);
int host_multiboard_view(void);
void host_multiboard_view_set(int view);
#if defined(STATION_NAOMI)
/* The game's cabinet controls on the pad's buttons, for the game menu's Buttons page: each one's button before any
 * mapping (BTN_*, the light gun's as input_state_cb gives them) and its name, Flycast's for the game. How many. */
typedef struct
{
    int button;
    char name[64];
} HostControl;
int host_game_controls(HostControl *out, int max);
/* A GD-ROM game's machine still starting (its BIOS, the game's first loading), run fast and silent meanwhile */
bool host_booting(void);
#endif
int host_disc_index(void);
bool host_disc_select(int index);

/* GameShark codes, to the running core */
void host_cheat_reset(void);
void host_cheat_set(unsigned index, const char *code);

#if defined(STATION_MD)
/* MegaStation: the Sega CD BIOSes in `dir`, whatever their names: each region's file (Japan, USA, Europe), "" if none */
void host_md_bios_scan(const char *dir, char names[3][128]);
/* ...every one of a region's (0 Japan, 1 USA, 2 Europe), Automatic's choice first; how many */
int host_md_bios_list(const char *dir, int region, char names[][128], int max);
/* the one to use for a region: a file of the BIOS folder, or "" for Automatic (Settings > System > BIOS) */
void host_md_bios_choose(int region, const char *name);
/* what a file of the BIOS folder is, known by its CRC-32 ("Sega CD Model 2 v2.11X"), or "" */
void host_md_bios_identity(const char *dir, const char *name, char *out, size_t size);
/* ...and the 32X's: its 68000 vectors, Master SH-2 and Slave SH-2 BIOS (32X_G, _M, _S), "" for each not there */
void host_md_32x_scan(const char *dir, char names[3][128]);
#endif

#if defined(SwanStationPS5_CORE_YMIR)
/* YmirStation: the BIOS folder's Saturn BIOSes for a side (0 Japanese games, 1 the others), Automatic's choice first;
 * what one is, known by its CRC-32 ("Saturn v1.01 (Japan)"), or "" */
int host_saturn_bios_list(const char *dir, int side, char names[][128], int max);
void host_saturn_bios_identity(const char *dir, const char *name, char *out, size_t size);
#endif
#if defined(STATION_SNES)
/* CycleStation: what the BIOS folder has of a coprocessor's firmware ("dsp1b"), found by its CRC-32 under any name: the
 * file(s) in out ("" none); true when all of it is there */
bool host_snes_firmware_describe(const char *dir, const char *chip, char *out, size_t size);
#endif
/* The path of a file of the BIOS folder `dir` by the name the BIOS lists give it: "<zip>/<file>" for one of a zip's */
void host_bios_path(const char *dir, const char *name, char *out, size_t size);

/* TurboStation: the newest System Card in the BIOS folder or its zips, "<name> (<file>)"; false for none */
bool host_pce_syscard_found(const char *dir, char *out, size_t size);

#if defined(STATION_STEREO)
/* StereoStation: Settings > Display > 3D view (Settings.vb_view): what the TV shows of the 3D games' two eyes
 * (src/core/stereo_rgb.c), at once; and the eyes to a PS VR2 headset while it's on */
void host_stereo_view(int view);
void host_set_vr(bool on);
/* the next host_load plays this file instead of the game's (an arcade game's other ROM set, chosen as it starts);
 * NULL or "" for the game's own. Used once. */
void host_set_arcade_set(const char *path);
#endif

#if defined(STATION_VB)
/* RedStation: Settings > Display > 3D view and Colour (Settings.vb_view, vb_colour): what the TV shows of the two eyes
 * (src/core/stereo.c), at once, the game paused or not */
void host_vb_view(int view, int colour);
#endif

#endif
