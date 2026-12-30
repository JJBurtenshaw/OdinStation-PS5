/*
 * Virtual-On Oratorio Tangram's two levers and OutTrigger's trackball (src/core/naomi_games.c): which of the cabinet's controls each stick and
 * button of the controller works, by the buttons Flycast reads them from.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "SwanStationPS5.h"

#include "arcade.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(ok) ((ok) ? (void)0 : (void)(++failures, printf("test_twinstick.c:%d: %s\n", __LINE__, #ok)))

/* vonot_inputs (naomi_roms_input.h), by libretro.cpp's nao_joymap */
enum
{
    L_TRIGGER = 1 << BTN_CROSS,
    L_TURBO = 1 << BTN_CIRCLE,
    R_TRIGGER = 1 << BTN_SQUARE,
    R_TURBO = 1 << BTN_TRIANGLE,
    R_UP = 1 << BTN_R1,
    R_DOWN = 1 << BTN_L1,
    R_LEFT = 1 << BTN_R2,
    R_RIGHT = 1 << BTN_L2
};

/* the buttons through the game's own places (main.c), then the right stick */
static uint32_t cabinet(uint32_t pressed, int rx, int ry)
{
    const signed char *own = naomi_game_buttons("/roms/vonot.zip");
    PadState p;
    memset(&p, 0, sizeof(p));
    for (int b = 0; own && b < 16; ++b)
        if (pressed & (1u << b))
            p.buttons |= 1u << own[b];
    p.rx = (int16_t)rx, p.ry = (int16_t)ry;
    naomi_twinstick_pad(&p);
    return p.buttons;
}
#define PAD(b) (1u << BTN_##b)

int main(void)
{
    CHECK(naomi_game_twinstick("/roms/vonot.zip"));
    CHECK(!naomi_game_twinstick("/roms/slasho.zip"));
    CHECK(naomi_game_buttons("/roms/slasho.zip") == NULL);
    CHECK(cabinet(0, 0, 0) == 0);
    CHECK(cabinet(PAD(L2), 0, 0) == L_TRIGGER);
    CHECK(cabinet(PAD(R2), 0, 0) == R_TRIGGER);
    CHECK(cabinet(PAD(L1), 0, 0) == L_TURBO);
    CHECK(cabinet(PAD(R1), 0, 0) == R_TURBO);
    /* the right stick, its triggers held with it */
    CHECK(cabinet(0, 0, -32767) == R_UP);
    CHECK(cabinet(0, 0, 32767) == R_DOWN);
    CHECK(cabinet(0, -32767, 0) == R_LEFT);
    CHECK(cabinet(PAD(L2) | PAD(R1), 32767, 0) == (R_RIGHT | L_TRIGGER | R_TURBO));
    CHECK(cabinet(0, 23000, -23000) == (R_RIGHT | R_UP));
    CHECK(cabinet(0, 9000, -9000) == 0);
    /* the four buttons are the same lever, never pushed two opposite ways */
    CHECK(cabinet(PAD(TRIANGLE), 0, 0) == R_UP);
    CHECK(cabinet(PAD(CROSS), 0, 0) == R_DOWN);
    CHECK(cabinet(PAD(SQUARE), 0, 0) == R_LEFT);
    CHECK(cabinet(PAD(CIRCLE), 0, 0) == R_RIGHT);
    CHECK(cabinet(PAD(TRIANGLE) | PAD(CROSS), 0, 0) == 0);
    CHECK(cabinet(PAD(CIRCLE), -32767, 0) == R_LEFT);
    /* the left lever is the D-pad, as it comes */
    CHECK(cabinet(PAD(UP) | PAD(LEFT) | PAD(START), 0, 0) == (PAD(UP) | PAD(LEFT) | PAD(START)));

    /* OutTrigger: the trackball on the right stick, as far on both sides, a slow push adding up; its buttons on R1, R2, L2 */
    CHECK(naomi_game_aimball("/roms/otrigger.zip"));
    CHECK(!naomi_game_aimball("/roms/vonot.zip"));
    float rest = 0.0f;
    int rolled = 0;
    CHECK(naomi_aimball_roll(3000, &rest) == 0);
    for (int i = 0; i < 60; ++i)
        rolled += naomi_aimball_roll(32767, &rest);
    CHECK(rolled >= 239 && rolled <= 240);
    for (int i = 0; i < 60; ++i)
        rolled += naomi_aimball_roll(-32767, &rest);
    CHECK(rolled >= -1 && rolled <= 1);
    rolled = 0;
    for (int i = 0; i < 60; ++i)
        rolled += naomi_aimball_roll(10000, &rest);
    CHECK(rolled > 5 && rolled < 30);
    const signed char *own = naomi_game_buttons("/roms/otrigger.zip");
    CHECK(own && own[BTN_R2] == BTN_CROSS && own[BTN_R1] == BTN_CIRCLE && own[BTN_L2] == BTN_SQUARE && own[BTN_CROSS] == BTN_CROSS);
    printf(failures ? "test_twinstick: %d FAILED\n" : "test_twinstick: ok\n", failures);
    return failures != 0;
}
