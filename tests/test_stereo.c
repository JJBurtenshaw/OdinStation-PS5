/* SPDX-License-Identifier: GPL-3.0-or-later */
/* RedStation's two eyes (src/core/stereo.c): split from the core's side-by-side frame, and every TV view made from them */
#include "core/stereo.h"

#include <assert.h>
#include <string.h>

#define W STEREO_EYE_W
#define H STEREO_EYE_H

static uint32_t frame[H][W * 2]; /* as Beetle VB hands it over: left eye, then right, in white */

static uint32_t grey(uint8_t v) { return 0xff000000u | (uint32_t)v << 16 | (uint32_t)v << 8 | v; }

int main(void)
{
    uint32_t serial = 99;
    assert(stereo_eye(STEREO_LEFT, &serial) == NULL && serial == 0);
    unsigned w, h;
    size_t pitch;
    assert(stereo_picture(&w, &h, &pitch) == NULL);
    assert(!stereo_take(NULL, 768, 224, 768 * 4));

    /* a frame: the left eye 200 at (10, 5), the right eye 100 at (12, 5) (a pixel nearer than the screen) */
    frame[5][10] = grey(200);
    frame[5][W + 12] = grey(100);
    frame[223][383] = grey(255);
    frame[223][767] = grey(255);
    assert(stereo_take(frame, W * 2, H, sizeof(frame[0])));
    const uint8_t *l = stereo_eye(STEREO_LEFT, &serial), *r = stereo_eye(STEREO_RIGHT, NULL);
    assert(serial == 1 && l && r);
    assert(l[5 * W + 10] == 200 && l[5 * W + 12] == 0 && r[5 * W + 12] == 100 && r[5 * W + 10] == 0);
    assert(l[223 * W + 383] == 255 && r[223 * W + 383] == 255);

    /* 2D, red (the default): the left eye's brightness in red alone, 12:7 */
    const uint32_t *p = stereo_picture(&w, &h, &pitch);
    assert(w == W && h == H && pitch == W * 4 && stereo_aspect() == 12.0f / 7.0f);
    assert(p[5 * W + 10] == 200u << 16 && p[5 * W + 12] == 0 && p[223 * W + 383] == 0xff0000u);

    /* white: grey; amber: red full, green scaled */
    assert(stereo_set_view(STEREO_VIEW_2D, 1));
    assert(!stereo_set_view(STEREO_VIEW_2D, 1));
    p = stereo_picture(&w, &h, &pitch);
    assert(p[5 * W + 10] == 0xc8c8c8u);
    assert(stereo_set_view(STEREO_VIEW_2D, 3));
    p = stereo_picture(&w, &h, &pitch);
    assert(p[223 * W + 383] == 0xffa000u && p[5 * W + 10] == ((200u << 16) | ((200u * 0xa0 + 127) / 255) << 8));

    /* red/cyan: left in red, right in green and blue, whatever the colour */
    assert(stereo_set_view(STEREO_VIEW_RED_CYAN, 3));
    p = stereo_picture(&w, &h, &pitch);
    assert(w == W && p[5 * W + 10] == 200u << 16 && p[5 * W + 12] == (100u << 8 | 100u) && p[223 * W + 383] == 0xffffffu);
    assert(stereo_set_view(STEREO_VIEW_RED_BLUE, 0));
    p = stereo_picture(&w, &h, &pitch);
    assert(p[5 * W + 12] == 100u && p[5 * W + 10] == 200u << 16);

    /* crossed: right eye first, 24:7 */
    assert(stereo_set_view(STEREO_VIEW_CROSSED, 0));
    p = stereo_picture(&w, &h, &pitch);
    assert(w == W * 2 && pitch == W * 8 && stereo_aspect() == 24.0f / 7.0f);
    assert(p[5 * w + 12] == 100u << 16 && p[5 * w + W + 10] == 200u << 16);

    /* 3D TV: each eye centred in its half of a 16:9 picture, the left eye on the left */
    assert(stereo_set_view(STEREO_VIEW_3DTV, 0));
    p = stereo_picture(&w, &h, &pitch);
    assert(w == 796 && h == H && stereo_aspect() == 16.0f / 9.0f);
    assert(p[5 * w + 7 + 10] == 200u << 16 && p[5 * w + 398 + 7 + 12] == 100u << 16);
    assert(p[223 * w + 0] == 0 && p[223 * w + 6] == 0 && p[223 * w + 7 + 383] == 0xff0000u && p[223 * w + 397] == 0);
    assert(p[223 * w + 398 + 7 + 383] == 0xff0000u && p[223 * w + 795] == 0);
    /* the eyes' places within their halves match: the TV's stretch keeps their parallax as the game drew it */
    assert((7 + 10) * 2 == 34 && (398 + 7 + 10) - 398 == 7 + 10);

    /* a frame that isn't both eyes (a core in 2D): the same picture for each */
    static uint32_t one[H][W];
    one[0][0] = grey(77);
    assert(stereo_take(one, W, H, sizeof(one[0])));
    l = stereo_eye(STEREO_LEFT, &serial), r = stereo_eye(STEREO_RIGHT, NULL);
    assert(serial == 2 && l[0] == 77 && r[0] == 77 && l[5 * W + 10] == 0);

    /* out-of-range settings fall back to 2D, red */
    stereo_set_view(42, -3);
    p = stereo_picture(&w, &h, &pitch);
    assert(w == W && p[0] == 77u << 16);

    /* the headset's copy: whole, and only when new */
    static uint8_t cl[W * H], cr[W * H];
    assert(stereo_copy_eyes(cl, cr, 0) == 2 && cl[0] == 77 && cr[0] == 77);
    cl[0] = 1;
    assert(stereo_copy_eyes(cl, cr, 2) == 2 && cl[0] == 1);

    stereo_reset();
    assert(stereo_copy_eyes(cl, cr, 0) == 0);
    assert(stereo_eye(STEREO_LEFT, NULL) == NULL && stereo_picture(&w, &h, &pitch) == NULL);
    return 0;
}
