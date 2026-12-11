/*
 * RedStation - the Virtual Boy's two eyes: split from the core's frame, and shown as the TV's view says
 * (src/core/stereo.h).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "stereo.h"

#include <pthread.h>
#include <string.h>

/* the eyes are written by the emulation (stereo_take) and read by the headset's thread (stereo_copy_eyes) */
static pthread_mutex_t eyes_lock = PTHREAD_MUTEX_INITIALIZER;

const uint32_t STEREO_COLOURS[STEREO_COLOUR_COUNT] = {0xff0000, 0xffffff, 0x30ff50, 0xffa000, 0x3070ff};

static uint8_t eyes[2][STEREO_EYE_W * STEREO_EYE_H];
static uint32_t eye_serial;
static bool have_eyes;

/* 3D TV: the screen's halves are each eye's, each stretched by the TV to the full width. A half of a 16:9 screen
 * stretched to 16:9 shows an eye at 12:7 when the eye takes 384 of 398 of its columns (12/7 / 2 = 6/7 of the half's
 * 8/9): 7 black columns either side. */
#define TV3D_HALF 398
#define TV3D_PAD ((TV3D_HALF - STEREO_EYE_W) / 2)

static uint32_t picture[TV3D_HALF * 2 * STEREO_EYE_H];
static unsigned picture_w, picture_h;
static bool picture_stale = true;

static int view = STEREO_VIEW_2D;
static uint32_t colour = 0xff0000;

/* a pixel's brightness: the core draws in white, so its channels are equal (the brightest, should one not be) */
static inline uint8_t brightness(uint32_t c)
{
    uint8_t r = (uint8_t)(c >> 16), g = (uint8_t)(c >> 8), b = (uint8_t)c;
    uint8_t m = r > g ? r : g;
    return m > b ? m : b;
}

bool stereo_take(const void *pixels, unsigned width, unsigned height, size_t pitch)
{
    if (!pixels || !width || !height)
        return false;
    const uint8_t *base = (const uint8_t *)pixels;
    pthread_mutex_lock(&eyes_lock);
    if (width == STEREO_EYE_W * 2 && height == STEREO_EYE_H)
    {
        for (unsigned y = 0; y < STEREO_EYE_H; ++y)
        {
            const uint32_t *row = (const uint32_t *)(base + y * pitch);
            uint8_t *l = &eyes[STEREO_LEFT][y * STEREO_EYE_W], *r = &eyes[STEREO_RIGHT][y * STEREO_EYE_W];
            for (unsigned x = 0; x < STEREO_EYE_W; ++x)
            {
                l[x] = brightness(row[x]);
                r[x] = brightness(row[STEREO_EYE_W + x]);
            }
        }
    }
    else
    {
        /* not both eyes: the one picture for both, scaled to an eye's size */
        for (unsigned y = 0; y < STEREO_EYE_H; ++y)
        {
            const uint32_t *row = (const uint32_t *)(base + (size_t)(y * height / STEREO_EYE_H) * pitch);
            uint8_t *l = &eyes[STEREO_LEFT][y * STEREO_EYE_W];
            for (unsigned x = 0; x < STEREO_EYE_W; ++x)
                l[x] = brightness(row[x * width / STEREO_EYE_W]);
        }
        memcpy(eyes[STEREO_RIGHT], eyes[STEREO_LEFT], sizeof(eyes[0]));
    }
    have_eyes = true;
    ++eye_serial;
    pthread_mutex_unlock(&eyes_lock);
    picture_stale = true;
    return true;
}

bool stereo_set_view(int new_view, int new_colour)
{
    if (new_view < 0 || new_view >= STEREO_VIEW_COUNT)
        new_view = STEREO_VIEW_2D;
    if (new_colour < 0 || new_colour >= STEREO_COLOUR_COUNT)
        new_colour = 0;
    const uint32_t c = STEREO_COLOURS[new_colour];
    if (new_view == view && c == colour)
        return false;
    view = new_view;
    colour = c;
    picture_stale = true;
    return true;
}

/* 0..255 brightness times 0..255 channel, rounded, /255 */
static inline uint32_t scale(uint32_t level, uint32_t channel)
{
    const uint32_t v = level * channel + 128;
    return (v + (v >> 8)) >> 8;
}

