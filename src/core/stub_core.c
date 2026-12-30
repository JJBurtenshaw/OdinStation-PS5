/*
 * StubStation - the built-in test core: a libretro core in a few hundred lines, in place of an emulator, so a Station
 * app runs from end to end before a real one is plugged in (STATION_TEST_CORE in the profile: StubStation's, and a new
 * system's until its emulator is in; src/core/host.c calls it as stub_retro_*).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A "game" is any file with the .stub extension (tools/new-station.py --test-games writes a few): its first line is
 * shown as its title, and its bytes give it its colours. Running, it draws a test picture, 320x240 at 60 frames a
 * second in XRGB8888:
 *   - colour bars and a moving stripe (the picture is alive, and frames aren't dropped or doubled),
 *   - each player's 16 buttons, lit while held (the four pads, through the host's button mapping),
 *   - a square moved by player 1's D-pad (its place is in the save state: save, move, load, it jumps back),
 *   - the frame counter, and a save counter kept in the save RAM (Circle adds one: the .sav file and the Saves screen),
 * and plays a tone while Cross is held (the sound path), its pitch from the square's height.
 *
 * A line "fps=<rate>" in the file runs the game at that rate instead (24 to 240: 50, 59.94, 60.0988, 120...) and draws
 * the pacing test under the rest: a bar sweeping across at a steady speed (it judders where frames are late, doubled
 * or dropped) and eight boxes lit one a frame in turn (a skipped or repeated frame shows as two lit, or a gap). The
 * Frame Pacing test games (systems/stub/test-games) are these, for 120 Hz and VRR.
 *
 * With Settings > Controls > Split screen, each player has their own part of the picture instead, with their buttons and
 * their square: what the setting gave, Auto's count of controllers included, seen without an emulator that links.
 *
 * Only the C library and libretro.h: it is also the smallest example of what the host asks of a core.
 */
#include "../SwanStationPS5.h"

#if defined(STATION_TEST_CORE)

#include "libretro.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W 320
#define H 240
#define RATE 48000
#define FPS 60
#define SAVE_RAM_SIZE 2048
#define STATE_MAGIC 0x53545542u /* "STUB" */
#define STATE_VERSION 1

static retro_environment_t environ_cb;
static retro_video_refresh_t video_cb;
static retro_audio_sample_t audio_cb;
static retro_audio_sample_batch_t audio_batch_cb;
static retro_input_poll_t input_poll_cb;
static retro_input_state_t input_state_cb;

static uint32_t frame[W * H];
static int16_t sound[(RATE / 24 + 2) * 2];
static double fps = FPS;  /* the game's rate ("fps=" in its file) */
static bool pacing;       /* it has one: the pacing test is drawn */
static char title[48];
static uint32_t seed; /* from the game file's bytes: its colours */
static bool loaded;
static int split = 1;            /* the players on a split screen (Settings > Controls > Split screen), 1 for none */
static int split_x[4], split_y[4]; /* each one's square, in their part of it */

/* What a save state keeps */
static struct
{
    uint32_t magic, version;
    uint32_t frames;
    int32_t x, y;      /* the square */
    float phase;       /* the tone's */
    uint8_t circle_was; /* Circle's last frame: a press counts once */
} st;

/* The save RAM: a counter and a note, as a game's battery save would hold them */
static uint8_t save_ram[SAVE_RAM_SIZE];

/* ------------------------------------------------------------------------------------------------ a small font */

