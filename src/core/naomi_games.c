/*
 * NaomiStation's game list: every Naomi, Naomi 2 and Atomiswave game Flycast runs, by its MAME set name (the zip's
 * name), with its title, maker, year, system and media (naomi_games.inc, made by tools/make-naomi-games.py).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "../SwanStationPS5.h"
#if defined(STATION_NAOMI)
#include "../arcade.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static const struct
{
    const char *name, *parent, *title, *version, *maker;
    int year;
    const char *system, *media;
    int non_game;
    const char *rom_parent, *bios;
} GAMES[] = {
#include "naomi_games.inc"
};

/* The sets a game on an NFS share is copied with before it starts (src/main.c, nfs_copy_begin): its own, the parent set
 * whose ROMs it shares and its BIOS set, one a line. 0 for a GD-ROM or CompactFlash game, which isn't copied: its zip
 * is small and its disc (MAME's chds folder) is read as it plays; -1 for a set not on the list. */
int arcade_sets_of(const char *name, char *out, size_t size)
{
    for (size_t i = 0; i < sizeof(GAMES) / sizeof(GAMES[0]); ++i)
        if (!strcasecmp(GAMES[i].name, name))
        {
            if (!strcmp(GAMES[i].media, "GD-ROM") || !strcmp(GAMES[i].media, "CompactFlash"))
                return 0;
            int n = snprintf(out, size, "%s\n", GAMES[i].name);
            if (GAMES[i].rom_parent[0] && n >= 0 && (size_t)n < size)
                n += snprintf(out + n, size - (size_t)n, "%s\n", GAMES[i].rom_parent);
            if (GAMES[i].bios[0] && n >= 0 && (size_t)n < size)
                n += snprintf(out + n, size - (size_t)n, "%s\n", GAMES[i].bios);
            return n;
        }
    return -1;
}

/* The games drawn mostly in 2D, sprites and tiles, by their main set: at 1440x1080 (2.25x) their sprites and tiles show
 * single-pixel gaps (Street Fighter Zero 3 Upper), so Settings' Automatic resolution gives them a whole 2x */
static const char *const GAMES_2D[] = {
    "ausfache", "azumanga", "capsnk", "cfield", "cleoftp", "cvs2", "cvsgd", "fotns", "ggisuka", "ggx", "ggx15",
    "ggxx", "ggxxac", "ggxxrl", "ggxxsla", "gwing2", "jingystm", "karous", "kofnw", "kofxi", "kov7sprt",
    "kurucham", "magicpop", "mbaa", "meltyb", "meltybld", "mslug6", "mvsc2", "ngbc", "puyoda", "puyofev",
    "qmegamis", "rhytngk", "rumblef", "rumblef2", "samsptk", "sfz3ugd", "shikgam2", "sl2007", "ss2005",
    "starseek", "suchie3", "takoron", "tetgiant", "tetkiwam", "trgheart", "usagiym",
};

bool arcade_game_2d(const char *set)
{
    const char *main_set = set;
    for (size_t i = 0; i < sizeof(GAMES) / sizeof(GAMES[0]); ++i)
        if (!strcasecmp(GAMES[i].name, set))
        {
            if (GAMES[i].parent[0])
                main_set = GAMES[i].parent;
            break;
        }
    for (size_t i = 0; i < sizeof(GAMES_2D) / sizeof(GAMES_2D[0]); ++i)
        if (!strcasecmp(GAMES_2D[i], main_set))
            return true;
    return false;
}

/* How many play at once on one cabinet, by the game's main set (its parent's for another): MAME's controls for each
 * game (naomi.cpp, dc_atomiswave.cpp), one cabinet's for the racing, flight, card and medal games, which link
 * cabinets for more. The ones for four are Flycast's (maple_jvs.cpp, maple_cfg.cpp: it gives them all four pads).
 * A game not here shows no "Players" pill */
