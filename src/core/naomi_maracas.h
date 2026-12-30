/*
 * NaomiStation - Samba de Amigo's maracas, a DualSense held in each hand (src/core/naomi_maracas.c).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef NAOMI_MARACAS_H
#define NAOMI_MARACAS_H

#include "../SwanStationPS5.h"

enum
{
    MARACA_LOW = -1,
    MARACA_MIDDLE,
    MARACA_HIGH
};

typedef struct
{
    float tilt;      /* degrees above level, smoothed; the middle is 0 */
    float centre;    /* the tilt taken as the middle: 0, or where L3 was held */
    float held;      /* seconds L3 has been held */
    int height;      /* MARACA_* */
    float ahead;     /* the heading taken as straight ahead, radians */
    float across;    /* degrees it points towards the other hand's side, smoothed; below 0 its own */
    bool recentre;   /* straight ahead is taken again from the next frame */
    bool crossed;    /* on the other hand's side */
    bool started;
    float peak, low; /* the stroke's fastest and, once it has sounded, slowest since, in thresholds */
    bool falling;    /* the stroke has sounded: waiting for the next */
    float since;     /* seconds since the last shake */
    float strength;  /* the last shake's, 0..1 */
} Maraca;

/* One frame of a controller, the right hand's or the left's: its height and side, and true as a shake lands. */
bool naomi_maraca_update(Maraca *m, const PadState *p, const Settings *s, bool right_hand, float dt);
/* L3 held for a second (without R3, the menu's): how the controller is held now is the middle, and straight ahead.
 * True as it is set. */
bool naomi_maraca_centre(Maraca *m, bool held, float dt);
/* A player's two maracas as the pad Flycast reads: positions on the sticks, shakes on Cross (left) and Circle (right).
 * middle: where the stick is for a maraca held level (naomi_maraca_middle). deadzone: Flycast's for the sticks, %,
 * which it takes off again. */
void naomi_maracas_pad(PadState *out, const PadState *left, const PadState *right, const Maraca *l, const Maraca *r,
                       bool reverse, float middle, int deadzone);
/* The stick's middle for player 0 or 1 at the height picked in the game. ram: the running ver. 2000's main memory, of
 * size bytes; NULL for the other sets, whose one middle does for every height. */
float naomi_maraca_middle(const void *ram, size_t size, int player);

#endif