/* 5x7 glyphs, a row a byte (the 5 low bits, left to right), for ' ' to 'Z' */
static const uint8_t FONT[][7] = {
    {0, 0, 0, 0, 0, 0, 0},                          /* space */
    {4, 4, 4, 4, 4, 0, 4},                          /* ! */
    {10, 10, 0, 0, 0, 0, 0},                        /* " */
    {10, 31, 10, 10, 10, 31, 10},                   /* # */
    {4, 15, 20, 14, 5, 30, 4},                      /* $ */
    {24, 25, 2, 4, 8, 19, 3},                       /* % */
    {12, 18, 20, 8, 21, 18, 13},                    /* & */
    {4, 4, 0, 0, 0, 0, 0},                          /* ' */
    {2, 4, 8, 8, 8, 4, 2},                          /* ( */
    {8, 4, 2, 2, 2, 4, 8},                          /* ) */
    {0, 4, 21, 14, 21, 4, 0},                       /* * */
    {0, 4, 4, 31, 4, 4, 0},                         /* + */
    {0, 0, 0, 0, 12, 4, 8},                         /* , */
    {0, 0, 0, 31, 0, 0, 0},                         /* - */
    {0, 0, 0, 0, 0, 12, 12},                        /* . */
    {0, 1, 2, 4, 8, 16, 0},                         /* / */
    {14, 17, 19, 21, 25, 17, 14},                   /* 0 */
    {4, 12, 4, 4, 4, 4, 14},                        /* 1 */
    {14, 17, 1, 2, 4, 8, 31},                       /* 2 */
    {31, 2, 4, 2, 1, 17, 14},                       /* 3 */
    {2, 6, 10, 18, 31, 2, 2},                       /* 4 */
    {31, 16, 30, 1, 1, 17, 14},                     /* 5 */
    {6, 8, 16, 30, 17, 17, 14},                     /* 6 */
    {31, 1, 2, 4, 8, 8, 8},                         /* 7 */
    {14, 17, 17, 14, 17, 17, 14},                   /* 8 */
    {14, 17, 17, 15, 1, 2, 12},                     /* 9 */
    {0, 12, 12, 0, 12, 12, 0},                      /* : */
    {0, 12, 12, 0, 12, 4, 8},                       /* ; */
    {2, 4, 8, 16, 8, 4, 2},                         /* < */
    {0, 0, 31, 0, 31, 0, 0},                        /* = */
    {8, 4, 2, 1, 2, 4, 8},                          /* > */
    {14, 17, 1, 2, 4, 0, 4},                        /* ? */
    {14, 17, 1, 13, 21, 21, 14},                    /* @ */
    {14, 17, 17, 17, 31, 17, 17},                   /* A */
    {30, 17, 17, 30, 17, 17, 30},                   /* B */
    {14, 17, 16, 16, 16, 17, 14},                   /* C */
    {28, 18, 17, 17, 17, 18, 28},                   /* D */
    {31, 16, 16, 30, 16, 16, 31},                   /* E */
    {31, 16, 16, 30, 16, 16, 16},                   /* F */
    {14, 17, 16, 23, 17, 17, 15},                   /* G */
    {17, 17, 17, 31, 17, 17, 17},                   /* H */
    {14, 4, 4, 4, 4, 4, 14},                        /* I */
    {7, 2, 2, 2, 2, 18, 12},                        /* J */
    {17, 18, 20, 24, 20, 18, 17},                   /* K */
    {16, 16, 16, 16, 16, 16, 31},                   /* L */
    {17, 27, 21, 21, 17, 17, 17},                   /* M */
    {17, 17, 25, 21, 19, 17, 17},                   /* N */
    {14, 17, 17, 17, 17, 17, 14},                   /* O */
    {30, 17, 17, 30, 16, 16, 16},                   /* P */
    {14, 17, 17, 17, 21, 18, 13},                   /* Q */
    {30, 17, 17, 30, 20, 18, 17},                   /* R */
    {15, 16, 16, 14, 1, 1, 30},                     /* S */
    {31, 4, 4, 4, 4, 4, 4},                         /* T */
    {17, 17, 17, 17, 17, 17, 14},                   /* U */
    {17, 17, 17, 17, 17, 10, 4},                    /* V */
    {17, 17, 17, 21, 21, 21, 10},                   /* W */
    {17, 17, 10, 4, 10, 17, 17},                    /* X */
    {17, 17, 17, 10, 4, 4, 4},                      /* Y */
    {31, 1, 2, 4, 8, 16, 31},                       /* Z */
};

static void put(int x, int y, uint32_t c)
{
    if (x >= 0 && x < W && y >= 0 && y < H)
        frame[y * W + x] = c;
}

static void rect(int x, int y, int w, int h, uint32_t c)
{
    for (int j = y; j < y + h; ++j)
        for (int i = x; i < x + w; ++i)
            put(i, j, c);
}

/* Text, upper case (lower case is shown as upper; what the font lacks, as '?'), `scale` pixels a font pixel */
static void text(int x, int y, int scale, uint32_t c, const char *s)
{
    for (; *s; ++s, x += 6 * scale)
    {
        int ch = (unsigned char)*s;
        if (ch >= 'a' && ch <= 'z')
            ch -= 32;
        if (ch < ' ' || ch > 'Z')
            ch = '?';
        const uint8_t *g = FONT[ch - ' '];
        for (int row = 0; row < 7; ++row)
            for (int col = 0; col < 5; ++col)
                if (g[row] & (16 >> col))
                    rect(x + col * scale, y + row * scale, scale, scale, c);
    }
}

