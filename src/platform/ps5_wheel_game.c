/*
 * A Logitech G29 steering wheel (its switch on PS4 or PS5) as player 1's, STATION_WHEEL: read
 * through libScePad's special port by a thread of its own, its motor driven over USB
 * (ps5_wheel_usb.c). The PS5 port of Supermodel's (Supermodel-PS5, Src/OSD/PS5/PS5Wheel.cpp).
 *
 * How the console reports the wheel (the special port, the device class, the parsed data's offsets,
 * the buttons in the DualSense's bit positions) was found by Shadow1363's WheelSupport
 * (https://github.com/Shadow1363/WheelSupport, GPL-3.0-or-later) and thenayr's VIVR
 * (https://github.com/thenayr/vivr, GPL-3.0). SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "../SwanStationPS5.h"
#if defined(STATION_WHEEL)
#include "platform.h"

#if defined(__PROSPERO__)
#include "ps5_wheel.h"
#include "ps5_wheel_usb.h"

#include <math.h>
#include <pthread.h>
#include <string.h>
#include <time.h>

int sceUserServiceGetLoginUserIdList(int ids[4]);
int scePadOpen(int user_id, int type, int index, const void *param);
int scePadGetHandle(int user_id, int type, int index);
int scePadClose(int handle);
int scePadReadState(int handle, void *data);
int scePadGetControllerInformation(int handle, void *info);
int scePadDeviceClassParseData(int handle, const void *data, void *out);

#define PORT_SPECIAL 2 /* scePadOpen's type: wheels, flight sticks */
#define CLASS_WHEEL 6  /* scePadGetControllerInformation's device class, the int at 0x10 */
#define ERR_ALREADY_OPEN 0x80920004u
#define DATA_CONNECTED 0x4c /* in scePadReadState's data */
/* scePadDeviceClassParseData's, for a wheel: valid, the angle in degrees (a float, left negative),
 * the pedals (16 bits, 0 at rest) */
#define PARSED_VALID 0x04
#define PARSED_ANGLE 0x08
#define PARSED_GAS 0x0e
#define PARSED_BRAKE 0x10

/* the red dial, + and -, in scePadReadState's data: the USB report's byte 54 (WheelSupport), not
 * confirmed yet */
#define DATA_DIAL 0x77
#define DIAL_ENTER 0x01     /* the dial pressed */
#define DIAL_CLOCKWISE 0x02 /* a short pulse a click */
#define DIAL_ANTICLOCKWISE 0x04
#define DIAL_STALE_US                                                                              \
    500000 /* not asked for this long (a menu was up): what the dial did since is dropped */

#define FULL_TURN 900.0f /* the wheel's own lock to lock, in degrees */
#define TICK_US 4000
#define RESTING_SPRING 20 /* %, with no game's force to follow (VIVR's) */
#define FORCE_STALE_US                                                                             \
    250000 /* the game sends no force for this long (paused, its menu open): none */

