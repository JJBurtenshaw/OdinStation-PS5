/*
 * Gun Survivor 2's mounted gun (src/core/naomi_games.c): what each stick and button comes out as in the cabinet, once
 * Flycast has taken its dead zone off the sticks.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "SwanStationPS5.h"

#include "arcade.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(ok) ((ok) ? (void)0 : (void)(++failures, printf("test_gunstand.c:%d: %s\n", __LINE__, #ok)))
#define NEAR(a, b) (fabs((a) - (b)) < 0.01)

typedef struct
{
    double yaw, pitch, roll; /* -1..1: turned right, pulled back, slid right */
} Gun;

/* libretro.cpp's get_analog_stick */
static void flycast_stick(int16_t x, int16_t y, double *ox, double *oy)
{
    const double dead = NAOMI_DEADZONE * 0.01 * 0x8000, angle = atan2(y, x);
    double r = sqrt((double)x * x + (double)y * y);
    r = r > dead ? (r - dead) * (0x8000 / (0x8000 - dead)) : 0;
    *ox = fmax(-1, fmin(1, r * cos(angle) / 32767));
    *oy = fmax(-1, fmin(1, r * sin(angle) / 32767));
}

/* gunsur2_inputs (naomi_roms_input.h): yaw axis 0, pitch axis 1, roll axis 2 */
static Gun gun(double lx, double ly, double rx, double ry)
{
    PadState p;
    memset(&p, 0, sizeof(p));
    p.lx = (int16_t)(lx * 32767), p.ly = (int16_t)(ly * 32767);
    p.rx = (int16_t)(rx * 32767), p.ry = (int16_t)(ry * 32767);
    naomi_gunstand_pad(&p, NAOMI_DEADZONE);
    Gun g;
    double unused;
    flycast_stick(p.lx, p.ly, &g.yaw, &g.pitch);
    flycast_stick(p.rx, p.ry, &g.roll, &unused);
    return g;
}

int main(void)
{
    Gun g = gun(0, 0, 0, 0);
    CHECK(g.yaw == 0 && g.pitch == 0 && g.roll == 0);
    /* each way alone, all the way */
    g = gun(0, -1, 0, 0);
    CHECK(NEAR(g.pitch, -1) && NEAR(g.yaw, 0) && NEAR(g.roll, 0));
    g = gun(1, 0, 0, 0);
    CHECK(NEAR(g.roll, 1) && NEAR(g.yaw, 0) && NEAR(g.pitch, 0));
    g = gun(0, 0, -1, 0);
    CHECK(NEAR(g.yaw, -1) && NEAR(g.pitch, 0) && NEAR(g.roll, 0));
    /* walking and turning at once, both all the way */
    g = gun(0, -1, 1, 0);
    CHECK(NEAR(g.yaw, 1) && NEAR(g.pitch, -1));
    /* a stick at rest that isn't quite in the middle does nothing while the other is used */
    g = gun(0, -1, 0.1, 0.1);
    CHECK(NEAR(g.yaw, 0) && NEAR(g.pitch, -1));
    g = gun(0.08, 0.08, 1, 0);
    CHECK(NEAR(g.yaw, 1) && NEAR(g.pitch, 0) && NEAR(g.roll, 0));
    /* half way past the dead zone is half way, on each */
    const double half = (NAOMI_DEADZONE / 100.0 + 1) / 2;
    g = gun(0, half, half, 0);
    CHECK(NEAR(g.yaw, 0.5) && NEAR(g.pitch, 0.5));
    g = gun(-half, 0, 0, 0);
    CHECK(NEAR(g.roll, -0.5));

    /* the buttons */
    const signed char *map = naomi_game_buttons("/data/roms/gunsur2.zip");
    CHECK(map && map[BTN_R2] == BTN_CIRCLE && map[BTN_L2] == BTN_CROSS && map[BTN_CROSS] == BTN_CROSS);
    CHECK(map && map[BTN_START] == BTN_START && map[BTN_SELECT] == BTN_SELECT && map[BTN_UP] == BTN_UP);
    CHECK(naomi_game_buttons("gunsur2j.zip") != NULL);
    CHECK(!naomi_game_buttons("ikaruga.zip") && !naomi_game_buttons("hotd2.zip") && !naomi_game_buttons(NULL));
    PadState p;
    memset(&p, 0, sizeof(p));
    p.buttons = BIT(BTN_START);
    naomi_gunstand_pad(&p, NAOMI_DEADZONE);
    CHECK(p.buttons == (BIT(BTN_START) | BIT(BTN_CROSS)));

    ArcadeGame info;
    CHECK(arcade_game_info("gunsur2.zip", &info) && strstr(info.about, "picks up items."));
    if (!failures)
        printf("Gun Survivor 2's gun: ok\n");
    return failures != 0;
}