static const struct
{
    const char *set;
    int players;
} PLAYERS[] = {
    {"18wheelr", 1}, {"alienfnt", 2}, {"alpilot", 1}, {"anmlbskt", 2}, {"anpanman2", 1}, {"asndynmt", 2},
    {"ausfache", 2}, {"azumanga", 2}, {"basschal", 1}, {"bdrdown", 2}, {"beachspi", 2}, {"blokpong", 2},
    {"capsnk", 2}, {"cfield", 2}, {"chocomk", 2}, {"claychal", 2}, {"cleoftp", 2}, {"clubk2k3", 1},
    {"clubkcyc", 1}, {"clubkprz", 1}, {"clubkpzb", 1}, {"confmiss", 2}, {"crackndj", 2}, {"crakndj2", 2},
    {"crzytaxi", 1}, {"csmash", 2}, {"cspike", 2}, {"cvs2", 2}, {"cvsgd", 2}, {"deathcox", 2},
    {"demofist", 2}, {"derbyo2k", 1}, {"derbyoc", 1}, {"derbyoc2", 1}, {"derbyocw", 1}, {"dirtypig", 4}, {"doa2m", 2}, {"dolphin", 2},
    {"dragntr", 1}, {"dragntr2", 1}, {"dragntr3", 1}, {"dybb99", 2}, {"dybbnao", 2}, {"dygolf", 1},
    {"f355", 1}, {"f355twn2", 1}, {"fotns", 2}, {"ftspeed", 1}, {"ggisuka", 4}, {"ggram2", 2},
    {"ggx", 2}, {"ggx15", 2}, {"ggxx", 2}, {"ggxxac", 2}, {"ggxxrl", 2}, {"ggxxsla", 2},
    {"gram2000", 2}, {"gundmct", 2}, {"gundmxgd", 2}, {"gunsur2", 1}, {"gwing2", 2}, {"hmgeo", 2},
    {"hopper", 1}, {"hotd2", 2}, {"ikaruga", 2}, {"illvelo", 2}, {"inidv3cy", 1}, {"initd", 1}, {"initdv2j", 1},
    {"initdv3e", 1}, {"inunoos", 1}, {"jambo", 1}, {"jingystm", 2}, {"karous", 2}, {"keyboard", 1},
    {"kingrt66", 1}, {"kofnw", 2}, {"kofxi", 2}, {"kov7sprt", 2}, {"kurucham", 2}, {"lupinsho", 2},
    {"luptype", 2}, {"mamonoro", 2}, {"manicpnc", 2}, {"marstv", 2}, {"maxspeed", 1}, {"mazan", 2},
    {"mbaa", 2}, {"meltyb", 2}, {"meltybld", 2}, {"moeru", 2}, {"mok", 2}, {"monkeyba", 1},
    {"mslug6", 2}, {"mushi2k3", 2}, {"mushi2k4", 2}, {"mushi2k5", 2}, {"mushi2k61", 2}, {"mushi2k62", 2}, {"mushik2e", 2}, {"mushik4e", 2},
    {"mushike", 2}, {"mvsc2", 2}, {"ngbc", 2}, {"ninjaslt", 2}, {"ntvmys", 1}, {"otrigger", 2},
    {"pjustic", 2}, {"pstone", 2}, {"pstone2", 4}, {"psyvar2", 2}, {"puyoda", 2}, {"puyofev", 2},
    {"qmegamis", 2}, {"quizqgd", 2}, {"radirgy", 2}, {"radirgyn", 2}, {"rangrmsn", 1}, {"rhytngk", 1},
    {"ringout", 4}, {"rumblef", 2}, {"rumblef2", 2}, {"salmankt", 2}, {"samba", 2}, {"samba2k", 2},
    {"samsptk", 2}, {"senko", 2}, {"senkosp", 2}, {"sfz3ugd", 2}, {"sgdrvsim", 1}, {"sgtetris", 2},
    {"shaktam", 2}, {"shaktamb", 2}, {"shaktmsp", 2}, {"shikgam2", 2}, {"shootopl", 2}, {"shootpl", 2},
    {"shootplm", 2}, {"shors2k2", 1}, {"sl2007", 2}, {"slasho", 2}, {"smarinef", 1}, {"smlg99", 2}, {"soulsurf", 2},
    {"spawn", 2}, {"spkrbtl", 2}, {"sprtjam", 2}, {"sprtshot", 2}, {"ss2005", 1}, {"sstrkfgt", 1},
    {"starseek", 2}, {"suchie3", 1}, {"sushibar", 2}, {"takoron", 2}, {"tduno", 1}, {"tduno2", 1},
    {"tetkiwam", 2}, {"tokyobus", 1}, {"totd", 2}, {"toukon4", 2}, {"toyfight", 2}, {"trgheart", 2}, {"trizeal", 2},
    {"undefeat", 2}, {"usagiym", 1}, {"vathlete", 2}, {"vf4", 2}, {"vf4cart", 2}, {"vf4evo", 2},
    {"vf4tuned", 2}, {"vfurlong", 1}, {"virnba", 2}, {"vonot", 2}, {"vs2_2k", 2}, {"vstrik3", 2},
    {"vtenis2c", 2}, {"vtennis", 2}, {"waidrive", 2}, {"wccf116", 1}, {"wccf212e", 1}, {"wccf234j", 1},
    {"wccf310j", 1}, {"wccf322e", 1}, {"wccf341j", 1}, {"wccf400j", 1}, {"wldkicks", 2}, {"wldrider", 1},
    {"wrungp", 1}, {"wsbbgd", 2}, {"wwfroyal", 2}, {"xtrmhnt2", 2}, {"xtrmhunt", 2}, {"zerogu2", 2},
    {"zombrvn", 2}, {"zunou", 1},
};