static inline uint32_t tint(uint8_t level)
{
    return scale(level, (colour >> 16) & 0xff) << 16 | scale(level, (colour >> 8) & 0xff) << 8 |
           scale(level, colour & 0xff);
}

static void make_picture(void)
{
    const uint8_t *l = eyes[STEREO_LEFT], *r = eyes[STEREO_RIGHT];
    const size_t n = (size_t)STEREO_EYE_W * STEREO_EYE_H;
    switch (view)
    {
    case STEREO_VIEW_RED_CYAN:
    case STEREO_VIEW_RED_BLUE:
    {
        /* the left eye through the red filter, the right through the cyan (or blue) one: each eye's brightness alone */
        const bool cyan = view == STEREO_VIEW_RED_CYAN;
        for (size_t i = 0; i < n; ++i)
            picture[i] = (uint32_t)l[i] << 16 | (cyan ? (uint32_t)r[i] << 8 : 0) | r[i];
        picture_w = STEREO_EYE_W, picture_h = STEREO_EYE_H;
        break;
    }
    case STEREO_VIEW_3DTV:
    case STEREO_VIEW_CROSSED:
    {
        /* crossed: the right eye's picture on the left, side by side as they are; 3D TV: each eye centred in its half */
        const bool tv = view == STEREO_VIEW_3DTV;
        const uint8_t *first = tv ? l : r, *second = tv ? r : l;
        const unsigned half = tv ? TV3D_HALF : STEREO_EYE_W, pad = tv ? TV3D_PAD : 0;
        if (tv)
            memset(picture, 0, sizeof(uint32_t) * half * 2 * STEREO_EYE_H);
        for (unsigned y = 0; y < STEREO_EYE_H; ++y)
        {
            uint32_t *o = &picture[y * half * 2];
            const uint8_t *a = &first[y * STEREO_EYE_W], *b = &second[y * STEREO_EYE_W];
            for (unsigned x = 0; x < STEREO_EYE_W; ++x)
            {
                o[pad + x] = tint(a[x]);
                o[half + pad + x] = tint(b[x]);
            }
        }
        picture_w = half * 2, picture_h = STEREO_EYE_H;
        break;
    }
    default:
        for (size_t i = 0; i < n; ++i)
            picture[i] = tint(l[i]);
        picture_w = STEREO_EYE_W, picture_h = STEREO_EYE_H;
        break;
    }
    picture_stale = false;
}

const uint32_t *stereo_picture(unsigned *width, unsigned *height, size_t *pitch)
{
    if (!have_eyes)
        return NULL;
    if (picture_stale)
        make_picture();
    *width = picture_w;
    *height = picture_h;
    *pitch = (size_t)picture_w * 4;
    return picture;
}

float stereo_aspect(void)
{
    /* 3D TV: the whole screen, each half an eye's (the TV stretches each to the screen's width); crossed: the two side by
     * side at their own shape */
    if (view == STEREO_VIEW_3DTV)
        return 16.0f / 9.0f;
    return view == STEREO_VIEW_CROSSED ? 24.0f / 7.0f : 12.0f / 7.0f;
}

const uint8_t *stereo_eye(int eye, uint32_t *serial)
{
    if (serial)
        *serial = eye_serial;
    return have_eyes ? eyes[eye == STEREO_RIGHT ? STEREO_RIGHT : STEREO_LEFT] : NULL;
}

uint32_t stereo_copy_eyes(uint8_t *left, uint8_t *right, uint32_t known)
{
    pthread_mutex_lock(&eyes_lock);
    const uint32_t serial = have_eyes ? eye_serial : 0;
    if (serial && serial != known)
    {
        memcpy(left, eyes[STEREO_LEFT], sizeof(eyes[0]));
        memcpy(right, eyes[STEREO_RIGHT], sizeof(eyes[0]));
    }
    pthread_mutex_unlock(&eyes_lock);
    return serial;
}

void stereo_reset(void)
{
    pthread_mutex_lock(&eyes_lock);
    have_eyes = false;
    pthread_mutex_unlock(&eyes_lock);
    picture_stale = true;
}
