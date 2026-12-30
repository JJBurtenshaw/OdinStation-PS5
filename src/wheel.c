/*
 * OdinStation - a racing wheel (platform/ps5_wheel.c) as player 1's, in the games the core says are driven with one
 * (cores/odin/odin_libretro.cpp, takes_wheel: never Star Wars Racer, which stays on the two sticks), and its D-pad and
 * buttons in the shelf, the settings and the menus.
 *
 * The steering and the pedals go straight to the core, not through the pad's 8-bit triggers, its dead zone or the
 * shortcuts made of L2 and R2 (L3 + R3 opens the game menu with a foot on the gas). The DualSense keeps working: its stick
 * pushed a quarter of the way steers in the wheel's place, and the further pressed of a pedal and its trigger counts.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "wheel.h"

#if defined(STATION_ODIN)

#include "platform/platform.h"

#include <stdlib.h>

int odin_retro_odinstation_takes_wheel(void);
void odin_retro_odinstation_wheel(int on, int steer, int gas, int brake, int paddle_left, int paddle_right);
int odin_retro_odinstation_wheel_feel(int *force, int *shake);

#define STICK_STEERS 8192    /* a quarter of the stick's way */
#define COIN_FRAMES 12       /* a coin: the button down for the first half, up for the second */

static bool told; /* the core has the wheel */

int wheel_force_turned(int force, int clicks)
{
    force += clicks;
    return force < 0 ? 0 : force > 20 ? 20 : force;
}

int wheel_frame(PadState pads[SwanStationPS5_MAX_PADS], const Settings *s, bool game, bool playing)
{
    static const int turns[] = {180, 270, 360, 540, 900};
    static int coins, coin_frames;
    const bool drives = game && s->wheel && odin_retro_odinstation_takes_wheel();
    const bool wanted = s->wheel && (drives || !playing);
    if (drives)
        plat_wheel_settings(turns[(unsigned)s->wheel_turn % 5], s->wheel_strength * 5, s->wheel_flip);
    plat_wheel_active(wanted, drives);

    PlatWheel w;
    const bool there = wanted && plat_wheel_read(&w);
    /* the dial counts while a game that takes the wheel is played: what it did in a menu is dropped here */
    int clicks = 0, presses = 0;
    plat_wheel_dial(&clicks, &presses);
    if (!there || !drives || !playing)
        clicks = presses = coins = coin_frames = 0;

    if (!there || !drives)
    {
        if (told)
            odin_retro_odinstation_wheel(0, 0, 0, 0, 0, 0);
        told = false;
        /* a menu: player 1's pad only while a button is down, so that a pad on another port still works it */
        if (there && w.buttons)
        {
            pads[0].connected = true;
            pads[0].buttons |= w.buttons;
        }
        return 0;
    }
    told = true;

    PadState *p = &pads[0];
    const bool stick = abs(p->lx) > STICK_STEERS;
    /* without a DualSense, the wheel is player 1's controller */
    p->connected = true;
    p->buttons |= w.buttons;
    odin_retro_odinstation_wheel(stick ? 2 : 1, w.steer, w.gas, w.brake, (w.buttons & BIT(BTN_L1)) != 0,
                                 (w.buttons & BIT(BTN_R1)) != 0);

    /* the dial pressed: a coin, as the touchpad's */
    coins += presses;
    if (!coin_frames && coins)
    {
        --coins;
        coin_frames = COIN_FRAMES;
    }
    if (coin_frames && coin_frames-- > COIN_FRAMES / 2)
        p->buttons |= BIT(BTN_SELECT);

    /* The motor: the game's, at rest in its menu and while the stick steers. Without one of its own (Radikal Bikers, Surf
     * Planet) the wheel's light spring; with one, no other spring, the game's force centring it */
    int force = 0, shake = 0;
    const bool motor = odin_retro_odinstation_wheel_feel(&force, &shake) != 0;
    if (playing && !stick)
        plat_wheel_feel(force, shake * s->vibration / 4, motor ? 0 : -1);
    else
        plat_wheel_feel(0, 0, -1);
    return clicks;
}

void wheel_shutdown(void)
{
    plat_wheel_release();
}

#endif