static int players_of_set(const char *set)
{
    for (size_t i = 0; set && i < sizeof(PLAYERS) / sizeof(PLAYERS[0]); ++i)
        if (!strcasecmp(PLAYERS[i].set, set))
            return PLAYERS[i].players;
    return 0;
}

/* Each set's cabinet controls, for the shelf's pill (tools/make-naomi-controls.py, from Flycast's lists) */
static const struct
{
    const char *name, *controls;
    int buttons;
} CONTROLS[] = {
#include "naomi_controls.inc"
};

static const char *controls_of(const char *set, int *buttons)
{
    for (size_t i = 0; i < sizeof(CONTROLS) / sizeof(CONTROLS[0]); ++i)
        if (!strcasecmp(CONTROLS[i].name, set))
        {
            *buttons = CONTROLS[i].buttons;
            return CONTROLS[i].controls;
        }
    return NULL;
}

/* NaomiStation: the games aimed at the screen, a light gun's or a touchscreen's (the controller's gyro aims them) */
bool naomi_game_aimed(const char *path)
{
    ArcadeGame info;
    if (!arcade_game_info(path, &info))
        return false;
    return !strcmp(info.controls, "Light gun") || !strcmp(info.controls, "Touchscreen");
}

/* NaomiStation: a touchscreen's games (the touchpad can point for them) */
bool naomi_game_touchscreen(const char *path)
{
    ArcadeGame info;
    return arcade_game_info(path, &info) && !strcmp(info.controls, "Touchscreen");
}

/* NaomiStation: the typing games (a USB keyboard's keys go to them) */
bool naomi_game_keyboard(const char *path)
{
    ArcadeGame info;
    return arcade_game_info(path, &info) && !strcmp(info.controls, "Keyboard");
}

/* NaomiStation: the driving games (a steering wheel's, handlebars'), whose pedals are on R2 and L2 */
bool naomi_game_wheel(const char *path)
{
    ArcadeGame info;
    return arcade_game_info(path, &info) &&
           (!strcmp(info.controls, "Steering wheel") || !strcmp(info.controls, "Handlebars"));
}

/* NaomiStation: Samba de Amigo's sets (a controller can be each maraca) */
bool naomi_game_maracas(const char *path)
{
    ArcadeGame info;
    return arcade_game_info(path, &info) && !strcmp(info.controls, "Maracas");
}

bool naomi_game_maracas_2000(const char *path)
{
    ArcadeGame info;
    return naomi_game_maracas(path) && arcade_game_info(path, &info) && info.year == 2000;
}

/* NaomiStation: Gun Survivor 2 */
bool naomi_game_gunstand(const char *path)
{
    ArcadeGame info;
    return arcade_game_info(path, &info) && !strcmp(info.controls, "Gun controller");
}

/* NaomiStation: Virtual-On Oratorio Tangram */
bool naomi_game_twinstick(const char *path)
{
    ArcadeGame info;
    return arcade_game_info(path, &info) && !strcmp(info.controls, "Twin sticks");
}

/* NaomiStation: OutTrigger */
bool naomi_game_aimball(const char *path)
{
    ArcadeGame info;
    return arcade_game_info(path, &info) && !strcasecmp(info.set, "otrigger");
}