static uint32_t rgb(unsigned r, unsigned g, unsigned b)
{
    return (r & 255u) << 16 | (g & 255u) << 8 | (b & 255u);
}

/* ------------------------------------------------------------------------------------------------ libretro */

void stub_retro_set_environment(retro_environment_t cb)
{
    environ_cb = cb;
}
void stub_retro_set_video_refresh(retro_video_refresh_t cb)
{
    video_cb = cb;
}
void stub_retro_set_audio_sample(retro_audio_sample_t cb)
{
    audio_cb = cb;
}
void stub_retro_set_audio_sample_batch(retro_audio_sample_batch_t cb)
{
    audio_batch_cb = cb;
}
void stub_retro_set_input_poll(retro_input_poll_t cb)
{
    input_poll_cb = cb;
}
void stub_retro_set_input_state(retro_input_state_t cb)
{
    input_state_cb = cb;
}

void stub_retro_init(void)
{
}

void stub_retro_deinit(void)
{
}

void stub_retro_reset(void)
{
    st.frames = 0;
    st.x = W / 2 - 8;
    st.y = 150;
}

bool stub_retro_load_game(const struct retro_game_info *game)
{
    if (!game || !game->path)
        return false;
    enum retro_pixel_format format = RETRO_PIXEL_FORMAT_XRGB8888;
    if (environ_cb && !environ_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &format))
        return false;
    FILE *f = fopen(game->path, "rb");
    if (!f)
        return false;
    uint8_t buf[4096];
    size_t n = fread(buf, 1, sizeof(buf), f);
    fclose(f);
    /* its first line is its title; its bytes, its colours (FNV-1a) */
    size_t t = 0;
    while (t < n && t + 1 < sizeof(title) && buf[t] != '\n' && buf[t] != '\r')
    {
        title[t] = (char)buf[t];
        ++t;
    }
    title[t] = '\0';
    if (!title[0])
    {
        const char *base = strrchr(game->path, '/');
        snprintf(title, sizeof(title), "%s", base ? base + 1 : game->path);
    }
    seed = 2166136261u;
    for (size_t i = 0; i < n; ++i)
        seed = (seed ^ buf[i]) * 16777619u;
    /* its frame rate, when a line says "fps=..." */
    fps = FPS;
    pacing = false;
    {
        char text_[4097];
        memcpy(text_, buf, n);
        text_[n] = '\0';
        const char *at = strstr(text_, "fps=");
        double v = at ? atof(at + 4) : 0.0;
        if (v >= 24.0 && v <= 240.0)
        {
            fps = v;
            pacing = true;
        }
    }
    memset(&st, 0, sizeof(st));
    st.magic = STATE_MAGIC;
    st.version = STATE_VERSION;
    stub_retro_reset();
    loaded = true;
    return true;
}

void stub_retro_unload_game(void)
{
    loaded = false;
}

void stub_retro_get_system_av_info(struct retro_system_av_info *info)
{
    memset(info, 0, sizeof(*info));
    info->geometry.base_width = info->geometry.max_width = W;
    info->geometry.base_height = info->geometry.max_height = H;
    info->geometry.aspect_ratio = 4.0f / 3.0f;
    info->timing.fps = fps;
    info->timing.sample_rate = RATE;
}

void stub_retro_set_controller_port_device(unsigned port, unsigned device)
{
    (void)port;
    (void)device; /* every port is a RetroPad */
}

/* The split screen for the next game: each player's own part of the picture, 2 side by side, 3 or 4 in the corners */
void stub_split_screen(int players)
{
    split = players < 1 ? 1 : players > 4 ? 4 : players;
    for (int p = 0; p < 4; ++p)
    {
        split_x[p] = W / 4 - 8;
        split_y[p] = 80;
    }
}

