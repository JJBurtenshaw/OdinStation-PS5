/*
 * OdinStation - a racing wheel as player 1's, in the games driven with one (wheel.c).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef STATION_WHEEL_H
#define STATION_WHEEL_H

#include "SwanStationPS5.h"

/* Once a frame, right after the controllers are read: the wheel's buttons join player 1's, its steering and pedals go to
 * the core, and the core's force feedback to the wheel. settings: the game's, NULL while none runs; playing: the game is
 * on screen (not its menu). */
void wheel_frame(PadState pads[SwanStationPS5_MAX_PADS], const Settings *settings, bool playing);
void wheel_shutdown(void);

#endif
