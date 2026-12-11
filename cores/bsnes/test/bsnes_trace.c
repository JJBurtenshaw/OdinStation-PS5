/*
 * CycleStation - the accuracy harness: runs a cartridge through the bsnes archive tools/build-bsnes.sh makes (as the
 * PS5 app runs it: cycle-accurate, every speed shortcut off), from power-on, with no input or with an input log, and
 * writes what came out of it, frame by frame (tools/test-snes-accuracy.py drives it and reads the results):
 *
 *   bsnes-trace <cartridge> <frames> <output prefix> [input log] [system folder]
 *
 *   <prefix>.frames.csv   frame, width, height, CRC-32 of the picture (as 0RGB8888 rows), CRC-32 of the frame's sound
 *   <prefix>.ppm          the last frame's picture
 *   <prefix>-NNNNNN.ppm   the pictures of the frames named in BSNES_TRACE_SHOTS (comma-separated frame numbers)
 *   stdout                one line: frames, the run's CRC-32s of all the pictures and all the sound, its speed
 *
 * The input log: one line per frame, the first controller's buttons held, as letters (BYsSUDLRAXlr, '.' for one not
 * held: BizHawk's order), from the first frame; past its end, nothing is held.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "libretro.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
void sn_retro_set_environment(retro_environment_t); void sn_retro_set_video_refresh(retro_video_refresh_t);
void sn_retro_set_audio_sample(retro_audio_sample_t); void sn_retro_set_audio_sample_batch(retro_audio_sample_batch_t);
void sn_retro_set_input_poll(retro_input_poll_t); void sn_retro_set_input_state(retro_input_state_t);
void sn_retro_init(void); void sn_retro_deinit(void); bool sn_retro_load_game(const struct retro_game_info *);
void sn_retro_unload_game(void); void sn_retro_get_system_av_info(struct retro_system_av_info *);
void sn_retro_set_controller_port_device(unsigned, unsigned); void sn_retro_run(void);

static unsigned fmt = RETRO_PIXEL_FORMAT_0RGB1555, fw, fh;
static uint32_t *picture; /* the last frame, 0RGB8888 */
static const char *sysdir = ".";
static uint32_t crc_table[256], frame_video, frame_audio, all_video = 0xffffffffu, all_audio = 0xffffffffu;
static uint16_t buttons; /* the frame's, RETRO_DEVICE_ID_JOYPAD_* bits */

static uint32_t crc(uint32_t c, const void *data, size_t n)
{
    const uint8_t *p = data;
    while (n--)
        c = crc_table[(c ^ *p++) & 0xff] ^ (c >> 8);
    return c;
}

static bool env(unsigned cmd, void *data)
{
    switch (cmd)
    {
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char **)data = sysdir; return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: fmt = *(unsigned *)data; return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE:
    {
        struct retro_variable *v = data;
        /* CycleStation's options (src/core/host.c, apply_snes_options): every shortcut off; the power-on state with no
         * randomness (BSNES_TRACE_ENTROPY: Low or High, as the app's setting), so that a run can be repeated */
        static const char *const opts[][2] = {
            {"bsnes_ppu_fast", "OFF"}, {"bsnes_ppu_deinterlace", "ON"}, {"bsnes_ppu_no_sprite_limit", "OFF"},
            {"bsnes_ppu_no_vram_blocking", "OFF"}, {"bsnes_ppu_show_overscan", "OFF"}, {"bsnes_dsp_fast", "OFF"},
            {"bsnes_dsp_cubic", "OFF"}, {"bsnes_dsp_echo_shadow", "OFF"}, {"bsnes_coprocessor_delayed_sync", "OFF"},
            {"bsnes_coprocessor_prefer_hle", "OFF"}, {"bsnes_hotfixes", "OFF"}, {"bsnes_cpu_overclock", "100"},
            {"bsnes_cpu_fastmath", "OFF"}, {"bsnes_cpu_sa1_overclock", "100"}, {"bsnes_sa1_overclock", "100"},
            {"bsnes_cpu_sfx_overclock", "100"}, {"bsnes_sfx_overclock", "100"}, {"bsnes_run_ahead_frames", "OFF"},
            {"bsnes_blur_emulation", "OFF"}, {"bsnes_video_filter", "None"}};
        if (!strcmp(v->key, "bsnes_entropy"))
        {
            v->value = getenv("BSNES_TRACE_ENTROPY") ? getenv("BSNES_TRACE_ENTROPY") : "None";
            return true;
        }
        for (size_t i = 0; i < sizeof(opts) / sizeof(opts[0]); ++i)
            if (!strcmp(v->key, opts[i][0]))
            {
                v->value = opts[i][1];
                return true;
            }
        v->value = NULL;
        return false;
    }
    default: return false;
    }
}