/* Each player's part: their number, their 16 buttons, and a square their D-pad moves */
static void draw_split(const uint16_t held[4])
{
    static const uint32_t COLOURS[4] = {0x4080ff, 0xff5040, 0x40c060, 0xff70c0}; /* the light bar's, by player */
    const int w = W / 2, h = split > 2 ? H / 2 : H;
    memset(frame, 0, sizeof(frame));
    for (int p = 0; p < split; ++p)
    {
        const int x = p % 2 * w, y = p / 2 * h;
        const uint32_t c = COLOURS[p];
        rect(x + 1, y + 1, w - 2, h - 2, (c >> 2) & 0x3f3f3f);
        char line[16];
        snprintf(line, sizeof(line), "PLAYER %d", p + 1);
        text(x + 8, y + 8, 2, 0xffffff, line);
        for (int b = 0; b < 16; ++b)
            rect(x + 8 + b % 8 * 18, y + 30 + b / 8 * 12, 14, 9, (held[p] >> b) & 1 ? 0xffd040 : 0x303040);
        split_x[p] += ((held[p] >> RETRO_DEVICE_ID_JOYPAD_RIGHT) & 1) - ((held[p] >> RETRO_DEVICE_ID_JOYPAD_LEFT) & 1);
        split_y[p] += ((held[p] >> RETRO_DEVICE_ID_JOYPAD_DOWN) & 1) - ((held[p] >> RETRO_DEVICE_ID_JOYPAD_UP) & 1);
        split_x[p] = split_x[p] < 1 ? 1 : split_x[p] > w - 17 ? w - 17 : split_x[p];
        split_y[p] = split_y[p] < 56 ? 56 : split_y[p] > h - 17 ? h - 17 : split_y[p];
        rect(x + split_x[p], y + split_y[p], 16, 16, c);
    }
}

