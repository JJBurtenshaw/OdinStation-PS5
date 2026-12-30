/*
 * A USB keyboard for the games that are typed (NaomiStation: The Typing of the Dead, Lupin the Typing, La Keyboard),
 * STATION_KEYBOARD. On the PS5 through libSceKeyboard, loaded as the app runs: one that imports it doesn't launch at all
 * (src/platform/ps5_shims.c, tools/check-imports.py). Until that library gives a key the keyboard is read over USB too
 * (ps5_keyboard_usb.c). Elsewhere it is SDL's keyboard. Keys are USB HID usages (keyboard page), as all of them give.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "../SwanStationPS5.h"
#if defined(STATION_KEYBOARD)
#include "platform.h"

#include <SDL.h>
#include <string.h>

#define HID_MODIFIERS 0xE0 /* left Control, Shift, Alt, GUI, then the right ones: a bit each in the state's modifiers */

static bool wanted; /* plat_keyboard_open to plat_keyboard_close */

#if defined(__PROSPERO__)
#include "ps5_keyboard_usb.h"

#include <stdint.h>
#include <stdio.h>
#include <unistd.h>

const char *sceKernelGetFsSandboxRandomWord(void);
int sceKernelLoadStartModule(const char *path, size_t argc, const void *argv, uint32_t flags, void *opt, int *res);
int sceKernelDlsym(int handle, const char *name, void **addr);
int sceUserServiceGetForegroundUser(int *user);

/* What sceKeyboardReadState fills in, as far as SDL's PS5 port reads it (it gives it 2 KB) */
typedef union
{
    struct
    {
        uint8_t unknown[16];
        uint8_t connected;
        uint8_t unknown2[11];
        uint32_t modifiers;
        uint16_t keys[16]; /* the keys held, 0 for none */
    } s;
    uint8_t size[2048];
} KeyboardState;
_Static_assert(offsetof(KeyboardState, s.connected) == 0x10, "libSceKeyboard's connected");
_Static_assert(offsetof(KeyboardState, s.modifiers) == 0x1C, "libSceKeyboard's modifiers");
_Static_assert(offsetof(KeyboardState, s.keys) == 0x20, "libSceKeyboard's keys");

static int (*kb_init)(void);
static int (*kb_open)(int user, int type, int index, void *param);
static int (*kb_close)(int handle);
static int (*kb_read)(int handle, void *state);

static bool load_tried, module_ready;
static bool module_gave, usb_gave; /* a key came from the library, over USB */
static int handle = -1;
static int last_open_rc = 1, last_read_rc = 1, last_connected = -1; /* logged when they change */
static uint64_t next_open_us;

/* The library is only loaded from the sandbox's folder (from the console's own: 0x80020063, on the console), and that
 * is out of reach once the storage is unlocked: so it is loaded before, at every start, and used only by a typing game.
 * A start that ended in it (the marker left behind) isn't tried again. */
#define PRELOAD_MARKER "/download0/keyboard-loading"
static int preloaded = -1, preload_res;
static bool preload_tried, preload_skipped;

void plat_keyboard_preload(void)
{
    if (access(PRELOAD_MARKER, F_OK) == 0)
    {
        preload_skipped = true;
        return;
    }
    FILE *f = fopen(PRELOAD_MARKER, "w");
    if (!f)
        return; /* nothing would tell the next start of a crash */
    fclose(f);
    char path[160];
    snprintf(path, sizeof(path), "/%s/common/lib/libSceKeyboard.sprx", sceKernelGetFsSandboxRandomWord());
    preload_tried = true;
    preloaded = sceKernelLoadStartModule(path, 0, NULL, 0, NULL, &preload_res);
    remove(PRELOAD_MARKER);
}

static bool load_module(void)
{
    if (load_tried)
        return module_ready;
    load_tried = true;
    SwanStationPS5_log("keyboard: load before the unlock: %s 0x%08x (res 0x%08x)",
                       preload_skipped ? "skipped, a start ended in it" : preload_tried ? "tried" : "not tried",
                       (unsigned)preloaded, (unsigned)preload_res);
    static const char *const PATHS[] = {"/system/common/lib/libSceKeyboard.sprx", "/system/priv/lib/libSceKeyboard.sprx",
                                        "/system_ex/common_ex/lib/libSceKeyboard.sprx",
                                        "/%s/common/lib/libSceKeyboard.sprx"};
    int module = preloaded;
    for (size_t i = 0; i < sizeof(PATHS) / sizeof(PATHS[0]) && module < 0; ++i)
    {
        char path[160];
        if (PATHS[i][1] == '%')
            snprintf(path, sizeof(path), "/%s%s", sceKernelGetFsSandboxRandomWord(), PATHS[i] + 3);
        else
            snprintf(path, sizeof(path), "%s", PATHS[i]);
        int res = 0;
        module = sceKernelLoadStartModule(path, 0, NULL, 0, NULL, &res);
        SwanStationPS5_log("keyboard: load %s: 0x%08x (res 0x%08x)", path, (unsigned)module, (unsigned)res);
    }
    if (module < 0)
        return false;
    const struct
    {
        const char *name;
        void **to;
    } FUNCTIONS[] = {{"sceKeyboardInit", (void **)&kb_init},
                     {"sceKeyboardOpen", (void **)&kb_open},
                     {"sceKeyboardClose", (void **)&kb_close},
                     {"sceKeyboardReadState", (void **)&kb_read}};
    for (size_t i = 0; i < sizeof(FUNCTIONS) / sizeof(FUNCTIONS[0]); ++i)
    {
        const int rc = sceKernelDlsym(module, FUNCTIONS[i].name, FUNCTIONS[i].to);
        if (rc != 0 || !*FUNCTIONS[i].to)
        {
            SwanStationPS5_log("keyboard: no %s: 0x%08x", FUNCTIONS[i].name, (unsigned)rc);
            return false;
        }
    }
    const int rc = kb_init();
    SwanStationPS5_log("keyboard: sceKeyboardInit: 0x%08x", (unsigned)rc);
    module_ready = rc >= 0;
    return module_ready;
}

