/*
 * SwanStationPS5 - a Logitech G29 racing wheel in the Station's menus.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The wheel (its switch on PS4 or PS5) is on libScePad's special port (type
 * 2) with device class 6, its buttons in the DualSense's bit positions: found
 * by Shadow1363's WheelSupport (https://github.com/Shadow1363/WheelSupport)
 * and thenayr's VIVR (https://github.com/thenayr/vivr), both GPL-3.0, as
 * Supermodel-PS5's PS5Wheel.cpp reads it for its games. Here only the D-pad
 * and buttons, for the shelf, the settings and the in-game menu.
 */
#include "ps5_wheel.h"

#if defined(__PROSPERO__)
#include "../SwanStationPS5.h"

#include <pthread.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

int sceUserServiceGetLoginUserIdList(int ids[4]);
int scePadOpen(int user_id, int type, int index, const void *param);
int scePadGetHandle(int user_id, int type, int index);
int scePadClose(int handle);
int scePadReadState(int handle, void *data);
int scePadGetControllerInformation(int handle, void *info);

#define PAD_TYPE_SPECIAL 2
#define CLASS_WHEEL 6
#define ERR_ALREADY_OPEN 0x80920004u
#define DATA_CONNECTED 0x4c
#define IDLE_MS 500 /* no call for this long: the wheel is let go of */

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wake = PTHREAD_COND_INITIALIZER;
static bool started;
static uint64_t wanted_at; /* the last ps5_wheel_menu_buttons, in ms (0: let go of) */
static uint32_t buttons;   /* the pad bits, while connected */

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

static bool wanted(void)
{
    pthread_mutex_lock(&lock);
    const bool w = wanted_at && now_ms() - wanted_at < IDLE_MS;
    pthread_mutex_unlock(&lock);
    return w;
}

/* the wheel's handle, -1 without one; *ours: opened here (closed here too) */
static int open_wheel(bool *ours, bool log)
{
    int ids[4] = {-1, -1, -1, -1};
    if (sceUserServiceGetLoginUserIdList(ids) != 0)
        return -1;
    for (int i = 0; i < 4; i++)
    {
        if (ids[i] == -1)
            continue;
        *ours = true;
        int h = scePadOpen(ids[i], PAD_TYPE_SPECIAL, 0, NULL);
        if ((unsigned)h == ERR_ALREADY_OPEN)
        {
            h = scePadGetHandle(ids[i], PAD_TYPE_SPECIAL, 0);
            *ours = false;
        }
        if (h < 0)
            continue;
        uint8_t info[0x100];
        memset(info, 0, sizeof(info));
        int cls = -1;
        if (scePadGetControllerInformation(h, info) == 0)
            memcpy(&cls, info + 0x10, sizeof(cls));
        if (cls == CLASS_WHEEL)
        {
            SwanStationPS5_log("wheel: steering wheel on handle %d (user %#x), in the menus", h, (unsigned)ids[i]);
            return h;
        }
        if (log)
            SwanStationPS5_log("wheel: special port %d is device class %d, not a wheel", h, cls);
        if (*ours)
            scePadClose(h);
    }
    return -1;
}

/* the DualSense's bits (the wheel's) as the Station's */
static uint32_t pad_bits(uint32_t b)
{
    static const struct { uint32_t ds; int btn; } map[] = {
        {0x4000, BTN_CROSS}, {0x2000, BTN_CIRCLE}, {0x8000, BTN_SQUARE}, {0x1000, BTN_TRIANGLE},
        {0x0010, BTN_UP},    {0x0040, BTN_DOWN},   {0x0080, BTN_LEFT},   {0x0020, BTN_RIGHT},
        {0x0400, BTN_L1},    {0x0800, BTN_R1},     {0x0100, BTN_L2},     {0x0200, BTN_R2},
        {0x0002, BTN_L3},    {0x0004, BTN_R3},     {0x0008, BTN_START},
    };
    uint32_t out = 0;
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++)
        if (b & map[i].ds)
            out |= BIT(map[i].btn);
    return out;
}

static void publish(uint32_t b)
{
    pthread_mutex_lock(&lock);
    buttons = b;
    pthread_mutex_unlock(&lock);
}

static void *run(void *arg)
{
    (void)arg;
    bool logged = false;
    for (;;)
    {
        /* nothing done until a menu wants the wheel */
        pthread_mutex_lock(&lock);
        while (!wanted_at || now_ms() - wanted_at >= IDLE_MS)
        {
            wanted_at = 0; /* (stale: woken by the next call) */
            pthread_cond_wait(&wake, &lock);
        }
        pthread_mutex_unlock(&lock);
        bool ours = false;
        const int h = open_wheel(&ours, !logged);
        logged = true;
        if (h < 0)
        {
            /* looked for again in 5 s, while a menu still wants it */
            for (int i = 0; i < 50 && wanted(); i++)
                usleep(100000);
            continue;
        }
        while (wanted())
        {
            uint8_t data[0x400];
            memset(data, 0, sizeof(data));
            if (scePadReadState(h, data) != 0)
                break;
            uint32_t b = 0;
            if (data[DATA_CONNECTED])
            {
                memcpy(&b, data, sizeof(b));
                b &= 0x7fffffffu; /* set by libScePad after the PS button */
            }
            publish(pad_bits(b));
            usleep(8000);
        }
        publish(0);
        if (ours)
            scePadClose(h);
        SwanStationPS5_log("wheel: let go of (the menus closed)");
    }
    return NULL;
}

uint32_t ps5_wheel_menu_buttons(void)
{
    pthread_mutex_lock(&lock);
    if (!started)
    {
        pthread_t t;
        started = pthread_create(&t, NULL, run, NULL) == 0;
        if (started)
            pthread_detach(t);
    }
    wanted_at = now_ms();
    const uint32_t b = buttons;
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
    return b;
}

void ps5_wheel_release(void)
{
    pthread_mutex_lock(&lock);
    wanted_at = 0;
    buttons = 0;
    pthread_mutex_unlock(&lock);
}

#else

uint32_t ps5_wheel_menu_buttons(void)
{
    return 0;
}

void ps5_wheel_release(void)
{
}

#endif