int naomi_aimball_roll(int16_t axis, float *rest)
{
    const float dead = 0.12f, full = 4.0f; /* (the game turns all the way round in about 350 steps) */
    const float v = axis / 32767.0f, a = fabsf(v);
    if (a <= dead)
    {
        *rest = 0.0f;
        return 0;
    }
    const float k = (a - dead) / (1.0f - dead);
    *rest += copysignf(k * k * full, v);
    const int steps = (int)*rest;
    *rest -= (float)steps;
    return steps;
}

/* A steering wheel's paddles, left and right, by the game's main set: the cabinet's gear lever (or shift paddles), down and
 * up, on the buttons Flycast reads it from (naomi_roms_input.h, by libretro.cpp's nao_joymap and aw_joymap). True when
 * they are gears. */
static bool paddles_of(const char *path, int *left, int *right)
{
    static const struct
    {
        const char *set; /* a main set, or with a trailing '*' a family */
        int left, right;
        bool gears;
    } PADDLES[] = {
        {"initd*", BTN_CIRCLE, BTN_CROSS, true},       /* gear down, gear up */
        {"inidv3c*", BTN_CIRCLE, BTN_CROSS, true},
        {"f355*", BTN_CROSS, BTN_CIRCLE, true},        /* the cabinet's own paddles, left and right */
        {"crzytaxi", BTN_DOWN, BTN_UP, true},          /* reverse, drive */
        {"ftspeed", BTN_DOWN, BTN_UP, true},           /* low, high */
        {"maxspeed", BTN_DOWN, BTN_UP, true},
        {"18wheel*", BTN_SQUARE, BTN_CIRCLE, true},    /* reverse, low / high */
        {"kingrt66*", BTN_SQUARE, BTN_TRIANGLE, true}, /* low, high */
        {"tokyobus", BTN_CIRCLE, BTN_SQUARE, true},    /* reverse, front */
        {"jambo", BTN_CROSS, BTN_CIRCLE, true},        /* the lever down, up */
        {"alienfnt*", BTN_CROSS, BTN_SQUARE, false},   /* left shot, right shot */
    };
    *left = BTN_L1;
    *right = BTN_R1;
    const char *slash = strrchr(path ? path : "", '/');
    const char *name = slash ? slash + 1 : path ? path : "";
    const size_t length = strcspn(name, ".");
    for (size_t i = 0; i < sizeof(PADDLES) / sizeof(PADDLES[0]); ++i)
    {
        const size_t n = strlen(PADDLES[i].set);
        const bool family = PADDLES[i].set[n - 1] == '*';
        if (family ? !strncasecmp(name, PADDLES[i].set, n - 1) : length == n && !strncasecmp(name, PADDLES[i].set, n))
        {
            *left = PADDLES[i].left;
            *right = PADDLES[i].right;
            return PADDLES[i].gears;
        }
    }
    return false;
}

void naomi_game_paddles(const char *path, int *left, int *right)
{
    paddles_of(path, left, right);
}

const signed char *naomi_game_buttons(const char *path)
{
    static signed char own[16];
    for (int b = 0; b < 16; ++b)
        own[b] = (signed char)b;
    int down, up;
    if (paddles_of(path, &down, &up))
    {
        /* the driving games' gears on L1 (down) and R1 (up), whatever button the cabinet's are; what L1 and R1 did goes to
         * the buttons the gears were on, so no control is lost */
        own[BTN_L1] = (signed char)down;
        own[down] = BTN_L1;
        own[BTN_R1] = (signed char)up;
        own[up] = BTN_R1;
        return own;
    }
    if (naomi_game_twinstick(path))
    {
        /* Virtual-On: each lever's trigger on its side's trigger, its turbo button on L1 or R1 (Cross, Circle, Square
         * and Triangle to Flycast). The four buttons are the right lever's directions, as the right stick is. */
        own[BTN_L2] = BTN_CROSS;
        own[BTN_L1] = BTN_CIRCLE;
        own[BTN_R2] = BTN_SQUARE;
        own[BTN_R1] = BTN_TRIANGLE;
        own[BTN_TRIANGLE] = BTN_R1;
        own[BTN_CROSS] = BTN_L1;
        own[BTN_SQUARE] = BTN_R2;
        own[BTN_CIRCLE] = BTN_L2;
        return own;
    }
    if (naomi_game_aimball(path))
    {
        /* OutTrigger's trigger, weapon change and jump on R2, R1 and L2 too, so all can be pressed with the thumbs on the
         * sticks */
        own[BTN_R2] = BTN_CROSS;
        own[BTN_R1] = BTN_CIRCLE;
        own[BTN_L2] = BTN_SQUARE;
        return own;
    }
    if (!naomi_game_gunstand(path))
        return NULL;
    /* Gun Survivor 2: its trigger (Circle to Flycast) on R2, and its button (Cross) on L2 too, so both can be pressed with
     * the thumbs on the sticks. Circle takes R2's, which the cabinet doesn't have. */
    own[BTN_R2] = BTN_CIRCLE;
    own[BTN_CIRCLE] = BTN_R2;
    own[BTN_L2] = BTN_CROSS;
    return own;
}