/* the wheel's buttons, in the DualSense's bits, as the app's */
static const struct
{
    uint32_t bit;
    int button;
} BUTTONS[] = {
    {0x4000, BTN_CROSS},
    {0x2000, BTN_CIRCLE},
    {0x8000, BTN_SQUARE},
    {0x1000, BTN_TRIANGLE},
    {0x0400, BTN_L1} /* the left paddle */,
    {0x0800, BTN_R1} /* the right one */,
    {0x0100, BTN_L2},
    {0x0200, BTN_R2},
    {0x0008, BTN_START},
    {0x0002, BTN_L3},
    {0x0004, BTN_R3},
    {0x0010, BTN_UP},
    {0x0020, BTN_RIGHT},
    {0x0040, BTN_DOWN},
    {0x0080, BTN_LEFT},
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER; /* wanted, or held */
/* under the lock: */
static bool thread_made, wanted; /* a game that uses the wheel is running */
static bool held;                /* the thread has the wheel */
static float range = 270.0f;     /* the steering's lock to lock, in degrees */
static float strength;           /* the force feedback's, 0 (off) to 1 */
static bool inverted;
static int dial_steps, dial_presses; /* not yet taken by plat_wheel_dial */
static uint64_t dial_taken_at;
static struct
{
    bool connected;
    int steer, gas, brake;
    uint32_t buttons;
} now_state;
static struct
{
    bool on;
    int spring, center, damper, push, shake, shake_period;
    uint64_t at; /* when the game last sent it, 0 never */
} force;
static int spring_most = 255, damper_most = 255; /* the most each may pull, 0 to 255 */

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

/* waits until a game wants the wheel; then up to us, less if it no longer does */
static void wait_wanted(uint64_t us)
{
    pthread_mutex_lock(&lock);
    while (!wanted)
        pthread_cond_wait(&changed, &lock);
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_sec += (time_t)(us / 1000000u);
    until.tv_nsec += (long)(us % 1000000u) * 1000;
    if (until.tv_nsec >= 1000000000)
        ++until.tv_sec, until.tv_nsec -= 1000000000;
    while (us && wanted && pthread_cond_timedwait(&changed, &lock, &until) == 0)
        ;
    pthread_mutex_unlock(&lock);
}

/* ---------------------------------------------------------------- the motor */

static struct
{
    bool tried, ok;
    int level;                /* the constant force the wheel has */
    int resting;              /* its own centring spring, in %; -1 not set yet */
    int spring[3], damper[2]; /* the game's, as sent */
    int shown;                /* the strength the lights last showed, in %; -1 none yet */
    uint64_t lights_off;      /* when the lights' test ends, 0 it has */
    unsigned sends, errors, in_a_row;
    uint64_t stats_at;
} motor;

/* false on an error; after 20 in a row the motor is left alone until the wheel is found again */
static bool sent(int rc, const char *what)
{
    ++motor.sends;
    if (rc == 0)
    {
        motor.in_a_row = 0;
        return true;
    }
    if (++motor.errors <= 5)
        SwanStationPS5_log("[ps5-wheel] force feedback: %s error %d", what, rc);
    if (++motor.in_a_row >= 20 && motor.ok)
    {
        SwanStationPS5_log(
            "[ps5-wheel] force feedback: 20 errors in a row, off until the next game");
        wheel_usb_close();
        motor.ok = false;
    }
    return false;
}

static void motor_start(void)
{
    motor.tried = true;
    motor.ok = wheel_usb_open() == 0;
    if (!motor.ok)
    {
        SwanStationPS5_log("[ps5-wheel] force feedback: off (the wheel can't be written to)");
        return;
    }
    /* the RPM lights for a second: the wheel takes what is sent */
    const int rc = wheel_usb_lights(5);
    SwanStationPS5_log("[ps5-wheel] force feedback: ready; lights test %s (%d)",
                       rc ? "failed" : "sent", rc);
    motor.lights_off = plat_ticks_us() + 1000000;
    motor.resting = -1;
    motor.shown = -1;
}

/* The game's force as the wheel's commands: its spring and damper by the wheel itself, its push and
 * shake as the constant force. Only what changed is sent. */
static void motor_update(void)
{
    const uint64_t now = plat_ticks_us();
    if (motor.lights_off && now >= motor.lights_off)
    {
        sent(wheel_usb_lights(0), "lights");
        motor.lights_off = 0;
    }
    pthread_mutex_lock(&lock);
    const float k = strength, turn = range;
    const bool flip = inverted, driven = force.on && force.at && now - force.at < FORCE_STALE_US,
               live = driven && k > 0.0f;
    const int spring = force.spring, center = force.center, damper = force.damper,
              push = force.push, shake = force.shake,
              period = force.shake_period > 0 ? force.shake_period : 60,
              most_spring = spring_most, most_damper = damper_most;
    pthread_mutex_unlock(&lock);

    /* a new strength (the dial, the settings): on the RPM lights for 2 s, one a 20 % */
    const int percent = (int)lroundf(k * 100.0f);
    if (motor.ok && percent != motor.shown)
    {
        if (motor.shown >= 0)
        {
            sent(wheel_usb_lights((unsigned)(percent + 19) / 20), "lights");
            motor.lights_off = now + 2000000;
        }
        motor.shown = percent;
    }
    /* a game that drives no motor, or a menu over it: the wheel's own light spring */
    const int resting = driven ? 0 : RESTING_SPRING;
    if (motor.ok && resting != motor.resting &&
        sent(wheel_usb_autocentre((unsigned)resting), "resting spring"))
    {
        SwanStationPS5_log("[ps5-wheel] force feedback: %s", driven ? "the game's" : "at rest");
        motor.resting = resting;
    }
    /* the game's centre is across its cabinet's lock to lock, the wheel's across its own 900
     * degrees */
    const int s[3] = {live ? (int)(spring * k) : 0, live ? (int)(center * turn / FULL_TURN) : 0,
                      live ? (int)(most_spring * k) : 0};
    if (motor.ok && memcmp(s, motor.spring, sizeof(s)) &&
        sent(wheel_usb_spring(s[0], s[1], s[2]), "spring"))
        memcpy(motor.spring, s, sizeof(s));
    const int d[2] = {live ? (int)(damper * k) : 0, live ? (int)(most_damper * k) : 0};
    if (motor.ok && memcmp(d, motor.damper, sizeof(d)) &&
        sent(wheel_usb_damper(d[0], d[1]), "damper"))
        memcpy(motor.damper, d, sizeof(d));
    float f = 0.0f; /* -1 to the left, 1 to the right */
    if (live)
    {
        f = push / 32767.0f;
        if (shake > 0)
            f += shake / 32767.0f *
                 sinf((float)(now / 1000 % (uint64_t)period) / (float)period * 6.2831853f);
    }
    int level = clampi((int)lroundf((flip ? f : -f) * k * 127.0f), -127,
                       127); /* (the wheel's positive is to the left) */
    if (level > -3 && level < 3)
        level = 0;
    if (motor.ok && level != motor.level && sent(wheel_usb_force(level), "force"))
        motor.level = level;
    if (now - motor.stats_at >= 10000000)
    {
        if (motor.stats_at && motor.sends)
            SwanStationPS5_log("[ps5-wheel] force feedback: %u commands in 10 s, %u errors in all",
                               motor.sends, motor.errors);
        motor.stats_at = now;
        motor.sends = 0;
    }
}

/* no force of the game's, the resting spring, the lights off */
static void motor_stop(void)
{
    if (motor.ok)
    {
        wheel_usb_force(0);
        wheel_usb_spring(0, 0, 0);
        wheel_usb_damper(0, 0);
        wheel_usb_autocentre(RESTING_SPRING);
        wheel_usb_lights(0);
        wheel_usb_close();
        SwanStationPS5_log("[ps5-wheel] force feedback: let go of (%u errors)", motor.errors);
    }
    memset(&motor, 0, sizeof(motor));
}

/* ---------------------------------------------------------------- the wheel */

/* its handle on a signed-in user's special port, -1 without one; *ours: opened here (closed here
 * too) */
static int wheel_open(bool *ours, bool log)
{
    int ids[4] = {-1, -1, -1, -1};
    if (sceUserServiceGetLoginUserIdList(ids) != 0)
        return -1;
    for (int i = 0; i < 4; ++i)
    {
        if (ids[i] == -1)
            continue;
        *ours = true;
        int h = scePadOpen(ids[i], PORT_SPECIAL, 0, NULL);
        if ((unsigned)h == ERR_ALREADY_OPEN)
        {
            h = scePadGetHandle(ids[i], PORT_SPECIAL, 0);
            *ours = false;
        }
        if (h < 0)
        {
            if (log)
                SwanStationPS5_log("[ps5-wheel] user %d: no special port (0x%08x)", i + 1,
                                   (unsigned)h);
            continue;
        }
        _Alignas(16) uint8_t info[0x100] = {0};
        const int err = scePadGetControllerInformation(h, info);
        int class = -1;
        memcpy(&class, info + 0x10, sizeof(class));
        if (err == 0 && class == CLASS_WHEEL)
        {
            SwanStationPS5_log("[ps5-wheel] user %d: a steering wheel (handle %d)", i + 1, h);
            return h;
        }
        if (log)
            SwanStationPS5_log(
                "[ps5-wheel] user %d: device class %d on the special port (0x%08x), not a wheel",
                i + 1, class, (unsigned)err);
        if (*ours)
            scePadClose(h);
    }
    return -1;
}

/* A pedal reads 65535 until the wheel's first report: 0 until it's seen below that */
static int pedal(const uint8_t *at, bool *live)
{
    uint16_t raw;
    memcpy(&raw, at, sizeof(raw));
    if (raw < 0xff00)
        *live = true;
    return *live ? raw : 0;
}

/* reads the wheel and drives its motor while a game wants it and it answers */
static void wheel_run(int h)
{
    bool gas_live = false, brake_live = false, was = false;
    uint8_t dial_was = 0;
    int dial_logs = 0;
    for (;;)
    {
        _Alignas(16) uint8_t data[0x400] = {0}, parsed[0x40] = {0};
        const int err = scePadReadState(h, data);
        if (err != 0)
        {
            SwanStationPS5_log("[ps5-wheel] reading it failed (0x%08x): looked for again",
                               (unsigned)err);
            return;
        }
        const bool connected = data[DATA_CONNECTED] &&
                               scePadDeviceClassParseData(h, data, parsed) == 0 &&
                               parsed[PARSED_VALID];
        if (connected != was)
            SwanStationPS5_log("[ps5-wheel] %s", connected ? "connected" : "disconnected");
        if (was && !connected)
            motor_stop(); /* unplugged: its USB node is gone */
        was = connected;
        uint32_t raw = 0, buttons = 0;
        float angle = 0.0f;
        int gas = 0, brake = 0;
        if (connected)
        {
            memcpy(&raw, data, sizeof(raw));
            memcpy(&angle, parsed + PARSED_ANGLE, sizeof(angle));
            if (!(fabsf(angle) < 3600.0f)) /* (nor not a number) */
                angle = 0.0f;
            gas = pedal(parsed + PARSED_GAS, &gas_live);
            brake = pedal(parsed + PARSED_BRAKE, &brake_live);
            for (size_t i = 0; i < sizeof(BUTTONS) / sizeof(BUTTONS[0]); ++i)
                if (raw & BUTTONS[i].bit)
                    buttons |= BIT(BUTTONS[i].button);
        }
        else
            gas_live = brake_live = false;
        pthread_mutex_lock(&lock);
        const bool go_on = wanted;
        if (connected)
        {
            const uint8_t dial = data[DATA_DIAL], down = dial & (uint8_t)~dial_was;
            dial_steps += !!(down & DIAL_CLOCKWISE) - !!(down & DIAL_ANTICLOCKWISE);
            dial_presses += (dial_was & DIAL_ENTER) && !(dial & DIAL_ENTER); /* let go */
            if (dial != dial_was && dial_logs < 20) /* (to confirm its bits on the console) */
            {
                SwanStationPS5_log("[ps5-wheel] dial byte %02x", dial);
                ++dial_logs;
            }
            dial_was = dial;
        }
        else
            dial_was = 0;
        now_state.connected = connected;
        now_state.steer = clampi((int)lroundf(angle / (range * 0.5f) * 32767.0f), -32768, 32767);
        now_state.gas = gas;
        now_state.brake = brake;
        now_state.buttons = buttons;
        pthread_mutex_unlock(&lock);
        if (!go_on)
            return;
        if (connected)
        {
            if (!motor.tried)
                motor_start();
            if (motor.ok)
                motor_update();
        }
        plat_sleep_us(TICK_US);
    }
}

static void *wheel_thread(void *arg)
{
    (void)arg;
    bool logged = false;
    for (;;)
    {
        wait_wanted(0);
        wait_wanted(100000); /* the menus' reader (ps5_wheel.c) lets go of it first */
        bool ours = false;
        const int h = wheel_open(&ours, !logged);
        logged = true;
        if (h < 0)
        {
            wait_wanted(5000000); /* looked for every 5 s while such a game runs */
            continue;
        }
        pthread_mutex_lock(&lock);
        held = true;
        pthread_mutex_unlock(&lock);
        wheel_run(h);
        motor_stop();
        if (ours)
            scePadClose(h);
        pthread_mutex_lock(&lock);
        memset(&now_state, 0, sizeof(now_state));
        held = false;
        pthread_cond_broadcast(&changed);
        const bool again = wanted;
        pthread_mutex_unlock(&lock);
        if (again)
            wait_wanted(500000);
    }
    return NULL;
}

/* ---------------------------------------------------------------- the app's side */

void plat_wheel_start(int degrees, int force_percent, bool invert)
{
    ps5_wheel_release();
    pthread_mutex_lock(&lock);
    range = degrees >= 40 && degrees <= 900 ? (float)degrees : 270.0f;
    strength = clampi(force_percent, 0, 100) / 100.0f;
    inverted = invert;
    if (!wanted)
    {
        memset(&force, 0, sizeof(force));
        dial_steps = dial_presses = 0;
    }
    wanted = true;
    if (!thread_made)
    {
        /* its own thread: a libScePad call that hangs, as one can on the special port, holds up
         * only the wheel */
        pthread_t t;
        thread_made = pthread_create(&t, NULL, wheel_thread, NULL) == 0;
        if (thread_made)
            pthread_detach(t);
        else
            SwanStationPS5_log("[ps5-wheel] no thread for it");
    }
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&lock);
}

