/*
 * OdinStation - a racing wheel (platform/ps5_wheel.c) as player 1's, in the games the core says are driven with one
 * (cores/odin/odin_libretro.cpp, takes_wheel: never Star Wars Racer, which stays on the two sticks).
 *
 * The steering and the pedals go straight to the core, not through the pad's 8-bit triggers, its dead zone or the
 * shortcuts made of L2 and R2 (L3 + R3 opens the game menu with a foot on the gas). The DualSense keeps working: whichever
 * of the two was moved last drives.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "wheel.h"

#if defined(STATION_ODIN)

#include "platform/platform.h"

#include <stdlib.h>

int odin_retro_odinstation_takes_wheel(void);
void odin_retro_odinstation_wheel(int on, int steer, int gas, int brake, int paddle_left, int paddle_right);
int odin_retro_odinstation_wheel_feel(int *force, int *shake);

static bool seen;    /* connected at the last frame */
static bool driving; /* the wheel was moved last, not the pad */
static int rest;     /* where the wheel stood while the pad drove */

void wheel_frame(PadState pads[SwanStationPS5_MAX_PADS], const Settings *s, bool playing)
{
    static const int turns[] = {180, 270, 360, 540, 900};
    const bool wanted = s && s->wheel && odin_retro_odinstation_takes_wheel();
    if (wanted)
        plat_wheel_settings(turns[(unsigned)s->wheel_turn % 5], s->wheel_force * 25, s->wheel_flip);
    plat_wheel_active(wanted);

    PlatWheel w;
    if (!wanted || !plat_wheel_read(&w))
    {
        if (seen)
            odin_retro_odinstation_wheel(0, 0, 0, 0, 0, 0);
        seen = false;
        return;
    }
    if (!seen)
        driving = true; /* plugged in: it drives until the pad does */
    seen = true;

    PadState *p = &pads[0];
    if (abs(p->lx) > 12000 || p->l2 > 60 || p->r2 > 60)
    {
        driving = false;
        rest = w.steer;
    }
    else if (abs(w.steer - rest) > 1500 || w.gas > 6000 || w.brake > 6000)
        driving = true;
    /* without a DualSense, the wheel is player 1's controller */
    p->connected = true;
    p->buttons |= w.buttons;
    odin_retro_odinstation_wheel(driving, w.steer, w.gas, w.brake, (w.buttons & BIT(BTN_L1)) != 0,
                                 (w.buttons & BIT(BTN_R1)) != 0);

    /* The motor: the game's, at rest in its menu and while the pad drives. Without one of its own (Radikal Bikers, Surf
     * Planet) the wheel's light spring; with one, no other spring, the game's force centring it */
    int force = 0, shake = 0;
    const bool motor = odin_retro_odinstation_wheel_feel(&force, &shake) != 0;
    if (playing && driving)
        plat_wheel_feel(force, shake * s->vibration / 4, motor ? 0 : -1);
    else
        plat_wheel_feel(0, 0, -1);
}

void wheel_shutdown(void)
{
    plat_wheel_release();
}

#endif