static int16_t stick_axis(float v)
{
    return (int16_t)(v < -1.0f ? -32767 : v > 1.0f ? 32767 : (int)(v * 32767.0f));
}

void naomi_gunstand_pad(PadState *p, int deadzone)
{
    const float dead = (float)deadzone / 100.0f;
    /* each stick rests on its own: the one that walks never turns the gun, nor the other way round */
    float x = p->lx / 32767.0f, y = p->ly / 32767.0f, turn = p->rx / 32767.0f;
    const float walk = sqrtf(x * x + y * y), k = walk > dead ? (walk - dead) / (1.0f - dead) / walk : 0.0f;
    x *= k;
    y *= k;
    turn = fabsf(turn) > dead ? copysignf((fabsf(turn) - dead) / (1.0f - dead), turn) : 0.0f;
    /* Flycast reads the gun's yaw and pitch (turned, slid forwards or back) from the left stick, and its roll (slid
     * sideways) from the right stick's X, and takes its dead zone off each pair */
    const float r = sqrtf(turn * turn + y * y), out = r > 0.0f ? (r * (1.0f - dead) + dead) / r : 0.0f;
    p->lx = stick_axis(turn * out);
    p->ly = stick_axis(y * out);
    p->rx = stick_axis(x != 0.0f ? copysignf(fabsf(x) * (1.0f - dead) + dead, x) : 0.0f);
    p->ry = 0;
    if (p->buttons & BIT(BTN_START))
        p->buttons |= BIT(BTN_CROSS);
}

void naomi_twinstick_pad(PadState *p)
{
    const int far = 16000; /* as the left stick on the D-pad (main.c): two directions at once on a diagonal */
    const uint32_t up = BIT(BTN_R1), down = BIT(BTN_L1), left = BIT(BTN_R2), right = BIT(BTN_L2);
    if (abs(p->rx) > far || abs(p->ry) > far)
    {
        /* the stick, not the buttons with it: a lever is never pushed two opposite ways */
        p->buttons &= ~(up | down | left | right);
        p->buttons |= (p->ry < -far ? up : 0) | (p->ry > far ? down : 0) | (p->rx < -far ? left : 0) |
                      (p->rx > far ? right : 0);
    }
    if ((p->buttons & (up | down)) == (up | down))
        p->buttons &= ~(up | down);
    if ((p->buttons & (left | right)) == (left | right))
        p->buttons &= ~(left | right);
}

/* The sets that can't be played on one cabinet here, and why (Details): Settings > Library > Hide non-working games
 * and non-games hides them with the non-games. By whole set name, or by a family's prefix (its clones too). */
