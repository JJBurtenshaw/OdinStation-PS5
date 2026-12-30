/*
 * OdinStation - a Logitech G29 racing wheel (its switch on PS4 or PS5): read through libScePad's special port (type 2,
 * device class 6) with scePadDeviceClassParseData, its motor driven over USB (odin_wheel_usb.c). From Supermodel-PS5's
 * PS5Wheel.cpp, where the steering, the pedals and the buttons are confirmed on the console.
 *
 * How the console reports the wheel (the special port, the device class, the parsed data's offsets, the buttons in the
 * DualSense's bits) comes from Shadow1363's WheelSupport (https://github.com/Shadow1363/WheelSupport, GPL-3.0-or-later)
 * and thenayr's VIVR (https://github.com/thenayr/vivr, GPL-3.0).
 *
 * Two threads, made when the wheel is first wanted, asleep while it isn't: one reads the wheel (in the games that take it
 * and in the menus), one drives its motor (in those games only). A libScePad call that hangs, or a USB transfer that waits,
 * holds up neither the game nor the other.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "platform.h"

#if defined(STATION_ODIN) && defined(__PROSPERO__)

#include "odin_wheel_usb.h"

#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <string.h>

int sceUserServiceGetLoginUserIdList(int ids[4]);
int scePadOpen(int user_id, int type, int index, const void *param);
int scePadGetHandle(int user_id, int type, int index);
int scePadClose(int handle);
int scePadReadState(int handle, void *data);
int scePadGetControllerInformation(int handle, void *info);
int scePadDeviceClassParseData(int handle, const void *data, void *out);

#define PAD_TYPE_SPECIAL 2 /* the special port: wheels, sticks */
#define CLASS_WHEEL 6      /* scePadGetControllerInformation's device class, at 0x10 */
#define PAD_ALREADY_OPEN 0x80920004u
#define DATA_CONNECTED 0x4c /* ScePadData: the buttons first, connected here */
/* The red dial, + and -, as in the wheel's USB report (byte 54 there, WheelSupport's g29_layout.h): the dial pressed
 * (Enter), and a short pulse a click. Confirmed on the console (its switch on PS5); the first changes are logged */
#define DATA_DIAL 0x77
#define DIAL_ENTER 0x01
#define DIAL_CLOCKWISE 0x02
#define DIAL_ANTICLOCKWISE 0x04
/* ScePadDeviceClassData for a wheel: valid, the angle in degrees (a float, left negative), the pedals (u16, 65535
 * floored) */
#define PARSED_VALID 0x04
#define PARSED_ANGLE 0x08
#define PARSED_GAS 0x0e
#define PARSED_BRAKE 0x10

#define READ_US 4000         /* the wheel is read and its motor updated this often */
#define LOOK_US 5000000      /* a wheel is looked for this often while there's none */
#define STATS_US 10000000     /* the motor's commands and errors are logged this often */
#define STALE_US 250000      /* no word from the game for this long: the motor rests */
#define REST_SPRING 20       /* %: the centring spring while the game doesn't drive the motor (VIVR's) */

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER; /* state */
static PlatWheel state;
static atomic_bool active;    /* the wheel is read */
static atomic_bool driven;    /* and its motor is a game's */
static atomic_bool connected; /* the wheel is there and reports */
static atomic_bool holding;   /* the motor is open: to be let go of */
static atomic_int rotation = 270, force_percent = 70;
static atomic_int dial_clicks, dial_presses; /* not yet taken by plat_wheel_dial */
static atomic_bool force_reversed;
static atomic_int want_force, want_shake, want_spring = -1; /* plat_wheel_feel's */
static atomic_ullong want_at;

static const struct
{
    uint32_t bit;
    int button;
} BUTTONS[] = {
    {0x4000, BTN_CROSS}, {0x2000, BTN_CIRCLE}, {0x8000, BTN_SQUARE}, {0x1000, BTN_TRIANGLE},
    {0x0400, BTN_L1}, {0x0800, BTN_R1}, /* the paddles */
    {0x0100, BTN_L2}, {0x0200, BTN_R2}, /* the rim's own, not the pedals */
    {0x0008, BTN_START}, {0x0002, BTN_L3}, {0x0004, BTN_R3},
    {0x0010, BTN_UP}, {0x0020, BTN_RIGHT}, {0x0040, BTN_DOWN}, {0x0080, BTN_LEFT},
};