static uint32_t to_rgb(const uint8_t *row, unsigned x)
{
    if (fmt == RETRO_PIXEL_FORMAT_XRGB8888)
        return ((const uint32_t *)row)[x] & 0xffffff;
    const uint16_t c = ((const uint16_t *)row)[x];
    if (fmt == RETRO_PIXEL_FORMAT_RGB565)
        return ((c >> 11 & 31) * 255 / 31) << 16 | ((c >> 5 & 63) * 255 / 63) << 8 | (c & 31) * 255 / 31;
    return ((c >> 10 & 31) * 255 / 31) << 16 | ((c >> 5 & 31) * 255 / 31) << 8 | (c & 31) * 255 / 31;
}

static void video(const void *d, unsigned w, unsigned h, size_t pitch)
{
    if (!d) /* a duped frame: the same picture */
        return;
    if (w != fw || h != fh)
    {
        fw = w, fh = h;
        picture = realloc(picture, (size_t)w * h * 4);
    }
    for (unsigned y = 0; y < h; ++y)
        for (unsigned x = 0; x < w; ++x)
            picture[(size_t)y * w + x] = to_rgb((const uint8_t *)d + y * pitch, x);
    frame_video = crc(0xffffffffu, picture, (size_t)w * h * 4) ^ 0xffffffffu;
    all_video = crc(all_video, picture, (size_t)w * h * 4);
}

static void sample(int16_t l, int16_t r)
{
    const int16_t s[2] = {l, r};
    frame_audio = crc(frame_audio, s, sizeof(s));
    all_audio = crc(all_audio, s, sizeof(s));
}

static size_t batch(const int16_t *d, size_t n)
{
    frame_audio = crc(frame_audio, d, n * 4);
    all_audio = crc(all_audio, d, n * 4);
    return n;
}

static void poll(void) {}

static int16_t state(unsigned port, unsigned dev, unsigned idx, unsigned id)
{
    (void)idx;
    if (port != 0 || dev != RETRO_DEVICE_JOYPAD)
        return 0;
    if (id == RETRO_DEVICE_ID_JOYPAD_MASK)
        return (int16_t)buttons;
    return id < 16 ? (buttons >> id) & 1 : 0;
}

static void write_ppm(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f || !picture)
    {
        if (f)
            fclose(f);
        return;
    }
    fprintf(f, "P6\n%u %u\n255\n", fw, fh);
    for (size_t i = 0; i < (size_t)fw * fh; ++i)
    {
        const uint8_t rgb[3] = {picture[i] >> 16 & 0xff, picture[i] >> 8 & 0xff, picture[i] & 0xff};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

/* BizHawk's SNES pad letters, in its order, to libretro's buttons */
static uint16_t parse_buttons(const char *line)
{
    static const struct
    {
        char letter;
        unsigned id;
    } map[] = {{'U', RETRO_DEVICE_ID_JOYPAD_UP},     {'D', RETRO_DEVICE_ID_JOYPAD_DOWN},
               {'L', RETRO_DEVICE_ID_JOYPAD_LEFT},   {'R', RETRO_DEVICE_ID_JOYPAD_RIGHT},
               {'s', RETRO_DEVICE_ID_JOYPAD_SELECT}, {'S', RETRO_DEVICE_ID_JOYPAD_START},
               {'Y', RETRO_DEVICE_ID_JOYPAD_Y},      {'B', RETRO_DEVICE_ID_JOYPAD_B},
               {'X', RETRO_DEVICE_ID_JOYPAD_X},      {'A', RETRO_DEVICE_ID_JOYPAD_A},
               {'l', RETRO_DEVICE_ID_JOYPAD_L},      {'r', RETRO_DEVICE_ID_JOYPAD_R}};
    uint16_t b = 0;
    for (const char *c = line; *c && *c != '\n'; ++c)
        for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); ++i)
            if (*c == map[i].letter)
                b |= 1u << map[i].id;
    return b;
}