void plat_wheel_stop(void)
{
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_nsec += 500000000;
    if (until.tv_nsec >= 1000000000)
        ++until.tv_sec, until.tv_nsec -= 1000000000;
    pthread_mutex_lock(&lock);
    wanted = false;
    pthread_cond_broadcast(&changed);
    /* the motor let go of before the app goes on (it may start again now), half a second at most */
    while (held && pthread_cond_timedwait(&changed, &lock, &until) == 0)
        ;
    pthread_mutex_unlock(&lock);
}

bool plat_wheel_read(int *steer, int *gas, int *brake)
{
    pthread_mutex_lock(&lock);
    const bool there = wanted && now_state.connected;
    *steer = there ? now_state.steer : 0;
    *gas = there ? now_state.gas : 0;
    *brake = there ? now_state.brake : 0;
    pthread_mutex_unlock(&lock);
    return there;
}

bool plat_wheel_active(void)
{
    pthread_mutex_lock(&lock);
    const bool active = wanted;
    pthread_mutex_unlock(&lock);
    return active;
}

void plat_wheel_dial(int *steps, int *presses)
{
    pthread_mutex_lock(&lock);
    const uint64_t now = plat_ticks_us();
    const bool fresh = wanted && now - dial_taken_at < DIAL_STALE_US;
    *steps = fresh ? dial_steps : 0;
    *presses = fresh ? dial_presses : 0;
    dial_steps = dial_presses = 0;
    dial_taken_at = now;
    pthread_mutex_unlock(&lock);
}