static void publish(const PlatWheel *now)
{
    pthread_mutex_lock(&lock);
    state = *now;
    pthread_mutex_unlock(&lock);
    atomic_store(&connected, now->connected);
}

/* Waits, a tenth of a second at a time, while the wheel stays wanted (or unwanted) */
static void pause_us(uint64_t us)
{
    const uint64_t until = plat_ticks_us() + us;
    while (atomic_load(&active) && plat_ticks_us() < until)
        plat_sleep_us(100000);
}

/* The wheel's handle on the special port of a signed-in user, -1 without one; *ours: opened here, so closed here too */
static int open_wheel(bool log, bool *ours)
{
    int ids[4] = {-1, -1, -1, -1};
    if (sceUserServiceGetLoginUserIdList(ids) != 0)
        return -1;
    for (int i = 0; i < 4; ++i)
    {
        if (ids[i] == -1)
            continue;
        *ours = true;
        int h = scePadOpen(ids[i], PAD_TYPE_SPECIAL, 0, NULL);
        if ((unsigned)h == PAD_ALREADY_OPEN)
        {
            h = scePadGetHandle(ids[i], PAD_TYPE_SPECIAL, 0);
            *ours = false;
        }
        if (h < 0)
        {
            if (log)
                SwanStationPS5_log("[ps5-wheel] user %d has no special port (0x%08x)", i + 1, (unsigned)h);
            continue;
        }
        uint8_t info[0x100] = {0};
        const int err = scePadGetControllerInformation(h, info);
        int device_class = -1;
        memcpy(&device_class, info + 0x10, sizeof(device_class));
        if (err == 0 && device_class == CLASS_WHEEL)
        {
            SwanStationPS5_log("[ps5-wheel] found, user %d, handle %d", i + 1, h);
            return h;
        }
        if (log)
            SwanStationPS5_log("[ps5-wheel] user %d's special port is device class %d (0x%08x), not a wheel", i + 1,
                               device_class, (unsigned)err);
        if (*ours)
            scePadClose(h);
    }
    return -1;
}

/* The pedals read 65535 until the wheel's first report: 0 until one is seen below that */
static uint16_t pedal(uint16_t raw, bool *live)
{
    if (raw < 0xff00)
        *live = true;
    return *live ? raw : 0;
}

/* The dial's clicks and presses: a press counts when it is let go */
static void read_dial(uint8_t dial, uint8_t *was)
{
    static int logs;
    if (dial == *was)
        return;
    if (logs < 40)
    {
        ++logs;
        SwanStationPS5_log("[ps5-wheel] dial byte %02x", dial);
    }
    const uint8_t down = dial & (uint8_t)~*was, up = *was & (uint8_t)~dial;
    if (down & DIAL_CLOCKWISE)
        atomic_fetch_add(&dial_clicks, 1);
    if (down & DIAL_ANTICLOCKWISE)
        atomic_fetch_sub(&dial_clicks, 1);
    if (up & DIAL_ENTER)
        atomic_fetch_add(&dial_presses, 1);
    *was = dial;
}