static const char *not_playable(const char *set)
{
    static const struct
    {
        const char *name; /* a set, or with a trailing '*' a family */
        const char *why;
    } NOT_PLAYABLE[] = {
        {"f355twinp", "A preview version of F355 Challenge Twin that waits for other cabinets on its network at start, and goes no further. F355 Challenge Twin itself works."},
        {"f355p", "A prototype of F355 Challenge Deluxe that Flycast doesn't have in its game list. F355 Challenge Deluxe itself works."},
        {"sgdrvsim", "It needs its networked cabinets and their instructor's station."},
        {"mj1", "It plays against others over Sega's online network, which is gone, with a member card."},
        {"wccf*", "It needs its card reader and printer, and the satellite seats linked to its main unit."},
        {"shors*", "It runs on a main unit linked to satellite seats with touchscreens."},
        {"bingogal*", "It runs on a main unit linked to satellite seats."},
        {"galilfac", "It runs on a main unit linked to satellite seats."},
        {"dragntr*", "A medal game run by a main unit linked to satellite seats."},
        {"monomedal", "A medal game: its medal hopper isn't emulated for it."},
        {"hopper", "A test board for the medal hopper, not a game."},
        {"anpanman2*", "It runs a popcorn vending machine, whose control board isn't emulated: it stops at error 53."},
        {"derbyo*", "It runs on a main unit, which runs the races, linked to at least four players' seats."},
        {"drbyocw*", "It runs on a main unit, which runs the races, linked to at least four players' seats."},
        {"brickppl", "It is played by stacking real blocks on a tray in front of the screen, which isn't emulated."},
        {"huhimage", "It is the picture of a real air hockey table, which isn't emulated."},
        {"oinori", "A medal game: the expansion board it needs isn't emulated."},
        {"dinoki*", "It is played with collectible cards, and there is no way to scan one here: Insert Card gives a blank card."},
        {"mushi*", "It is played with collectible cards, and there is no way to scan one here: Insert Card gives a blank card."},
        {"loveber*", "It is played with collectible cards, and there is no way to scan one here: Insert Card gives a blank card."},
        {"btlracer", "It is played with collectible cards, and there is no way to scan one here: Insert Card gives a blank card."},
        {"inunoos", "It is played by walking on a treadmill, with a dog's lead in hand."},
    };
    for (size_t i = 0; i < sizeof(NOT_PLAYABLE) / sizeof(NOT_PLAYABLE[0]); ++i)
    {
        const char *name = NOT_PLAYABLE[i].name;
        const size_t n = strlen(name);
        if (name[n - 1] == '*' ? !strncasecmp(set, name, n - 1) : !strcasecmp(set, name))
            return NOT_PLAYABLE[i].why;
    }
    return NULL;
}

