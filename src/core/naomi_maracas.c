/*
 * NaomiStation - Samba de Amigo's maracas, a DualSense held in each hand.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The controller lies in the palm by its back, sticks and buttons down. It can't tell where it is in the room, so a
 * maraca's height is how far its front edge (the light bar's) points above or below level, whichever way up it is. A
 * shake is a stroke of the wrist: the gyro speeds up past a threshold and slows again, which is when a maraca's
 * beads land.
 *
 * The cabinet reads a position and a shake switch for each maraca. Some notes want both maracas on one side: a hand
 * is on its own side until its controller points across, past an angle from straight ahead. Gravity steadies the
 * height but nothing steadies the heading, so straight ahead follows where the controller usually points, slowly.
 */
#include "naomi_maracas.h"

#include <math.h>
#include <string.h>

#define DEGREES 57.29578f
#define SMOOTHING 0.08f   /* seconds: a shake's wobble is evened out, a move still follows */
#define HYSTERESIS 6.0f   /* degrees back past a height's edge before it is left */
#define SHAKE_HOLD 0.05f  /* seconds the shake switch stays closed */
#define SHAKE_APART 0.08f /* the least between two shakes */
#define CENTRE_HOLD 1.0f
#define SIDE_HYSTERESIS 8.0f /* degrees back before the other side is left */
#define AHEAD_OWN 8.0f       /* seconds straight ahead takes to follow, on the hand's own side */
#define AHEAD_CROSSED 40.0f  /* and across: a long reach barely moves it, but a wrong start still mends */

/* The front edge's direction, (0, 0, -1) turned by the controller's orientation: x right, y up, z towards the player */
static void front_of(const float q[4], float f[3])
{
    f[0] = -2.0f * (q[0] * q[2] + q[3] * q[1]);
    f[1] = -2.0f * (q[1] * q[2] - q[3] * q[0]);
    f[2] = -(1.0f - 2.0f * (q[0] * q[0] + q[1] * q[1]));
}

static float arcsine(float v)
{
    return asinf(v < -1.0f ? -1.0f : v > 1.0f ? 1.0f : v) * DEGREES;
}

/* The side: how far the front edge leans to the right of straight ahead, which also holds with the controller nearly
 * upright, where a heading alone would swing about */
static void update_side(Maraca *m, const float f[3], const Settings *s, bool right_hand, float dt)
{
    const float lean = arcsine(f[0] * cosf(m->ahead) + f[2] * sinf(m->ahead));
    m->across += ((right_hand ? -lean : lean) - m->across) * (1.0f - expf(-dt / SMOOTHING));
    m->crossed = s->maraca_cross && m->across > (float)s->maraca_side - (m->crossed ? SIDE_HYSTERESIS : 0.0f);
    if (f[0] * f[0] + f[2] * f[2] < 0.25f)
        return; /* too upright for a heading */
    const float off = remainderf(atan2f(f[0], -f[2]) - m->ahead, 6.2831853f);
    m->ahead += off * (1.0f - expf(-dt / (m->crossed ? AHEAD_CROSSED : AHEAD_OWN)));
}

static int height_of(int now, float tilt, float high, float low)
{
    if (tilt > high - (now == MARACA_HIGH ? HYSTERESIS : 0.0f))
        return MARACA_HIGH;
    if (tilt < low + (now == MARACA_LOW ? HYSTERESIS : 0.0f))
        return MARACA_LOW;
    return MARACA_MIDDLE;
}

bool naomi_maraca_update(Maraca *m, const PadState *p, const Settings *s, bool right_hand, float dt)
{
    float front[3];
    front_of(p->quat, front);
    const float tilt = arcsine(front[1]) - m->centre;
    if (!m->started)
    {
        const float centre = m->centre;
        memset(m, 0, sizeof(*m));
        m->centre = centre;
        m->tilt = tilt;
        m->since = 1.0f;
        m->ahead = atan2f(front[0], -front[2]);
        m->started = true;
    }
    m->tilt += (tilt - m->tilt) * (1.0f - expf(-dt / SMOOTHING));
    m->height = height_of(m->height, m->tilt, (float)s->maraca_high, (float)-s->maraca_low);
    if (m->recentre)
    {
        m->ahead = atan2f(front[0], -front[2]);
        m->across = 0.0f;
        m->recentre = false;
    }
    update_side(m, front, s, right_hand, dt);

    m->since += dt;
    const float threshold = 11.0f - (float)s->maraca_shake; /* rad/s: 10 (hard) to 1 (light) */
    const float *g = p->gyro;
    const float speed = sqrtf(g[0] * g[0] + g[1] * g[1] + g[2] * g[2]) / threshold;
    if (m->falling)
    {
        if (speed < m->low)
            m->low = speed;
        if (speed < 1.0f || speed < m->low * 1.5f)
            return false;
        m->falling = false;
        m->peak = 0.0f;
    }
    if (speed > m->peak)
        m->peak = speed;
    if (m->peak < 1.0f)
    {
        m->peak = speed; /* (a slow move: nothing builds up) */
        return false;
    }
    if (speed > m->peak * 0.6f || m->since < SHAKE_APART)
        return false;
    m->strength = m->peak > 2.5f ? 1.0f : m->peak / 2.5f;
    m->falling = true;
    m->low = speed;
    m->since = 0.0f;
    return true;
}

