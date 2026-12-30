/*
 * NaomiStation: a cabinet's drive board (as Flycast emulates it, tools/flycast-ps5.patch) and the steering wheel
 * (src/platform/ps5_wheel_game.c).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "../SwanStationPS5.h"
#if defined(STATION_NAOMI) && defined(STATION_WHEEL)
#include "../arcade.h"
#include "../platform/platform.h"

#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>

#define OWN_SPRING 0.2f /* while the game asks for no spring and doesn't turn the wheel itself */

/* what the drive board last asked for: it says so once, and the wheel is told each frame */
static atomic_bool asked, own_spring;
static _Atomic float torque, spring_most, spring_rate, damper_most, damper_rate, shake, shake_hz;
static _Atomic uint64_t shake_until;

static float unit(float v)
{
    return v > 0.0f ? (v < 1.0f ? v : 1.0f) : 0.0f; /* (not a number: 0) */
}

void naomi_wheel_effect(int effect, float a, float b, unsigned ms)
{
    switch (effect)
    {
    case NAOMI_WHEEL_STOP:
        asked = false;
        own_spring = true;
        torque = shake = damper_most = damper_rate = 0.0f;
        spring_most = OWN_SPRING;
        spring_rate = 1.0f;
        return;
    case NAOMI_WHEEL_TORQUE:
        torque = a < 0.0f ? -unit(-a) : unit(a);
        if (own_spring && a != 0.0f)
            spring_most = 0.0f; /* the game turns the wheel itself: no spring of ours against it */
        break;
    case NAOMI_WHEEL_DAMPER:
        damper_most = unit(a);
        damper_rate = unit(b);
        break;
    case NAOMI_WHEEL_SPRING:
        own_spring = false;
        spring_most = unit(a);
        spring_rate = unit(b);
        break;
    case NAOMI_WHEEL_SHAKE:
        shake_hz = b;
        shake_until = plat_ticks_us() + ms * 1000ull;
        shake = unit(a);
        return;
    default: return;
    }
    asked = true;
}

void naomi_wheel_frame(void)
{
    const bool shaking = shake > 0.0f && plat_ticks_us() < shake_until;
    const float hz = shake_hz >= 1.0f ? shake_hz : 1.0f;
    plat_wheel_force_most((int)lroundf(spring_most * 255.0f), (int)lroundf(damper_most * 255.0f));
    /* (Flycast's torque is positive to the left, plat_wheel_force's to the right) */
    plat_wheel_force(asked || shaking, (int)(spring_rate * 32767.0f), 0, (int)(damper_rate * 32767.0f),
                     (int)(torque * -32767.0f), shaking ? (int)(shake * 32767.0f) : 0, (int)lroundf(1000.0f / hz));
}

int16_t naomi_wheel_stick(int steer, int deadzone)
{
    if (!steer)
        return 0;
    const int dead = deadzone * 0x8000 / 100 + 1, turned = abs(steer) > 0x7fff ? 0x7fff : abs(steer);
    const int x = dead + turned * (0x7fff - dead) / 0x7fff;
    return (int16_t)(steer < 0 ? -x : x);
}
#endif
