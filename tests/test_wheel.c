/*
 * The steering wheel (src/platform/ps5_wheel_game.c) against a made-up libScePad and USB wheel: what the console reports of
 * a G29 comes out as steering, pedals and buttons, and what a game's drive board asks for reaches the motor, which is
 * left still in the menus and once the game ends. Also the paddles' buttons (src/core/naomi_games.c).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "platform/platform.h"

#include "arcade.h"
#include "platform/ps5_wheel.h"
#include "platform/ps5_wheel_usb.h"

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct
{
    int class, open_handles, usb_open;
    bool connected;
    uint32_t buttons;
    uint8_t dial;
    float angle;
    uint16_t gas, brake;
    int spring, center, spring_most, damper, damper_most, resting;
    int lights;
    int force, left_most, right_most; /* the motor's, and the strongest forces each way since they were cleared */
} fake = {.connected = true, .gas = 65535, .brake = 65535};

#define LOCKED(what) (pthread_mutex_lock(&lock), what, pthread_mutex_unlock(&lock))

static int failures;
#define CHECK(ok) ((ok) ? (void)0 : (void)(++failures, printf("test_wheel.c:%d: %s\n", __LINE__, #ok)))

/* ------------------------------------------------- the console's */

int sceUserServiceGetLoginUserIdList(int ids[4])
{
    ids[0] = 0x1000, ids[1] = ids[2] = ids[3] = -1;
    return 0;
}
int scePadOpen(int user, int type, int index, const void *param)
{
    (void)user, (void)index, (void)param;
    LOCKED(++fake.open_handles);
    return type == 2 ? 7 : -1;
}
int scePadGetHandle(int user, int type, int index)
{
    (void)user, (void)type, (void)index;
    return -1;
}
int scePadClose(int handle)
{
    (void)handle;
    LOCKED(--fake.open_handles);
    return 0;
}
int scePadGetControllerInformation(int handle, void *info)
{
    (void)handle;
    LOCKED(memcpy((char *)info + 0x10, &fake.class, 4));
    return 0;
}
int scePadReadState(int handle, void *data)
{
    (void)handle;
    LOCKED((memcpy(data, &fake.buttons, 4), ((uint8_t *)data)[0x4c] = fake.connected, ((uint8_t *)data)[0x77] = fake.dial));
    return 0;
}
int scePadDeviceClassParseData(int handle, const void *data, void *out)
{
    (void)handle, (void)data;
    uint8_t *o = out;
    o[4] = 1;
    LOCKED((memcpy(o + 8, &fake.angle, 4), memcpy(o + 0x0e, &fake.gas, 2), memcpy(o + 0x10, &fake.brake, 2)));
    return 0;
}

int wheel_usb_open(void)
{
    LOCKED(fake.usb_open = 1);
    return 0;
}
void wheel_usb_close(void)
{
    LOCKED(fake.usb_open = 0);
}
int wheel_usb_force(int level)
{
    LOCKED((fake.force = level, fake.left_most = level > fake.left_most ? level : fake.left_most,
            fake.right_most = level < fake.right_most ? level : fake.right_most));
    return 0;
}
int wheel_usb_spring(int stiffness, int center, int most)
{
    LOCKED((fake.spring = stiffness, fake.center = center, fake.spring_most = most));
    return 0;
}
int wheel_usb_damper(int strength, int most)
{
    LOCKED((fake.damper = strength, fake.damper_most = most));
    return 0;
}
int wheel_usb_autocentre(unsigned percent)
{
    LOCKED(fake.resting = (int)percent);
    return 0;
}
int wheel_usb_lights(unsigned count)
{
    LOCKED(fake.lights = (int)count);
    return 0;
}

uint64_t plat_ticks_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}

void plat_sleep_us(uint32_t us)
{
    nanosleep(&(struct timespec){(time_t)(us / 1000000u), (long)(us % 1000000u) * 1000L}, NULL);
}

/* ------------------------------------------------- the tests */

static void wait_ms(int ms)
{
    nanosleep(&(struct timespec){ms / 1000, ms % 1000 * 1000000L}, NULL);
}

/* the game runs for this long */
static void play(int ms)
{
    for (int t = 0; t < ms; t += 10)
    {
        naomi_wheel_frame();
        wait_ms(10);
    }
}

static int peek(const int *what)
{
    int v;
    LOCKED(v = *what);
    return v;
}

/* a driving game's gears on the controller: L1 down, R1 up, and every control still on one button */
static void shoulders(const char *path, int down, int up)
{
    const signed char *map = naomi_game_buttons(path);
    unsigned pressed = 0;
    for (int b = 0; map && b < 16; ++b)
        pressed |= 1u << map[b];
    if (!map || map[BTN_L1] != down || map[BTN_R1] != up || pressed != 0xffff)
        ++failures, printf("%s: the gears aren't on L1 and R1\n", path);
    CHECK(map && map[BTN_L2] == BTN_L2 && map[BTN_R2] == BTN_R2); /* the pedals */
}

