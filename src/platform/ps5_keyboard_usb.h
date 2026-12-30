/*
 * A USB keyboard read over USB itself (ps5_keyboard_usb.c), for ps5_keyboard.c.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef PS5_KEYBOARD_USB_H
#define PS5_KEYBOARD_USB_H

#include <stdbool.h>
#include <stdint.h>

/* The thread that finds a keyboard and reads it, started and stopped */
bool keyboard_usb_start(void);
void keyboard_usb_stop(void);
/* The keys down now, or pressed since the last call, by USB HID usage; false with no keyboard found */
bool keyboard_usb_read(uint8_t held[256]);

#endif
