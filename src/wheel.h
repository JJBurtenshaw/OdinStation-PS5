/*
 * OdinStation - a racing wheel as player 1's, in the games driven with one (wheel.c).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef STATION_WHEEL_H
#define STATION_WHEEL_H

#include "SwanStationPS5.h"

/* Once a frame, right after the controllers are read: the wheel's buttons join player 1's, its steering and pedals go to
 * the core, and the core's force feedback to the wheel. settings: the game's, or the app's while none runs; game: one runs;
 * playing: it is on screen (not its menu). The clicks of the wheel's dial since the last frame, clockwise positive. */
int wheel_frame(PadState pads[SwanStationPS5_MAX_PADS], const Settings *settings, bool game, bool playing);
/* Settings' wheel_strength (0..20, 5 % each) after that many clicks */
int wheel_force_turned(int force, int clicks);
void wheel_shutdown(void);

#endif
