/*
 * SwanStationPS5 - a Logitech G29 racing wheel in the Station's menus
 * (ps5_wheel.c). SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef PS5_WHEEL_H
#define PS5_WHEEL_H

#include <stdbool.h>
#include <stdint.h>

/* The wheel's D-pad and buttons as the Station's pad bits (BIT(BTN_CROSS)
 * and the rest), 0 without a wheel. Called once a frame while a menu, the
 * shelf or the settings are on screen: the first call starts the wheel's
 * thread, which reads it while the calls keep coming and lets it go half a
 * second after they stop (a game, or the host's own game in an embedded
 * build). */
uint32_t ps5_wheel_menu_buttons(void);

/* Lets go of the wheel now (the embedded Station handing the screen back to
 * its host, whose own reader takes the wheel). */
void ps5_wheel_release(void);

#endif