void stub_retro_run(void)
{
    if (!loaded)
        return;
    if (input_poll_cb)
        input_poll_cb();
    uint16_t held[4] = {0};
    for (unsigned port = 0; port < 4; ++port)
        for (unsigned id = 0; id < 16; ++id)
            if (input_state_cb && input_state_cb(port, RETRO_DEVICE_JOYPAD, 0, id))
                held[port] |= (uint16_t)(1u << id);

    /* player 1: the D-pad moves the square; Circle (RetroPad A) counts a save in the save RAM */
    const uint16_t p1 = held[0];
    st.x += ((p1 >> RETRO_DEVICE_ID_JOYPAD_RIGHT) & 1) - ((p1 >> RETRO_DEVICE_ID_JOYPAD_LEFT) & 1);
    st.y += ((p1 >> RETRO_DEVICE_ID_JOYPAD_DOWN) & 1) - ((p1 >> RETRO_DEVICE_ID_JOYPAD_UP) & 1);
    st.x = st.x < 0 ? 0 : st.x > W - 16 ? W - 16 : st.x;
    st.y = st.y < 112 ? 112 : st.y > H - 16 ? H - 16 : st.y;
    const uint8_t circle = (p1 >> RETRO_DEVICE_ID_JOYPAD_A) & 1;
    if (circle && !st.circle_was)
    {
        uint32_t count;
        memcpy(&count, save_ram, sizeof(count));
        ++count;
        memcpy(save_ram, &count, sizeof(count));
        snprintf((char *)save_ram + 8, 40, "STUBSTATION SAVE %u", (unsigned)count);
    }
    st.circle_was = circle;

    /* the picture: the game's colours behind, colour bars, a moving stripe */
    const uint32_t base = rgb(seed >> 16, seed >> 8, seed);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            frame[y * W + x] = rgb(((base >> 16) & 255) * y / (H * 3), ((base >> 8) & 255) * y / (H * 3),
                                   (base & 255) * y / (H * 3) + 24);
    static const uint32_t BARS[8] = {0xffffff, 0xffff00, 0x00ffff, 0x00ff00, 0xff00ff, 0xff0000, 0x0000ff, 0x000000};
    for (int i = 0; i < 8; ++i)
        rect(i * (W / 8), 0, W / 8, 16, BARS[i]);
    rect((int)(st.frames * 2 % W), 16, 4, 4, 0xffffff);

    text(8, 26, 2, 0xffffff, title);
    char line[64];
    uint32_t count;
    memcpy(&count, save_ram, sizeof(count));
    snprintf(line, sizeof(line), "FRAME %u  SAVES %u", (unsigned)st.frames, (unsigned)count);
    text(8, 46, 1, 0xd0d0d0, line);

    /* each player's buttons, in the RetroPad's order (B is Cross, Y Square, A Circle, X Triangle) */
    static const char *const NAMES[16] = {"B", "Y", "SL", "ST", "U", "D", "L", "R",
                                          "A", "X", "L1", "R1", "L2", "R2", "L3", "R3"};
    for (int b = 0; b < 16; ++b)
        text(26 + b * 18 + (NAMES[b][1] ? 1 : 4), 58, 1, 0x9090a0, NAMES[b]);
    for (int p = 0; p < 4; ++p)
    {
        const int y = 68 + p * 11;
        snprintf(line, sizeof(line), "P%d", p + 1);
        text(8, y + 1, 1, 0xb0b0b0, line);
        for (int b = 0; b < 16; ++b)
            rect(26 + b * 18, y, 14, 9, (held[p] >> b) & 1 ? 0xffd040 : 0x303040);
    }

    /* the square, and its trail line */
    rect(0, st.y + 7, W, 1, 0x404060);
    rect(st.x, st.y, 16, 16, (p1 >> RETRO_DEVICE_ID_JOYPAD_B) & 1 ? 0xff6040 : 0x40c0ff);
    if (pacing)
    {
        /* the pacing test: the rate, a bar sweeping at a steady speed, eight boxes lit one a frame */
        rect(0, 176, W, 64, 0x101018);
        snprintf(line, sizeof(line), "%.4f FPS", fps);
        text(8, 180, 2, 0xffd040, line);
        const int speed = fps > 90.0 ? 2 : 4; /* the same speed on screen at 60 and 120: 240 pixels a second */
        rect((int)(st.frames * (uint32_t)speed % (W - 8)), 200, 8, 20, 0xffffff);
        for (int b = 0; b < 8; ++b)
            rect(8 + b * 38, 226, 30, 10, (int)(st.frames % 8) == b ? 0x40ff80 : 0x283030);
    }
    if (split > 1)
        draw_split(held); /* (in place of all that) */
    if (video_cb)
        video_cb(frame, W, H, W * sizeof(uint32_t));

    /* the sound: a tone while Cross (RetroPad B) is held, higher with the square higher */
    /* this frame's share of the sound: whole samples, the remainder carried, so any rate keeps exact time */
    static double carry;
    const double want = (double)RATE / fps + carry;
    int samples = (int)want;
    carry = want - samples;
    if (samples > RATE / 24)
        samples = RATE / 24;
    const bool tone = (p1 >> RETRO_DEVICE_ID_JOYPAD_B) & 1;
    const float freq = 220.0f + (float)(H - st.y) * 3.0f;
    for (int i = 0; i < samples; ++i)
    {
        int16_t v = 0;
        if (tone)
        {
            v = (int16_t)(sinf(st.phase) * 6000.0f);
            st.phase += 2.0f * 3.14159265f * freq / RATE;
            if (st.phase > 2.0f * 3.14159265f)
                st.phase -= 2.0f * 3.14159265f;
        }
        sound[i * 2] = sound[i * 2 + 1] = v;
    }
    if (audio_batch_cb)
        audio_batch_cb(sound, (size_t)samples);
    else if (audio_cb)
        for (int i = 0; i < samples; ++i)
            audio_cb(sound[i * 2], sound[i * 2 + 1]);
    ++st.frames;
}

size_t stub_retro_serialize_size(void)
{
    return sizeof(st);
}

bool stub_retro_serialize(void *data, size_t size)
{
    if (size < sizeof(st))
        return false;
    memcpy(data, &st, sizeof(st));
    return true;
}

/* A state at least as long as ours, with its magic and version (the host may hand one padded with room to spare) */
bool stub_retro_unserialize(const void *data, size_t size)
{
    if (size < sizeof(st))
        return false;
    uint32_t head[2];
    memcpy(head, data, sizeof(head));
    if (head[0] != STATE_MAGIC || head[1] != STATE_VERSION)
        return false;
    memcpy(&st, data, sizeof(st));
    return true;
}

void *stub_retro_get_memory_data(unsigned id)
{
    return id == RETRO_MEMORY_SAVE_RAM ? save_ram : NULL;
}

size_t stub_retro_get_memory_size(unsigned id)
{
    return id == RETRO_MEMORY_SAVE_RAM ? sizeof(save_ram) : 0;
}

void stub_retro_cheat_reset(void)
{
}

void stub_retro_cheat_set(unsigned index, bool enabled, const char *code)
{
    (void)index;
    (void)enabled;
    (void)code;
}

#endif /* STATION_TEST_CORE */
