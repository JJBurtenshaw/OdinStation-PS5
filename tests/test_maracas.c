/*
 * Samba de Amigo's maracas (src/core/naomi_maracas.c): a made-up controller's tilt and gyro come out as heights and
 * shakes, and as what Flycast's cabinet reads once it has taken its dead zone off the sticks. Also the rattle
 * (src/platform/ps5_pad_speaker.c).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "core/naomi_maracas.h"

#include "arcade.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define PI 3.14159265f
#define DT (1.0f / 60.0f)

bool pad_rattle_samples(int16_t *out, int count, int *age, float strength, uint32_t *seed, float state[2]);

static int failures;
#define CHECK(ok) ((ok) ? (void)0 : (void)(++failures, printf("test_maracas.c:%d: %s\n", __LINE__, #ok)))

static const Settings S = {.maracas = true, .maraca_high = 25, .maraca_low = 25, .maraca_shake = 5,
                           .maraca_cross = true, .maraca_side = 30};

/* a controller pointing `pitch` degrees up, turned `yaw` in the room, face down */
static PadState held(float pitch, float yaw)
{
    PadState p;
    memset(&p, 0, sizeof(p));
    p.connected = p.motion = true;
    const float a = pitch * PI / 360.0f, y = yaw * PI / 360.0f;
    /* yaw about y, then pitch about x, then half a turn about z */
    const float x1 = cosf(y) * sinf(a), y1 = sinf(y) * cosf(a), z1 = -sinf(y) * sinf(a), w1 = cosf(y) * cosf(a);
    p.quat[0] = y1, p.quat[1] = -x1, p.quat[2] = w1, p.quat[3] = -z1;
    return p;
}

static int shakes_in(Maraca *m, float pitch, float swing, float hz, float seconds)
{
    int shakes = 0;
    for (float t = 0; t < seconds; t += DT)
    {
        PadState p = held(pitch + swing * sinf(2 * PI * hz * t), 40.0f);
        p.gyro[0] = swing * PI / 180.0f * 2 * PI * hz * cosf(2 * PI * hz * t);
        shakes += naomi_maraca_update(m, &p, &S, false, DT);
    }
    return shakes;
}

/* What the game reads of a stick: libretro.cpp's get_analog_stick, then maple_jvs.cpp's jvs_837_13844_samba */
static void cabinet(int16_t x, int16_t y, int out[2], int axis)
{
    const double dead = NAOMI_DEADZONE * 0.01 * 0x8000, angle = atan2(y, x);
    double r = sqrt((double)x * x + (double)y * y);
    r = r > dead ? (r - dead) * (0x8000 / (0x8000 - dead)) : 0;
    int v[2] = {(int)round(r * cos(angle)) + 0x8000, (int)round(r * sin(angle)) + 0x8000};
    for (int i = 0; i < 2; ++i)
        v[i] = (v[i] & ~0xff) > 0xf000 ? 0xf000 : v[i] & ~0xff;
    v[0] += axis ? 0x2000 : -0x2000;
    out[0] = v[0] < 0 ? 0 : v[0] > 0xf000 ? 0xf000 : v[0];
    out[1] = v[1];
}