/* the keyboard opened, tried again every 2 s (it may be plugged in later) */
static bool open_keyboard(void)
{
    if (handle >= 0)
        return true;
    const uint64_t now = plat_ticks_us();
    if (now < next_open_us)
        return false;
    next_open_us = now + 2000000;
    int user = -1;
    uint8_t param[16] = {0};
    int rc = sceUserServiceGetForegroundUser(&user);
    if (rc == 0)
        rc = kb_open(user, 0, 0, param);
    if (rc != last_open_rc)
        SwanStationPS5_log("keyboard: sceKeyboardOpen: 0x%08x", (unsigned)rc);
    last_open_rc = rc;
    handle = rc >= 0 ? rc : -1;
    return handle >= 0;
}

bool plat_keyboard_open(void)
{
    const bool usb = keyboard_usb_start();
    wanted = load_module() || usb;
    module_gave = usb_gave = false;
    next_open_us = 0;
    last_open_rc = last_read_rc = 1;
    last_connected = -1;
    return wanted;
}

void plat_keyboard_close(void)
{
    if (handle >= 0)
        kb_close(handle);
    handle = -1;
    keyboard_usb_stop();
    wanted = false;
}

static bool any_key(const uint8_t held[256])
{
    for (int i = 0; i < 256; ++i)
        if (held[i])
            return true;
    return false;
}

static bool module_read(uint8_t held[256])
{
    if (!module_ready || !open_keyboard())
        return false;
    static KeyboardState state;
    memset(&state, 0, sizeof(state));
    const int rc = kb_read(handle, &state);
    if (rc != last_read_rc || (rc == 0 && state.s.connected != last_connected))
        SwanStationPS5_log("keyboard: sceKeyboardReadState: 0x%08x, connected %d", (unsigned)rc, state.s.connected);
    last_read_rc = rc;
    last_connected = state.s.connected;
    if (rc != 0 || !state.s.connected)
        return false;
    for (int i = 0; i < 8; ++i)
        held[HID_MODIFIERS + i] = (uint8_t)(state.s.modifiers >> i & 1u);
    for (size_t i = 0; i < sizeof(state.s.keys) / sizeof(state.s.keys[0]); ++i)
        if (state.s.keys[i] > 3 && state.s.keys[i] < 256) /* (1 to 3: too many keys held, and errors) */
            held[state.s.keys[i]] = 1;
    return true;
}

bool plat_keyboard_read(uint8_t held[256])
{
    memset(held, 0, 256);
    if (!wanted)
        return false;
    /* the library's keys once it has given one; until then those read over USB, if any */
    const bool module = module_read(held);
    if (!module_gave && any_key(held))
    {
        module_gave = true;
        SwanStationPS5_log("keyboard: keys come from libSceKeyboard.sprx");
        keyboard_usb_stop();
    }
    if (module_gave)
        return module;
    const bool usb = keyboard_usb_read(held);
    if (!usb_gave && any_key(held))
    {
        usb_gave = true;
        SwanStationPS5_log("keyboard: keys come over USB");
    }
    return module || usb;
}

#else

void plat_keyboard_preload(void)
{
}

bool plat_keyboard_open(void)
{
    wanted = true;
    return true;
}

void plat_keyboard_close(void)
{
    wanted = false;
}

bool plat_keyboard_read(uint8_t held[256])
{
    memset(held, 0, 256);
    if (!wanted)
        return false;
    int count = 0;
    const Uint8 *keys = SDL_GetKeyboardState(&count);
    for (int i = 4; keys && i < 256 && i < count; ++i)
        held[i] = keys[i] ? 1 : 0;
    return keys != NULL;
}
#endif

bool plat_keyboard_wanted(void)
{
    return wanted;
}
#endif