bool naomi_maraca_centre(Maraca *m, bool held, float dt)
{
    const float before = m->held;
    m->held = held ? before + dt : 0.0f;
    if (!m->started || before >= CENTRE_HOLD || m->held < CENTRE_HOLD)
        return false;
    m->centre += m->tilt;
    m->tilt = 0.0f;
    m->height = MARACA_MIDDLE;
    m->recentre = true;
    return true;
}

/* a point of the stick's square, moved out by the dead zone Flycast takes off again */
static void stick(int16_t *x, int16_t *y, float fx, float fy, int deadzone)
{
    const float r = sqrtf(fx * fx + fy * fy), d = (float)deadzone / 100.0f;
    const float k = r > 0.0f ? (r * (1.0f - d) + d) / r : 0.0f;
    *x = (int16_t)(fx * k * 32767.0f);
    *y = (int16_t)(fy * k * 32767.0f);
}

float naomi_maraca_middle(const void *ram, size_t size, int player)
{
    /* the middle is a little below the stick's: the game's Height Select moves its edges, and there it is the middle for
     * all three heights (0.06 to 0.16 in Samba de Amigo Rev B) */
    const float any = 0.11f;
    /* ver. 2000 has five, too far apart for one middle. Measured in its songs and, coming from high and from low, in
     * Music Select, which holds on to a row: 190 cm to -0.16, 170 -0.08 to 0, 150 (its choice until one is made) 0.08 to
     * 0.16, 130 0.24 to 0.28, 110 0.28 to 0.36 */
    static const float MIDDLE[5] = {-0.20f, -0.04f, 0.12f, 0.26f, 0.32f};
    /* where it keeps each player's, 0 the tallest */
    static const size_t HEIGHT[2] = {0x252884, 0x25289c};
    uint32_t height;
    if (!ram || player < 0 || player > 1 || size < HEIGHT[player] + sizeof(height))
        return any;
    memcpy(&height, (const uint8_t *)ram + HEIGHT[player], sizeof(height));
    return height < 5 ? MIDDLE[height] : any;
}

void naomi_maracas_pad(PadState *out, const PadState *left, const PadState *right, const Maraca *l, const Maraca *r,
                       bool reverse, float middle, int deadzone)
{
    /* in the grip the fingers rest on the face: only the coin, Start and Test and Service (Enable Test Menu, put on L3
     * and R3 by src/main.c) go to the game, from either hand */
    const uint32_t kept = BIT(BTN_SELECT) | BIT(BTN_START) | BIT(BTN_L3) | BIT(BTN_R3);
    PadState pad;
    memset(&pad, 0, sizeof(pad));
    pad.connected = true;
    pad.buttons = (left->buttons | right->buttons) & kept;
    /* the cabinet names its maracas from its own side: its R, button 1 and the first two axes, is the player's left */
    if (l->since < SHAKE_HOLD)
        pad.buttons |= BIT(BTN_CROSS);
    if (r->since < SHAKE_HOLD)
        pad.buttons |= BIT(BTN_CIRCLE);
    /* a stick pushed up is a maraca held high; short of the ends, which the cabinet's sensors never gave */
    const float up = reverse ? 0.8f : -0.8f;
    const float ly = l->height ? up * (float)l->height : middle, ry = r->height ? up * (float)r->height : middle;
    /* across is further than its own side: Flycast leans each maraca towards its own (jvs_837_13844_samba) */
    stick(&pad.lx, &pad.ly, l->crossed ? 0.9f : -0.4f, ly, deadzone);
    stick(&pad.rx, &pad.ry, r->crossed ? -0.9f : 0.4f, ry, deadzone);
    *out = pad;
}