uint32_t plat_wheel_buttons(void)
{
    pthread_mutex_lock(&lock);
    const uint32_t b = wanted && now_state.connected ? now_state.buttons : 0;
    pthread_mutex_unlock(&lock);
    return b;
}

void plat_wheel_force(bool on, int spring, int center, int damper, int push, int shake,
                      int shake_period)
{
    pthread_mutex_lock(&lock);
    force.on = on;
    force.spring = spring;
    force.center = center;
    force.damper = damper;
    force.push = push;
    force.shake = shake;
    force.shake_period = shake_period;
    force.at = plat_ticks_us();
    pthread_mutex_unlock(&lock);
}

void plat_wheel_force_most(int spring, int damper)
{
    pthread_mutex_lock(&lock);
    spring_most = clampi(spring, 0, 255);
    damper_most = clampi(damper, 0, 255);
    pthread_mutex_unlock(&lock);
}
#else
void plat_wheel_start(int degrees, int force_percent, bool invert)
{
    (void)degrees, (void)force_percent, (void)invert;
}
void plat_wheel_stop(void)
{
}
bool plat_wheel_read(int *steer, int *gas, int *brake)
{
    *steer = *gas = *brake = 0;
    return false;
}
bool plat_wheel_active(void)
{
    return false;
}
void plat_wheel_dial(int *steps, int *presses)
{
    *steps = *presses = 0;
}
uint32_t plat_wheel_buttons(void)
{
    return 0;
}
void plat_wheel_force(bool on, int spring, int center, int damper, int push, int shake,
                      int shake_period)
{
    (void)on, (void)spring, (void)center, (void)damper, (void)push, (void)shake, (void)shake_period;
}
void plat_wheel_force_most(int spring, int damper)
{
    (void)spring, (void)damper;
}
#endif
#endif