int main(int argc, char **argv)
{
    if (argc < 4)
    {
        fprintf(stderr, "bsnes-trace <cartridge> <frames> <output prefix> [input log] [system folder]\n");
        return 2;
    }
    for (uint32_t i = 0; i < 256; ++i)
    {
        uint32_t c = i;
        for (int k = 0; k < 8; ++k)
            c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
        crc_table[i] = c;
    }
    const char *path = argv[1], *prefix = argv[3];
    const long count = atol(argv[2]);
    FILE *inputs = argc > 4 && argv[4][0] ? fopen(argv[4], "r") : NULL;
    if (argc > 5 && argv[5][0])
        sysdir = argv[5];
    sn_retro_set_environment(env);
    sn_retro_set_video_refresh(video);
    sn_retro_set_audio_sample(sample);
    sn_retro_set_audio_sample_batch(batch);
    sn_retro_set_input_poll(poll);
    sn_retro_set_input_state(state);
    sn_retro_init();
    FILE *f = fopen(path, "rb");
    if (!f)
    {
        fprintf(stderr, "no %s\n", path);
        return 1;
    }
    static unsigned char rom[16 << 20];
    const size_t n = fread(rom, 1, sizeof(rom), f);
    fclose(f);
    struct retro_game_info gi = {path, rom, n, NULL};
    if (!sn_retro_load_game(&gi))
    {
        fprintf(stderr, "could not load %s\n", path);
        return 1;
    }
    sn_retro_set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
    char name[4096];
    snprintf(name, sizeof(name), "%s.frames.csv", prefix);
    FILE *csv = fopen(name, "w");
    if (!csv)
        return 1;
    fprintf(csv, "frame,width,height,video_crc32,audio_crc32,buttons,ms\n");
    const char *shots = getenv("BSNES_TRACE_SHOTS");
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (long i = 1; i <= count; ++i)
    {
        char line[256];
        buttons = inputs && fgets(line, sizeof(line), inputs) ? parse_buttons(line) : 0;
        frame_audio = 0xffffffffu;
        struct timespec f0, f1;
        clock_gettime(CLOCK_MONOTONIC, &f0);
        sn_retro_run();
        clock_gettime(CLOCK_MONOTONIC, &f1);
        const double frame_ms = (f1.tv_sec - f0.tv_sec) * 1e3 + (f1.tv_nsec - f0.tv_nsec) / 1e6;
        fprintf(csv, "%ld,%u,%u,%08x,%08x,%04x,%.3f\n", i, fw, fh, frame_video, frame_audio ^ 0xffffffffu, buttons,
                frame_ms);
        if (shots)
        {
            char key[32];
            snprintf(key, sizeof(key), ",%ld,", i);
            char list[4096];
            snprintf(list, sizeof(list), ",%s,", shots);
            if (strstr(list, key))
            {
                snprintf(name, sizeof(name), "%s-%06ld.ppm", prefix, i);
                write_ppm(name);
            }
        }
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    fclose(csv);
    snprintf(name, sizeof(name), "%s.ppm", prefix);
    write_ppm(name);
    const double secs = (double)(t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) / 1e9;
    printf("frames %ld video %08x audio %08x last %ux%u time %.2f s (%.0f fps)\n", count, all_video ^ 0xffffffffu,
           all_audio ^ 0xffffffffu, fw, fh, secs, count / secs);
    sn_retro_unload_game();
    sn_retro_deinit();
    if (inputs)
        fclose(inputs);
    return 0;
}
