/*
 * OdinStation - Logitech G29 force feedback over USB (odin_wheel_usb.c, after
 * thenayr's VIVR), as Supermodel-PS5 has it. Called from odin_wheel.c's motor
 * thread only.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Finds the G29 among the console's USB devices and readies its output
// endpoint: 0, or -1 (the reason logged)
int ps5_wheel_usb_open(void);
void ps5_wheel_usb_close(void);

// Each: 0 when the wheel took the command, else a USB error or -errno.
// A constant force, -127 to 127 (0 stops it)
int ps5_wheel_usb_force(int level);
// The centring spring, 0 (off) to 100 %
int ps5_wheel_usb_spring(unsigned pct);
// The RPM lights: 0 to 5 lit
int ps5_wheel_usb_leds(unsigned count);

#ifdef __cplusplus
}
#endif