bool arcade_game_info(const char *path, ArcadeGame *out)
{
    if (!path || !out)
        return false;
    /* the set: the file's name without its folder and extension (ikaruga.zip, ikaruga.7z) */
    const char *slash = strrchr(path, '/');
    const char *name = slash ? slash + 1 : path;
    const char *dot = strrchr(name, '.');
    const size_t n = dot ? (size_t)(dot - name) : strlen(name);
    for (size_t i = 0; i < sizeof(GAMES) / sizeof(GAMES[0]); ++i)
        if (strlen(GAMES[i].name) == n && !strncasecmp(GAMES[i].name, name, n))
        {
            memset(out, 0, sizeof(*out));
            str_copy(out->title, sizeof(out->title), GAMES[i].title);
            str_copy(out->set, sizeof(out->set), GAMES[i].parent[0] ? GAMES[i].parent : GAMES[i].name);
            str_copy(out->version, sizeof(out->version), GAMES[i].version);
            str_copy(out->maker, sizeof(out->maker), GAMES[i].maker);
            out->year = GAMES[i].year;
            /* the English translation of The Typing of the Dead goes before the Japanese game it is made from */
            out->rank = !strcmp(GAMES[i].name, "totde") ? -1 : GAMES[i].parent[0] ? 1 : 0;
            str_copy(out->board, sizeof(out->board), GAMES[i].system);
            str_copy(out->media, sizeof(out->media), GAMES[i].media);
            out->non_game = GAMES[i].non_game != 0;
            int buttons = 0;
            const char *controls = controls_of(GAMES[i].name, &buttons);
            if (!controls && GAMES[i].parent[0])
                controls = controls_of(GAMES[i].parent, &buttons);
            if (controls)
            {
                str_copy(out->controls, sizeof(out->controls), controls);
                out->buttons = buttons;
            }
            /* the medal pushers Flycast gives their medal board (systemsp.cpp's MedalIOManager): the pusher's motors and
             * sensors faked, no medals of its own */
            static const char *const MEDAL[] = {"unomedal", "puyomedal", "ochaken", "westdrmg", "magicpop"};
            for (size_t m = 0; m < sizeof(MEDAL) / sizeof(MEDAL[0]); ++m)
                if (!strcasecmp(GAMES[i].name, MEDAL[m]) || !strcasecmp(GAMES[i].parent, MEDAL[m]))
                {
                    str_copy(out->controls, sizeof(out->controls), "Medal pusher");
                    out->buttons = 0;
                    str_copy(out->about, sizeof(out->about),
                             "A medal pusher: Cross, Circle and Square drop a medal into a slot, one at a time (several at "
                             "once can stop it with an error). The pusher's medals aren't simulated: wins show on the "
                             "game's counters.");
                }
            if (!strcmp(out->controls, "Keyboard"))
                str_copy(out->about, sizeof(out->about),
                         "A typing game: plug a USB keyboard into the PS5 to play it, for one player. The controller's "
                         "touchpad still inserts a coin.");
            if (!strcasecmp(GAMES[i].name, "vonot"))
            {
                str_copy(out->controls, sizeof(out->controls), "Twin sticks");
                out->buttons = 0;
                str_copy(out->about, sizeof(out->about),
                         "The cabinet has two levers: the left stick and the right stick. L2 and R2 are their triggers, L1 and "
                         "R1 their turbo buttons. For two players in split screen, turn on a second controller before "
                         "starting: one presses Start, then the other joins to fight them.");
            }
            if (!strcasecmp(GAMES[i].name, "otrigger"))
                str_copy(out->about, sizeof(out->about),
                         "The left stick walks and the right stick is the cabinet's trackball: it aims, and picks in the menus. "
                         "R2 or Cross fires, R1 or Circle changes weapon, L2 or Square jumps. Two players can fight each other in "
                         "split screen: turn on a second controller before starting the game.");
            if (!strcasecmp(GAMES[i].name, "spawn"))
                str_copy(out->about, sizeof(out->about),
                         "Two players can play in split screen, against each other or as a team: turn on a second controller before "
                         "starting the game.");
            if (!strcasecmp(GAMES[i].name, "spkrbtl"))
                str_copy(out->about, sizeof(out->about),
                         "Two players can fight in split screen, with two more fighters played by the game: turn on a second "
                         "controller before starting the game, and press Start together.");
            if (!strcasecmp(GAMES[i].name, "slasho"))
                str_copy(out->about, sizeof(out->about),
                         "Two players can play together in split screen: turn on a second controller before starting the game.");
            if (!strcmp(out->controls, "Gun controller"))
                str_copy(out->about, sizeof(out->about),
                         "The cabinet has one mounted gun: slid to walk, turned to look. The left stick walks and sidesteps, the "
                         "right stick turns, R2 fires, and L2 or Cross changes weapon and picks up items.");
            const char *why = not_playable(GAMES[i].name);
            if (why)
            {
                out->non_game = true; /* Settings > Library > Hide non-working games and non-games */
                str_copy(out->about, sizeof(out->about), why);
            }
            out->players = players_of_set(GAMES[i].parent[0] ? GAMES[i].parent : GAMES[i].name);
            return true;
        }
    return false;
}
/* libretro-thumbnails' pictures of each set (tools/make-naomi-art.py) */
static const char *const NAOMI_ART_REPOS[] = {"Sega_-_Naomi", "Sega_-_Naomi_2", "Atomiswave"};
static const struct
{
    const char *set;
    int repo;
    const char *title, *snap;
} ART[] = {
#include "naomi_art.inc"
};

bool arcade_art_url(const char *set, bool snap, char *url, size_t size)
{
    if (!set || !url || size < 200)
        return false;
    for (size_t i = 0; i < sizeof(ART) / sizeof(ART[0]); ++i)
    {
        if (strcasecmp(ART[i].set, set))
            continue;
        const char *file = snap ? ART[i].snap : ART[i].title;
        if (!file[0])
            return false;
        size_t w = (size_t)snprintf(url, size, "https://raw.githubusercontent.com/libretro-thumbnails/%s/master/%s/",
                                    NAOMI_ART_REPOS[ART[i].repo], snap ? "Named_Snaps" : "Named_Titles");
        for (const unsigned char *p = (const unsigned char *)file; *p && w + 4 < size; ++p)
        {
            if (isalnum(*p) || strchr("-._~", *p))
                url[w++] = (char)*p;
            else
                w += (size_t)snprintf(url + w, size - w, "%%%02X", *p);
        }
        url[w] = '\0';
        return true;
    }
    /* a set libretro-thumbnails doesn't have (medal, prize and card games, Club Kart for Cycraft, Dragon Treasure...):
     * ArcadeDB's pictures of MAME's sets, by the set's name */
    for (size_t i = 0; i < sizeof(GAMES) / sizeof(GAMES[0]); ++i)
        if (!strcasecmp(GAMES[i].name, set))
        {
            snprintf(url, size, ARCADE_ART_ADB "%s#%s", GAMES[i].name, snap ? "ingame" : "title");
            return true;
        }
    return false;
}

#endif