static void *reader_main(void *arg)
{
    (void)arg;
    bool logged = false;
    for (;;)
    {
        if (!atomic_load(&active))
        {
            logged = false;
            plat_sleep_us(100000);
            continue;
        }
        bool ours = false, failed = false;
        const int h = open_wheel(!logged, &ours);
        logged = true;
        if (h < 0)
        {
            pause_us(LOOK_US);
            continue;
        }
        bool gas_live = false, brake_live = false, was = false;
        uint8_t dial_was = 0;
        int waits = 0; /* reads without a report */
        while (atomic_load(&active))
        {
            _Alignas(16) uint8_t data[0x400] = {0};
            _Alignas(16) uint8_t parsed[0x40] = {0};
            const int err = scePadReadState(h, data);
            if (err != 0)
            {
                SwanStationPS5_log("[ps5-wheel] reading it failed (0x%08x), looked for again", (unsigned)err);
                failed = true;
                break;
            }
            PlatWheel now = {0};
            now.connected = data[DATA_CONNECTED] && scePadDeviceClassParseData(h, data, parsed) == 0 && parsed[PARSED_VALID];
            if (now.connected)
            {
                float angle;
                uint16_t gas, brake;
                uint32_t buttons;
                memcpy(&angle, parsed + PARSED_ANGLE, sizeof(angle));
                memcpy(&gas, parsed + PARSED_GAS, sizeof(gas));
                memcpy(&brake, parsed + PARSED_BRAKE, sizeof(brake));
                memcpy(&buttons, data, sizeof(buttons));
                if (!(angle > -10000.0f && angle < 10000.0f)) /* (not a number either) */
                    angle = 0.0f;
                const float steer = angle / ((float)atomic_load(&rotation) * 0.5f) * 32767.0f;
                now.steer = (int16_t)lroundf(steer < -32767.0f ? -32767.0f : steer > 32767.0f ? 32767.0f : steer);
                now.gas = pedal(gas, &gas_live);
                now.brake = pedal(brake, &brake_live);
                /* (bit 31, which libScePad sets after the PS button, is in no entry) */
                for (size_t i = 0; i < sizeof(BUTTONS) / sizeof(BUTTONS[0]); ++i)
                    if (buttons & BUTTONS[i].bit)
                        now.buttons |= BIT(BUTTONS[i].button);
                read_dial(data[DATA_DIAL], &dial_was);
            }
            else
            {
                gas_live = brake_live = false;
                dial_was = 0;
                if (++waits == 250) /* a second: as it does until it is first touched */
                    SwanStationPS5_log("[ps5-wheel] no report from it yet (connected %d, valid %d)", data[DATA_CONNECTED],
                                       parsed[PARSED_VALID]);
            }
            if (now.connected != was)
                SwanStationPS5_log("[ps5-wheel] %s", now.connected ? "connected" : "disconnected");
            was = now.connected;
            publish(&now);
            plat_sleep_us(READ_US);
        }
        publish(&(PlatWheel){0});
        if (ours)
            scePadClose(h);
        if (failed)
            pause_us(1000000);
    }
    return NULL;
}

/* ---------------------------------------------------------------- the motor */

static struct
{
    bool open;
    int force, spring; /* as the wheel has them, -1000 not known */
    unsigned errors, in_a_row, sends;
} motor;

static bool sent(int err, const char *what)
{
    ++motor.sends;
    if (err == 0)
    {
        motor.in_a_row = 0;
        return true;
    }
    if (++motor.errors <= 5)
        SwanStationPS5_log("[ps5-wheel] force feedback: %s error %d", what, err);
    ++motor.in_a_row;
    return false;
}

/* The wheel let go of: no force, the resting spring, the lights off */
static void motor_close(void)
{
    if (motor.open)
    {
        ps5_wheel_usb_force(0);
        ps5_wheel_usb_spring(REST_SPRING);
        ps5_wheel_usb_leds(0);
        ps5_wheel_usb_close();
        SwanStationPS5_log("[ps5-wheel] force feedback: let go of (%u commands, %u errors)", motor.sends, motor.errors);
    }
    memset(&motor, 0, sizeof(motor));
    atomic_store(&holding, false);
}

static void motor_update(uint64_t now)
{
    static int side = 1;
    static uint64_t turn_at;
    const int percent = atomic_load(&force_percent);
    const bool stale = now - atomic_load(&want_at) > STALE_US;
    const int game_spring = atomic_load(&want_spring);
    /* (turned off: the light spring too, as the console leaves the wheel) */
    const int spring = stale || game_spring < 0 || percent <= 0 ? REST_SPRING : game_spring;
    if (spring != motor.spring && sent(ps5_wheel_usb_spring((unsigned)spring), "spring"))
        motor.spring = spring;
    /* right positive here, left positive on the wheel (hid-lg4ff); a shake is a force that changes side every 15 ms */
    int force = stale ? 0 : -atomic_load(&want_force);
    const int shake = stale ? 0 : atomic_load(&want_shake);
    if (atomic_load(&force_reversed))
        force = -force;
    if (shake > 20)
    {
        if (now >= turn_at)
        {
            turn_at = now + 15000;
            side = -side;
        }
        force += side * shake;
    }
    force = force < -1000 ? -1000 : force > 1000 ? 1000 : force;
    int level = force * 127 * percent / 100000;
    if (level > -3 && level < 3)
        level = 0;
    if (level != motor.force && sent(ps5_wheel_usb_force(level), "force"))
        motor.force = level;
}

