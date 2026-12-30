/*
 * SwanStationPS5 - platform layer (SDL2 on both PS5 and desktop).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef SwanStationPS5_PLATFORM_H
#define SwanStationPS5_PLATFORM_H

#include "../SwanStationPS5.h"

bool plat_init(void);
const char *plat_init_error(void); /* "SDL window failed: <reason>" after plat_init fails */
/* How frames reach the screen, for the log (plat_init runs before the log opens). */
const char *plat_screen_info(void);
const char *plat_screen_mode(void); /* the output mode in use, "3840x2160 @ 59.94 Hz"; "" when unknown */
void plat_shutdown(void);
void plat_release(void);

/* PS5: asks the HEN to let SwanStationPS5 list /data. Call before plat_init, while the
 * process is single-threaded. Returns false (with the reason) when SwanStationPS5 stays
 * sandboxed: files still open and save, but folders can't be listed, so the
 * library comes from the index the sync tool writes. Desktop: always true. */
bool plat_prepare_storage(char *error, size_t size);
/* "sandboxed read ok, write no, list no": measured before unlocking (PS5). */
const char *plat_sandbox_probe(void);
/* Settings > System > Unlock /data with etaHEN (PS5); takes effect next launch. */
bool plat_unlock_disabled(void);
void plat_set_unlock_disabled(bool disabled);
void plat_default_root(char *out, size_t size);

/* Reads controllers. `quit` is set when the desktop window is closed. */
void plat_poll(PadState pads[SwanStationPS5_MAX_PADS], bool *quit);
void plat_rumble(int port, uint16_t strong, uint16_t weak);
/* The controller's light bar, 0xRRGGBB (ignored where unsupported). */
void plat_set_lightbar(int port, uint32_t rgb);
/* Players: order[player] is the controller that plays it. Ports everywhere
 * (plat_poll, rumble, light bar, triggers) are players. */
void plat_set_player_order(const int order[SwanStationPS5_MAX_PADS]);
void plat_player_order(int order[SwanStationPS5_MAX_PADS]);
/* Split screen's Auto: how many controllers are switched on (PadState.connected is set for every signed-in user on the PS5,
 * even with their controller off), those put first in the players' order until plat_split_pads_end */
int plat_split_pads(void);
void plat_split_pads_end(void);
#if defined(STATION_KEYBOARD)
/* A USB keyboard, for a game that is typed (src/platform/ps5_keyboard.c): opened as the game starts (false when the
 * console doesn't let it), read each frame (held[usage] 1 for each key down, by its USB HID usage; false with none
 * plugged in), closed as the game ends. */
void plat_keyboard_preload(void); /* before the storage is unlocked: the console's library loaded */
bool plat_keyboard_open(void);
bool plat_keyboard_read(uint8_t held[256]);
void plat_keyboard_close(void);
bool plat_keyboard_wanted(void); /* open: its keys aren't the controller's (PC) */
#endif
#if defined(STATION_WHEEL)
/* A steering wheel (a Logitech G29) as player 1's, for the driving games (src/platform/ps5_wheel_game.c;
 * nothing on a PC). Started as such a game starts, or again with other settings while it runs: the steering's lock to
 * lock in degrees, the force feedback's strength (0 off, 100 full), its push turned round. Stopped as the game ends,
 * before the app closes or starts again (it waits, half a second at most, until the motor is let go of). */
void plat_wheel_start(int degrees, int force_percent, bool invert);
void plat_wheel_stop(void);
/* steer -32768 (left) to 32767, the pedals 0 to 65535; false with no wheel. Its buttons (BTN_* bits) are also in
 * player 1's pad (plat_poll). */
bool plat_wheel_read(int *steer, int *gas, int *brake);
uint32_t plat_wheel_buttons(void);
bool plat_wheel_active(void); /* started: the menus' reader (ps5_wheel.h) leaves the wheel to this one */
/* The red dial since the last call: clicks (+ clockwise), and presses let go. Asked each frame in play; what it did
 * while not asked (a menu was up) is dropped. */
void plat_wheel_dial(int *steps, int *presses);
/* The game's force, sent each frame: whether it runs the wheel's motor, a spring (0..32767) to a centre (-32768 left to
 * 32767), a damper (0..32767), a push (-32768 left to 32767 right), a shake (0..32767) and its period in ms. With none
 * sent for a quarter of a second (a menu over the game) the wheel rests. */
void plat_wheel_force(bool on, int spring, int center, int damper, int push, int shake, int shake_period);
/* The most the spring and the damper may pull, however far or fast the wheel turns, 0 to 255 (all of it, until set) */
void plat_wheel_force_most(int spring, int damper);
#endif
const char *plat_pad_name(int port); /* the PS5 user holding it, or the controller's name */
/* DualSense extras; nothing happens where they aren't supported */
int plat_pad_user(int port); /* the PS5 user signed in on it, -1 none */
void plat_pad_motion(bool on); /* PadState.quat and gyro while on */
#if defined(STATION_NAOMI)
/* The controllers' speakers (ps5_pad_speaker.c), asked for each frame they are wanted, and a maraca's rattle from
 * one, strength 0..1 */