static void paddles(const char *path, int left, int right)
{
    int l, r;
    naomi_game_paddles(path, &l, &r);
    if (l != left || r != right)
        ++failures, printf("%s: paddles %d and %d, not %d and %d\n", path, l, r, left, right);
}

int main(void)
{
    int steer, gas, brake;
#define READ() plat_wheel_read(&steer, &gas, &brake)
    CHECK(!READ());
    /* the menus, with no game: the buttons alone, the motor untouched, and the wheel let go of soon after */
    LOCKED((fake.class = 6, fake.buttons = 0x4000 | 0x400));
    for (int i = 0; i < 100 && !ps5_wheel_menu_buttons(); ++i)
        wait_ms(10);
    CHECK(ps5_wheel_menu_buttons() == (BIT(BTN_CROSS) | BIT(BTN_L1)));
    CHECK(!READ() && !plat_wheel_buttons() && !fake.usb_open);
    wait_ms(700);
    CHECK(peek(&fake.open_handles) == 0);
    LOCKED((fake.class = 0, fake.buttons = 0));

    naomi_wheel_effect(NAOMI_WHEEL_STOP, 0.0f, 0.0f, 0);
    plat_wheel_start(270, 100, false); /* class 0 at first, as the console says: looked at again */
    wait_ms(100);
    CHECK(!READ());
    LOCKED(fake.class = 6);
    for (int i = 0; i < 700 && !READ(); ++i)
        wait_ms(10);
    CHECK(READ());
    CHECK(gas == 0 && brake == 0 && steer == 0); /* 65535 before the first report is a pedal at rest */
    play(50);
    CHECK(peek(&fake.force) == 0 && peek(&fake.resting) == 20); /* a game with no drive board */

    LOCKED((fake.gas = 0, fake.brake = 0, fake.angle = 67.5f, fake.buttons = 0x80000000u | 0x4000 | 0x400 | 0x10));
    wait_ms(50);
    READ();
    CHECK(steer > 16300 && steer < 16450 && gas == 0 && brake == 0);
    CHECK(plat_wheel_buttons() == (BIT(BTN_CROSS) | BIT(BTN_L1) | BIT(BTN_UP)));
    LOCKED((fake.gas = 65535, fake.brake = 32768, fake.angle = -400.0f, fake.buttons = 0));
    wait_ms(50);
    READ();
    CHECK(steer <= -32767 && gas == 65535 && brake == 32768 && !plat_wheel_buttons());
    plat_wheel_start(900, 100, false);
    wait_ms(50);
    READ();
    CHECK(steer > -29200 && steer < -29000);
    plat_wheel_start(270, 100, false);

    /* the drive board's: a pull to the left is the wheel's positive side */
    naomi_wheel_effect(NAOMI_WHEEL_TORQUE, 0.5f, 0.0f, 0);
    play(50);
    CHECK(peek(&fake.force) == 63 || peek(&fake.force) == 64);
    CHECK(peek(&fake.resting) == 0 && peek(&fake.spring_most) == 0);
    plat_wheel_start(270, 50, true);
    play(50);
    CHECK(peek(&fake.force) == -32);
    plat_wheel_start(270, 100, false);
    wait_ms(400); /* the game's menu: no frames */
    CHECK(peek(&fake.force) == 0 && peek(&fake.resting) == 20);
    play(50); /* and back: the force is there again, though the board said it once */
    CHECK(peek(&fake.force) > 60 && peek(&fake.resting) == 0);
    naomi_wheel_effect(NAOMI_WHEEL_TORQUE, 0.0f, 0.0f, 0);
    naomi_wheel_effect(NAOMI_WHEEL_SPRING, 0.6f, 1.0f, 0);
    naomi_wheel_effect(NAOMI_WHEEL_DAMPER, 0.4f, 0.5f, 0);
    play(50);
    CHECK(peek(&fake.force) == 0 && peek(&fake.spring) == 32767 && !peek(&fake.center) && peek(&fake.spring_most) == 153);
    CHECK(peek(&fake.damper) == 16383 && peek(&fake.damper_most) == 102);
    LOCKED(fake.left_most = fake.right_most = 0);
    naomi_wheel_effect(NAOMI_WHEEL_SHAKE, 1.0f, 16.0f, 200);
    play(150);
    CHECK(peek(&fake.left_most) > 100 && peek(&fake.right_most) < -100); /* both ways */
    play(150);
    CHECK(peek(&fake.force) == 0 && peek(&fake.spring_most) == 153);

    /* the red dial: two clicks clockwise, one back, and pressed */
    int steps, presses, turned = 0, pressed = 0;
    plat_wheel_dial(&steps, &presses);
    static const uint8_t DIAL[] = {0x02, 0, 0x02, 0, 0x04, 0, 0x01, 0};
    for (size_t i = 0; i < sizeof(DIAL); ++i)
    {
        LOCKED(fake.dial = DIAL[i]);
        wait_ms(20);
        plat_wheel_dial(&steps, &presses);
        turned += steps, pressed += presses;
        CHECK(!pressed || i == sizeof(DIAL) - 1); /* as it is let go */
    }
    CHECK(turned == 1 && pressed == 1);
    LOCKED(fake.dial = 0x02); /* under a menu, where nothing asks: dropped */
    wait_ms(600);
    LOCKED(fake.dial = 0);
    wait_ms(20);
    plat_wheel_dial(&steps, &presses);
    CHECK(steps == 0 && presses == 0);
    plat_wheel_start(270, 45, false); /* on the lights, one a 20 % */
    play(50);
    CHECK(peek(&fake.lights) == 3 && peek(&fake.spring_most) == 68);
    plat_wheel_start(270, 100, false);

    /* unplugged and plugged in again */
    LOCKED(fake.connected = false);
    wait_ms(50);
    CHECK(!READ() && !peek(&fake.usb_open));
    LOCKED(fake.connected = true);
    wait_ms(50);
    CHECK(READ() && peek(&fake.usb_open));

    /* the game ends with a force on: the motor is still by the time plat_wheel_stop is back */
    naomi_wheel_effect(NAOMI_WHEEL_TORQUE, -1.0f, 0.0f, 0);
    play(50);
    CHECK(peek(&fake.force) < -120);
    plat_wheel_stop();
    CHECK(peek(&fake.force) == 0 && !peek(&fake.usb_open) && !READ() && peek(&fake.open_handles) == 0);

    /* from the shelf into a game: the menus' reader (ps5_wheel.c) hands the wheel over */
    LOCKED(fake.buttons = 0x4000);
    for (int i = 0; i < 100 && !ps5_wheel_menu_buttons(); ++i)
        wait_ms(10);
    CHECK(ps5_wheel_menu_buttons() == BIT(BTN_CROSS) && !plat_wheel_active());
    plat_wheel_start(270, 100, false);
    for (int i = 0; i < 150 && !READ(); ++i)
        wait_ms(10);
    wait_ms(700);
    CHECK(plat_wheel_active() && READ() && peek(&fake.usb_open) && peek(&fake.open_handles) == 1);
    plat_wheel_stop();
    CHECK(!peek(&fake.usb_open) && !READ() && peek(&fake.open_handles) == 0);

    /* Flycast takes its dead zone off again: the wheel's angle as it was, to a step */
    for (int w = -32767, dead = (int)(15 * 0.01f * 0x8000); w <= 32767; w += 7)
    {
        const int x = naomi_wheel_stick(w, 15), far = abs(x) - dead;
        const int back = far > 0 ? (int)lroundf(far * ((float)0x8000 / (0x8000 - dead))) : 0;
        if (abs(back - abs(w)) > 1 || (w && (x < 0) != (w < 0)))
        {
            CHECK(!"the dead zone");
            break;
        }
    }

    paddles("/data/NaomiStation/games/initdv3e.zip", BTN_CIRCLE, BTN_CROSS);
    paddles("crzytaxi.zip", BTN_DOWN, BTN_UP);
    paddles("18wheelu.zip", BTN_SQUARE, BTN_CIRCLE);
    paddles("KINGRT66.zip", BTN_SQUARE, BTN_TRIANGLE);
    paddles("clubkrt.zip", BTN_L1, BTN_R1);
    paddles("f355twn2.zip", BTN_CROSS, BTN_CIRCLE);
    paddles(NULL, BTN_L1, BTN_R1);
    shoulders("/data/NaomiStation/games/initdv3e.zip", BTN_CIRCLE, BTN_CROSS);
    shoulders("inidv3cy.zip", BTN_CIRCLE, BTN_CROSS);
    shoulders("f355.zip", BTN_CROSS, BTN_CIRCLE);
    shoulders("f355twin.zip", BTN_CROSS, BTN_CIRCLE);
    shoulders("crzytaxi.zip", BTN_DOWN, BTN_UP);
    shoulders("ftspeed.zip", BTN_DOWN, BTN_UP);
    shoulders("maxspeed.zip", BTN_DOWN, BTN_UP);
    shoulders("18wheelr.zip", BTN_SQUARE, BTN_CIRCLE);
    shoulders("kingrt66.zip", BTN_SQUARE, BTN_TRIANGLE);
    shoulders("tokyobus.zip", BTN_CIRCLE, BTN_SQUARE);
    shoulders("jambo.zip", BTN_CROSS, BTN_CIRCLE);
    CHECK(!naomi_game_buttons("clubkrt.zip") && !naomi_game_buttons("alienfnt.zip")); /* no gears */
    CHECK(naomi_game_wheel("crzytaxi.zip") && naomi_game_wheel("wrungp.zip") && !naomi_game_wheel("ikaruga.zip"));

    if (!failures)
        puts("wheel: ok");
    return failures != 0;
}