static void *motor_main(void *arg)
{
    (void)arg;
    bool tried = false; /* once a connection, so a console that refuses isn't asked again and again */
    uint64_t lights_off = 0, stats_at = 0;
    int shown = 0; /* the strength the wheel was last told or shown */
    for (;;)
    {
        if (!atomic_load(&driven) || !atomic_load(&connected))
        {
            motor_close();
            tried = false;
            lights_off = 0;
            plat_sleep_us(20000);
            continue;
        }
        if (!motor.open)
        {
            if (tried)
            {
                plat_sleep_us(100000);
                continue;
            }
            tried = true;
            if (ps5_wheel_usb_open() != 0)
            {
                SwanStationPS5_log("[ps5-wheel] force feedback: off, the wheel can't be written to");
                continue;
            }
            motor.open = true;
            motor.force = motor.spring = -1000;
            atomic_store(&holding, true);
            /* the rev lights for a second: the wheel takes what is sent */
            const bool ok = sent(ps5_wheel_usb_leds(5), "lights");
            SwanStationPS5_log("[ps5-wheel] force feedback: ready, %d %%; lights test %s", atomic_load(&force_percent),
                               ok ? "sent" : "failed");
            lights_off = plat_ticks_us() + 1000000;
            stats_at = plat_ticks_us() + STATS_US;
            shown = atomic_load(&force_percent);
        }
        const uint64_t now = plat_ticks_us();
        const int percent = atomic_load(&force_percent);
        if (percent != shown) /* a new strength (the dial, Settings): on the lights for 2 s, one for each 20 % */
        {
            shown = percent;
            sent(ps5_wheel_usb_leds((unsigned)(percent + 19) / 20), "lights");
            lights_off = now + 2000000;
        }
        if (now >= stats_at)
        {
            SwanStationPS5_log("[ps5-wheel] force feedback: %u commands, %u errors", motor.sends, motor.errors);
            stats_at = now + STATS_US;
        }
        if (lights_off && now >= lights_off)
        {
            sent(ps5_wheel_usb_leds(0), "lights");
            lights_off = 0;
        }
        motor_update(now);
        if (motor.in_a_row >= 20)
        {
            SwanStationPS5_log("[ps5-wheel] force feedback: 20 errors in a row, off until the next game");
            motor_close(); /* (tried stays set) */
        }
        plat_sleep_us(READ_US);
    }
    return NULL;
}

/* ---------------------------------------------------------------- what the app calls */

void plat_wheel_active(bool on, bool motor_too)
{
    static bool started;
    if (on && !started)
    {
        started = true;
        pthread_t thread;
        if (pthread_create(&thread, NULL, reader_main, NULL) == 0)
            pthread_detach(thread);
        else
            SwanStationPS5_log("[ps5-wheel] no thread to read it");
        if (pthread_create(&thread, NULL, motor_main, NULL) == 0)
            pthread_detach(thread);
        else
            SwanStationPS5_log("[ps5-wheel] no thread for its motor");
    }
    motor_too = on && motor_too;
    atomic_store(&active, on);
    if (atomic_exchange(&driven, motor_too) != motor_too)
        plat_wheel_feel(0, 0, -1);
}

void plat_wheel_settings(int degrees, int percent, bool reversed)
{
    atomic_store(&rotation, degrees < 90 ? 90 : degrees > 900 ? 900 : degrees);
    atomic_store(&force_percent, percent < 0 ? 0 : percent > 100 ? 100 : percent);
    atomic_store(&force_reversed, reversed);
}

bool plat_wheel_read(PlatWheel *out)
{
    pthread_mutex_lock(&lock);
    *out = state;
    pthread_mutex_unlock(&lock);
    return out->connected && atomic_load(&active);
}

void plat_wheel_dial(int *clicks, int *presses)
{
    *clicks = atomic_exchange(&dial_clicks, 0);
    *presses = atomic_exchange(&dial_presses, 0);
}

void plat_wheel_feel(int force, int shake, int spring)
{
    atomic_store(&want_force, force);
    atomic_store(&want_shake, shake);
    atomic_store(&want_spring, spring);
    atomic_store(&want_at, plat_ticks_us());
}

void plat_wheel_release(void)
{
    plat_wheel_active(false, false);
    for (int waited = 0; atomic_load(&holding) && waited < 500; waited += 10)
        plat_sleep_us(10000);
}

#elif defined(STATION_ODIN)

#include <string.h>

void plat_wheel_active(bool on, bool motor_too) { (void)on, (void)motor_too; }
void plat_wheel_settings(int degrees, int percent, bool reversed) { (void)degrees, (void)percent, (void)reversed; }
bool plat_wheel_read(PlatWheel *out) { memset(out, 0, sizeof(*out)); return false; }
void plat_wheel_dial(int *clicks, int *presses) { *clicks = *presses = 0; }
void plat_wheel_feel(int force, int shake, int spring) { (void)force, (void)shake, (void)spring; }
void plat_wheel_release(void) {}

#endif