void plat_pad_speakers(bool on);
void plat_pad_rattle(int port, float strength);
#endif
void plat_pad_touch(bool on);  /* PadState.touching / touch_x / touch_y while on */
typedef struct
{
    uint8_t mode;     /* TRIGGER_* (Sony's trigger effect modes) */
    uint8_t data[11]; /* feedback: position 0-9, strength 0-8; weapon: start 2-7, end, strength;
                         vibration: position, amplitude 0-8, frequency Hz; slope: start, end,
                         start strength 1-8, end strength 1-8; steps: strength 0-8 for each of
                         10 zones; steps vibration: frequency Hz, then amplitude 0-8 per zone */
} PlatTrigger;
enum
{
    TRIGGER_OFF = 0,
    TRIGGER_FEEDBACK = 1,
    TRIGGER_WEAPON = 2,
    TRIGGER_VIBRATION = 3
};
void plat_pad_triggers(int port, PlatTrigger l2, PlatTrigger r2);
int plat_pad_battery(int port); /* 0..100, -1 when unknown */
#if defined(STATION_ODIN)
/* A Logitech G29 (odin_wheel.c; never connected on a PC). It is looked for only while active: in the
 * games that take it, and in the menus */
typedef struct
{
    bool connected;
    int16_t steer;       /* -32767 (full left) to 32767, over the rotation set */
    uint16_t gas, brake; /* 0 to 65535 */
    uint32_t buttons;    /* BIT(BTN_*): the paddles L1 and R1, the rim's L2 and R2; not the pedals */
} PlatWheel;
void plat_wheel_active(bool on, bool motor); /* motor: a game drives it, not only a menu */
void plat_wheel_settings(int degrees, int force_percent, bool force_reversed); /* lock to lock; 0 %: a light spring only */
bool plat_wheel_read(PlatWheel *out); /* false when there's none */
/* The red dial since the last call: its clicks (clockwise positive), and the presses let go */
void plat_wheel_dial(int *clicks, int *presses);
/* Its motor, told each frame (it rests when nothing is said for a quarter of a second): the force -1000 to 1000, right
 * positive; a shake 0 to 1000; the centring spring 0 to 100 %, -1 a light one */
void plat_wheel_feel(int force, int shake, int spring);
void plat_wheel_release(void); /* the app closes: the motor let go of first, half a second at most */
#endif
/* The game picture's colours: Settings brightness (0..3, 1 normal), colour (0..5),
 * and sharpening (0..2). */
void plat_set_colour(int brightness, int colour, int sharpen);
void plat_set_fsr(bool on); /* FSR 1 before the shader (Vulkan) */
double plat_framegen_hz(void); /* the display's rate while frames are being generated, else 0 */
int plat_framegen_times(void); /* the frames shown for each of the game's while frames are being generated, else 0 */
void plat_set_framegen(int generated, double core_hz, double speed, bool nominal); /* frame interpolation (Vulkan) */
void plat_want_high_refresh(bool on);
/* When the presents really reached the screen (PS5, VK_KHR_present_wait): over the last 2 s, the median and the
 * shortest time between two (ms), how many, and the window's number (counting up). With VRR they follow the presents;
 * at a fixed refresh they land on its vblanks. False while there's none (or no such thing). */
bool plat_present_stats(double *median_ms, double *min_ms, int *count, unsigned *window); /* before plat_init: the 120 Hz mode */
bool plat_gpu_ui_active(void); /* the shelf and the menus are drawn by the GPU (always, once the GPU layer opens) */
bool plat_set_output(int resolution); /* 0 1080p, 1 1440p, 2 4K, at once (the GPU interface only); false when it can't be done */
void plat_want_output(int resolution); /* before plat_init: 0 1080p, 1 1440p, 2 4K (with the GPU interface; 1080p when the TV lacks it) */
#if defined(SwanStationPS5_DESKTOP)
void plat_want_fps_limit(double hz); /* PC: at most this many presents a second (0: no limit); the game's own rate while it runs */
#endif
float plat_ui_scale(void); /* how many real pixels the interface has per 1080p one (PC: follows the window; 1 elsewhere) */
/* The console's time of day as the user set it up ("21:42" or "9:42 PM"). */
void plat_clock(char *out, size_t size);
/* The console's language as one of ours (LANG_*): French, Portuguese, Spanish (Spain or Latin America) and Japanese
 * map to their own; any other, or no console, is English. */
int plat_system_language(void);
/* Frame profiling: the time since the previous mark goes to `name`
 * (drawing flushed first); averages are logged every 120 frames. */
void plat_profile(const char *name);
/* A full-screen grey picture (w x h, one byte a pixel) times a colour,
 * as the background: written straight into the canvas on the PS5. */
void plat_draw_backdrop(const uint8_t *grey, int w, int h, uint32_t tint_argb);
/* The grey picture given to plat_draw_backdrop was rewritten in place (another theme): the GPU interface keeps a copy. */
void plat_backdrop_changed(void);

