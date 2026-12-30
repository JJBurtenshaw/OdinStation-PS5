/*
 * A Logitech G29's motor, over USB (ps5_wheel_usb.c). Called from ps5_wheel_game.c's thread only.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef STATION_PS5_WHEEL_USB_H
#define STATION_PS5_WHEEL_USB_H

/* Finds the G29 among the console's USB devices and readies its output endpoint: 0, or -1 (the
 * reason logged) */
int wheel_usb_open(void);
void wheel_usb_close(void);

/* Each: 0 when the wheel took the command, else a USB error or -errno.
 * A constant force: -127 (to the right) to 127 (to the left), 0 stops it */
int wheel_usb_force(int level);
/* The game's spring: its stiffness, 0 (none) to 32767, the angle it pulls to, -32768 to 32767
 * across the wheel's whole 900 degrees, and the most it may pull, 0 to 255 */
int wheel_usb_spring(int stiffness, int center, int most);
/* The resistance to turning, 0 (none) to 32767, and the most of it, 0 to 255 */
int wheel_usb_damper(int strength, int most);
/* The wheel's own centring spring, 0 (off) to 100 % */
int wheel_usb_autocentre(unsigned percent);
/* The RPM lights: 0 to 5 lit from each side */
int wheel_usb_lights(unsigned count);

#endif
