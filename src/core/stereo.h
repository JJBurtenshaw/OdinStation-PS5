/*
 * RedStation - the Virtual Boy's two eyes (src/core/stereo.c).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Beetle VB always draws both eyes side by side, in white (src/core/host.c, apply_vb_options): each pixel's brightness,
 * nothing else. stereo_take splits that frame into a picture for each eye, and those two pictures are the game's frame
 * from then on. What reaches the screen is made from them, never from the core's frame:
 *   - on the TV, stereo_picture: one eye, red/cyan or red/blue anaglyph, both eyes for a 3D TV, or crossed for
 *     cross-eyed viewing, coloured red on black as the Virtual Boy's LEDs were (or another colour);
 *   - in a PS VR2 headset (stage 2: src/platform/vr), stereo_eye: each eye's own picture, for each eye's own screen.
 * Changing between them never touches the emulator: a headset put on or taken off, or the TV's view changed, only
 * changes which of these is drawn.
 */
#ifndef STATION_STEREO_H
#define STATION_STEREO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define STEREO_EYE_W 384 /* the Virtual Boy's screen, each eye's: square pixels */
#define STEREO_EYE_H 224

enum
{
    STEREO_LEFT = 0,
    STEREO_RIGHT = 1
};

/* Settings > Display > 3D view (Settings.vb_view): how both eyes are shown on the TV */
typedef enum
{
    STEREO_VIEW_2D = 0,          /* one eye (the left), as most people play on a TV */
    STEREO_VIEW_RED_CYAN = 1,    /* anaglyph for red/cyan glasses: left eye in red, right eye in cyan */
    STEREO_VIEW_RED_BLUE = 2,    /* anaglyph for red/blue glasses */
    STEREO_VIEW_3DTV = 3,        /* side by side, each eye squeezed into half the screen: a 3D TV's side-by-side mode */
    STEREO_VIEW_CROSSED = 4,     /* side by side, the right eye on the left: cross-eyed viewing */
    STEREO_VIEW_COUNT
} StereoView;

/* Settings > Display > Colour (Settings.vb_colour): the LEDs' colour for the views that aren't anaglyph */
#define STEREO_COLOUR_COUNT 5
extern const uint32_t STEREO_COLOURS[STEREO_COLOUR_COUNT]; /* 0xRRGGBB: red (the Virtual Boy's), white, green, amber, blue */

/* The core's frame: XRGB8888, both eyes side by side (768 x 224) as apply_vb_options asks; any other size is taken as
 * one picture for both eyes (scaled to the eye's size), so a frame can't be lost. Returns false when there's nothing
 * to take (no pixels). */
bool stereo_take(const void *pixels, unsigned width, unsigned height, size_t pitch);

/* How the TV shows the eyes; true when that changed (the picture is then made again by the next stereo_picture). */
bool stereo_set_view(int view, int colour);

/* The TV's picture from the eyes, as the view says (XRGB8888); NULL before the first frame. */
const uint32_t *stereo_picture(unsigned *width, unsigned *height, size_t *pitch);

/* The shape of that picture on the screen (width / height): the Virtual Boy's 12:7, 24:7 crossed, and the whole 16:9
 * screen for a 3D TV (its halves are the eyes, each shown at 12:7 once the TV stretches it) */
float stereo_aspect(void);

/* One eye's picture: STEREO_EYE_W x STEREO_EYE_H brightnesses (0 dark .. 255 brightest LED), for the headset. NULL
 * before the first frame. *serial counts the frames taken, so a new one can be told from the last. */
const uint8_t *stereo_eye(int eye, uint32_t *serial);

/* Both eyes' pictures copied into left and right (STEREO_EYE_W x STEREO_EYE_H each), from another thread (the
 * headset's), whole: never half of one frame and half of the next. Returns the frame's serial (0: no game's frame), and
 * copies only when it isn't `known` (the serial of the copy the caller already has). */
uint32_t stereo_copy_eyes(uint8_t *left, uint8_t *right, uint32_t known);

/* Forget the frames (a game unloaded). */
void stereo_reset(void);

#endif
