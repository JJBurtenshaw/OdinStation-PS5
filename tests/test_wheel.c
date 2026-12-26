/*
 * OdinStation - the racing wheel as player 1's (src/wheel.c), with a made-up wheel and core.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "../src/platform/platform.h"
#include "../src/wheel.h"

#include <stdio.h>
#include <string.h>

static PlatWheel hardware;
static bool looked_for, takes = true, motor = true;
static int turn, percent, force_sent, shake_sent, spring_sent;
static bool flipped;
static struct
{
    int on, steer, gas, brake, left, right;
} core;

void plat_wheel_active(bool on) { looked_for = on; }
void plat_wheel_settings(int degrees, int force_percent, bool reversed) { turn = degrees, percent = force_percent, flipped = reversed; }
bool plat_wheel_read(PlatWheel *out) { *out = hardware; return hardware.connected && looked_for; }
void plat_wheel_feel(int force, int shake, int spring) { force_sent = force, shake_sent = shake, spring_sent = spring; }
void plat_wheel_release(void) { looked_for = false; }
int odin_retro_odinstation_takes_wheel(void) { return takes; }
void odin_retro_odinstation_wheel(int on, int steer, int gas, int brake, int left, int right)
{
    core.on = on, core.steer = steer, core.gas = gas, core.brake = brake, core.left = left, core.right = right;
}
int odin_retro_odinstation_wheel_feel(int *force, int *shake) { *force = 400, *shake = 200; return motor; }

static int failures;
#define CHECK(x) ((x) ? (void)0 : (void)(++failures, printf("FAIL line %d: %s\n", __LINE__, #x)))

int main(void)
{
    static Settings s;
    s.wheel = true, s.wheel_turn = 1, s.wheel_force = 3, s.vibration = 2;
    PadState pads[SwanStationPS5_MAX_PADS];
#define FRAME(game, playing) wheel_frame(pads, (game) ? &s : NULL, playing)
#define CLEAR() memset(pads, 0, sizeof(pads))

    /* no game, a game that takes no wheel (Star Wars Racer), the setting off: not looked for, player 1 untouched */
    hardware = (PlatWheel){.connected = true, .steer = 9000, .gas = 65535, .buttons = BIT(BTN_L1)};
    CLEAR();
    FRAME(false, false);
    CHECK(!looked_for && !pads[0].connected && !pads[0].buttons);
    takes = false;
    FRAME(true, true);
    CHECK(!looked_for && !pads[0].connected && !pads[0].buttons && !core.on);
    takes = true, s.wheel = false;
    FRAME(true, true);
    CHECK(!looked_for && !pads[0].buttons && !core.on);

    /* a wheel alone is player 1's controller; its pedals never look like L2 and R2 to the shortcuts */
    s.wheel = true;
    FRAME(true, true);
    CHECK(looked_for && turn == 270 && percent == 75 && !flipped);
    CHECK(pads[0].connected && pads[0].buttons == BIT(BTN_L1) && pads[0].r2 == 0);
    CHECK(core.on && core.steer == 9000 && core.gas == 65535 && core.brake == 0 && core.left && !core.right);
    CHECK(force_sent == 400 && shake_sent == 100 && spring_sent == 0);

    /* a game with no motor: the wheel's own spring; in the menu: at rest */
    motor = false;
    FRAME(true, true);
    CHECK(spring_sent == -1);
    motor = true;
    FRAME(true, false);
    CHECK(force_sent == 0 && shake_sent == 0 && spring_sent == -1);

    /* the stick takes over, and keeps it until the wheel moves again */
    hardware = (PlatWheel){.connected = true, .steer = 9000};
    CLEAR();
    pads[0].connected = true, pads[0].lx = -20000;
    FRAME(true, true);
    CHECK(!core.on && force_sent == 0 && spring_sent == -1);
    pads[0].lx = 0;
    FRAME(true, true);
    CHECK(!core.on);
    hardware.steer = 12000;
    FRAME(true, true);
    CHECK(core.on && core.steer == 12000);

    /* unplugged: the pad again */
    hardware.connected = false;
    FRAME(true, true);
    CHECK(!core.on && core.steer == 0);
    /* the game ends */
    FRAME(false, false);
    CHECK(!looked_for);
    printf("%s\n", failures ? "wheel tests failed" : "wheel tests passed");
    return failures != 0;
}