int main(void)
{
    CHECK(naomi_game_maracas("/games/samba.zip") && naomi_game_maracas("samba2k.zip"));
    CHECK(naomi_game_maracas_2000("samba2k.zip") && !naomi_game_maracas_2000("samba.zip"));
    {
        /* ver. 2000's height for each player, 0 the tallest: the level stick is lower the shorter they are */
        static uint8_t ram[0x2528a0];
        float last = -1;
        for (uint32_t h = 0; h < 5; ++h)
        {
            memcpy(ram + 0x252884, &h, 4);
            const float middle = naomi_maraca_middle(ram, sizeof(ram), 0);
            CHECK(middle > last && middle < 0.5f);
            last = middle;
        }
        CHECK(naomi_maraca_middle(ram, sizeof(ram), 1) < 0 && naomi_maraca_middle(ram, sizeof(ram), 0) > 0.3f);
        const uint32_t other = 0x8c010000; /* not a height: the middle the other sets have */
        memcpy(ram + 0x25289c, &other, 4);
        CHECK(naomi_maraca_middle(ram, sizeof(ram), 1) == naomi_maraca_middle(NULL, 0, 0));
        CHECK(naomi_maraca_middle(ram, 0x1000, 0) == naomi_maraca_middle(NULL, 0, 0));
    }
    CHECK(naomi_game_maracas("sambaa.zip") && naomi_game_maracas("sambap.zip"));
    CHECK(!naomi_game_maracas("ikaruga.zip"));

    /* heights, whichever way it faces, without a shake */
    for (int yaw = -180; yaw < 180; yaw += 45)
    {
        static const int pitches[] = {60, 0, -60};
        for (int i = 0; i < 3; ++i)
        {
            Maraca m = {0};
            PadState p = held((float)pitches[i], (float)yaw);
            for (int k = 0; k < 60; ++k)
                CHECK(!naomi_maraca_update(&m, &p, &S, false, DT));
            CHECK(m.height == MARACA_HIGH - i && fabsf(m.tilt - (float)pitches[i]) < 1.0f);
        }
    }
    /* past the edge and a little back: still high; a long way back: the middle */
    Maraca m = {0};
    shakes_in(&m, 27, 0, 1, 1);
    CHECK(m.height == MARACA_HIGH);
    shakes_in(&m, 22, 0, 1, 1);
    CHECK(m.height == MARACA_HIGH);
    shakes_in(&m, 15, 0, 1, 1);
    CHECK(m.height == MARACA_MIDDLE);
    /* L3 for a second there: that is the middle now, once */
    int set = 0;
    for (int k = 0; k < 120; ++k)
        set += naomi_maraca_centre(&m, true, DT);
    CHECK(set == 1);
    shakes_in(&m, 35, 0, 1, 1);
    CHECK(m.height == MARACA_MIDDLE);
    shakes_in(&m, 45, 0, 1, 1);
    CHECK(m.height == MARACA_HIGH);

    /* four shakes a second for two seconds: a stroke each way */
    memset(&m, 0, sizeof(m));
    int n = shakes_in(&m, 50, 25, 4, 2);
    CHECK(n >= 14 && n <= 17);
    CHECK(m.height == MARACA_HIGH);
    /* a slow sway isn't a shake */
    memset(&m, 0, sizeof(m));
    CHECK(shakes_in(&m, 0, 30, 1, 3) == 0);

    /* the sides: `turn` degrees to the right, from ahead at 20, held this long */
#define HOLD(turn, pitch, seconds, right)                                                                              \
    for (int k = 0; k < (int)((seconds) * 60); ++k)                                                                    \
        p = held(pitch, 20.0f - (turn)), naomi_maraca_update(&m, &p, &S, right, DT)
    for (int right = 0; right < 2; ++right)
    {
        const float in = right ? -1.0f : 1.0f;
        PadState p;
        memset(&m, 0, sizeof(m));
        HOLD(0, 0, 1, right);
        CHECK(!m.crossed);
        HOLD(in * 60, 0, 0.5f, right);
        CHECK(m.crossed);
        HOLD(in * 60, 0, 5, right); /* a long reach is still one */
        CHECK(m.crossed);
        HOLD(0, 0, 1, right);
        CHECK(!m.crossed);
        HOLD(in * -60, 0, 1, right); /* out past its own side */
        CHECK(!m.crossed);
        HOLD(0, 0, 20, right);
        HOLD(0, 85, 0.5f, right); /* nearly upright, the heading anywhere */
        HOLD(in * 90, 85, 0.5f, right);
        CHECK(!m.crossed && m.height == MARACA_HIGH);
        HOLD(in * 80, 45, 0.5f, right); /* high and across */
        CHECK(m.crossed && m.height == MARACA_HIGH);
        /* the heading drifting 90 degrees in five minutes is followed */
        memset(&m, 0, sizeof(m));
        for (int k = 0; k < 300 * 60; ++k)
        {
            p = held(0, in * -90.0f * (float)k / 18000.0f);
            naomi_maraca_update(&m, &p, &S, right, DT);
            CHECK(!m.crossed);
        }
    }

    /* what the cabinet reads: up is towards 0, each hand on its own side, the shakes on their own switches */
    PadState pads[2], out;
    memset(pads, 0, sizeof(pads));
    pads[0].buttons = BIT(BTN_START) | BIT(BTN_SQUARE) | BIT(BTN_UP) | BIT(BTN_CROSS);
    pads[1].buttons = BIT(BTN_SELECT) | BIT(BTN_CIRCLE);
    const Maraca l = {.height = MARACA_HIGH, .since = 0.0f}, r = {.height = MARACA_LOW, .since = 1.0f};
    naomi_maracas_pad(&out, &pads[0], &pads[1], &l, &r, false, 0.11f, NAOMI_DEADZONE);
    CHECK(out.connected && out.buttons == (BIT(BTN_START) | BIT(BTN_SELECT) | BIT(BTN_CROSS)));
    const Maraca still = {.since = 1.0f}, shaken = {.since = 0.0f};
    naomi_maracas_pad(&out, &pads[0], &pads[1], &still, &shaken, false, 0.11f, NAOMI_DEADZONE);
    CHECK(out.buttons == (BIT(BTN_START) | BIT(BTN_SELECT) | BIT(BTN_CIRCLE)));
    naomi_maracas_pad(&out, &pads[0], &pads[1], &l, &r, false, 0.11f, NAOMI_DEADZONE);
    int left[2], right[2];
    cabinet(out.lx, out.ly, left, 0);
    cabinet(out.rx, out.ry, right, 1);
    CHECK(left[1] < 0x2000 && right[1] > 0xe000 && left[0] < 0x4000 && right[0] > 0xc000);
    const Maraca mid = {.height = MARACA_MIDDLE, .since = 1.0f};
    naomi_maracas_pad(&out, &pads[0], &pads[1], &mid, &r, true, 0.11f, NAOMI_DEADZONE);
    cabinet(out.lx, out.ly, left, 0);
    cabinet(out.rx, out.ry, right, 1);
    CHECK(left[1] >= 0x8800 && left[1] <= 0x9400 && right[1] < 0x2000 && left[0] < 0x4000);

    /* across: each lands where the other hand's own side is */
    const Maraca over = {.height = MARACA_HIGH, .since = 1.0f, .crossed = true};
    naomi_maracas_pad(&out, &pads[0], &pads[1], &over, &over, false, 0.11f, NAOMI_DEADZONE);
    cabinet(out.lx, out.ly, left, 0);
    cabinet(out.rx, out.ry, right, 1);
    CHECK(left[0] > 0xb000 && right[0] < 0x4000 && left[1] < 0x2000 && right[1] < 0x2000);

    /* the rattle: heard, never clipped flat, and over within a quarter of a second */
    int16_t block[256];
    float state[2] = {0, 0};
    uint32_t seed = 1;
    int age = 0, loudest = 0, blocks = 0;
    bool more = true;
    while (more && blocks < 1000)
    {
        more = pad_rattle_samples(block, 256, &age, 1.0f, &seed, state);
        ++blocks;
        for (int i = 0; i < 256; ++i)
            loudest = block[i] > loudest ? block[i] : loudest;
    }
    printf("rattle: %d blocks, loudest %d\n", blocks, loudest);
    CHECK(blocks < 60 && loudest > 8000 && loudest < 32767);
    int last = 0;
    for (int i = 0; i < 256; ++i)
        last = block[i] > last ? block[i] : last;
    CHECK(last < 200);

    printf(failures ? "maracas: %d failures\n" : "maracas: ok\n", failures);
    return failures != 0;
}