/* Audio: interleaved signed 16-bit stereo. */
bool plat_audio_open(int sample_rate);
void plat_audio_low_latency(bool on); /* a smaller device buffer at the next plat_audio_open */
void plat_audio_close(void);
void plat_audio_push(const int16_t *frames, size_t frame_count);
size_t plat_audio_queued_frames(void);
void plat_audio_clear(void);
void plat_audio_set_ratio(double ratio); /* >1 plays the sound a little faster (it takes more input per output), 1 untouched */
double plat_display_hz(void);            /* the screen's refresh rate, 0 when unknown */

/* Drawing in output pixels (1920x1080 on PS5). */
int plat_width(void);
int plat_height(void);
int plat_screen_height(void); /* the TV mode's height in pixels, e.g. 2160 on a 4K screen (0 when unknown) */
/* False: no output image; skip emulation. */
bool plat_begin_frame(uint32_t clear_argb);
/* pixel_format: 0 = 0RGB1555, 1 = XRGB8888, 2 = RGB565 (libretro numbering). */
/* upscale 1..4 prescales 32-bit frames with `filter` (enum UpscaleFilter) before the final scale. */
void plat_upload_game(const void *pixels, int width, int height, size_t pitch, int pixel_format,
                      int upscale, int filter);
/* The core rendered this frame on the GPU (v2): the screen draws it. */
void plat_upload_game_gpu(int width, int height);
void plat_game_lines(int lines); /* the machine's own picture's, below the GPU's at a higher internal resolution; 0: by its height */
/* After loading the core/resume state, before the first gameplay frame. */
void plat_prepare_game(const Settings *settings);
void plat_draw_game(const Settings *settings, float display_aspect, uint8_t dim);
void plat_fill_rect(int x, int y, int w, int h, uint32_t argb);
/* Where plat_draw_game last put the picture (for borders around it). */
void plat_game_rect(int *x, int *y, int *w, int *h);
/* The share of the picture's height cut at the top and at the bottom of what plat_game_rect holds (0 when none). */
float plat_game_crop(void);
void plat_end_frame(void);

/* Textures and textured triangle meshes: the UI (covers in perspective,
 * reflections, gradients, TrueType text) is built from these. */
typedef struct PlatTexture PlatTexture;
typedef struct
{
    float x, y;    /* output pixels */
    float u, v;    /* 0..1 */
    uint32_t argb; /* vertex colour, multiplied with the texture */
} PlatVertex;

PlatTexture *plat_texture_create(const uint8_t *rgba, int width, int height, bool smooth);
/* For pictures drawn smaller than they are (covers, artwork): the GPU interface keeps a mip chain, so they shrink
 * without shimmering. Glyph atlases and icons use plat_texture_create: they are drawn at their own size, or an
 * oversampled atlas squeezed to half its width, which a mip level would blur both ways. */
PlatTexture *plat_texture_create_mips(const uint8_t *rgba, int width, int height);
void plat_texture_free(PlatTexture *texture);
void plat_texture_size(const PlatTexture *texture, int *width, int *height);
/* The PS VR2 headset's 3D shelf (RedStation): plat_draw_eyes is true when this frame's interface is also drawn from
 * each eye; then what's drawn after plat_draw_view(PLAT_VIEW_TV / _LEFT / _RIGHT) is seen by the TV alone or by that
 * eye alone, until plat_draw_view(PLAT_VIEW_ALL). Elsewhere: false, and everything is seen by everyone. */
enum
{
    PLAT_VIEW_ALL,
    PLAT_VIEW_TV,
    PLAT_VIEW_LEFT,
    PLAT_VIEW_RIGHT
};
bool plat_draw_eyes(void);
void plat_draw_view(int view);
/* texture may be NULL for flat-coloured geometry. indices may be NULL for a plain triangle list. */
void plat_draw_mesh(PlatTexture *texture, const PlatVertex *vertices, int vertex_count,
                    const int *indices, int index_count);
/* Copies a whole texture into a rectangle: one blit, no seams. Much cheaper
 * than a mesh with the software renderer the PS5 build uses. */
void plat_draw_texture(PlatTexture *texture, float x, float y, float w, float h, uint32_t tint,
                       bool blend);
/* Part of a texture (sx, sy, sw, sh in texels) into a rectangle, blended and
 * tinted: glyphs, icons and rounded corners. Takes the renderer's blit path. */
void plat_draw_texture_region(PlatTexture *texture, int sx, int sy, int sw, int sh, float x,
                              float y, float w, float h, uint32_t tint);
/* A blended solid rectangle (the fill path, not triangles). */
void plat_fill_rectf(float x, float y, float w, float h, uint32_t argb);
/* Clip drawing to a rectangle (w <= 0 turns clipping off). */
void plat_set_clip(int x, int y, int w, int h);
/* Full-screen-relative path to packaged read-only assets (/app0/assets on PS5). */
void plat_asset_path(char *out, size_t size, const char *relative);

uint64_t plat_ticks_us(void);
void plat_sleep_us(uint32_t us);
void plat_notify(const char *message); /* PS5 system notification; desktop log */

#endif
