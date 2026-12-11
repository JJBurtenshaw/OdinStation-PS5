/*
 * CycleStation - a PC test of the bsnes archive tools/build-bsnes.sh makes (tools/test-bsnes.sh builds and runs it): a
 * game loaded through sn_retro_* by its path, frames run with bsnes's speed shortcuts on or off, the time taken and the
 * picture's middle pixel reported, a save state written and read back.
 *
 *   bsnes-core-test <game> [frames] [accurate 0|1] [expect 0xRRGGBB] [system folder]
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "libretro.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
void sn_retro_set_environment(retro_environment_t); void sn_retro_set_video_refresh(retro_video_refresh_t);
void sn_retro_set_audio_sample(retro_audio_sample_t); void sn_retro_set_audio_sample_batch(retro_audio_sample_batch_t);
void sn_retro_set_input_poll(retro_input_poll_t); void sn_retro_set_input_state(retro_input_state_t);
void sn_retro_init(void); void sn_retro_deinit(void); bool sn_retro_load_game(const struct retro_game_info *);
void sn_retro_unload_game(void); void sn_retro_get_system_av_info(struct retro_system_av_info *);
void sn_retro_get_system_info(struct retro_system_info *);
void sn_retro_set_controller_port_device(unsigned, unsigned); void sn_retro_run(void);
size_t sn_retro_serialize_size(void); bool sn_retro_serialize(void *, size_t); bool sn_retro_unserialize(const void *, size_t);
static unsigned fw, fh, frames, fmt = RETRO_PIXEL_FORMAT_0RGB1555; static size_t samples; static const char *sysdir = ".";
static int accurate = 1;
static uint8_t *last; static size_t last_pitch;
static void lg(enum retro_log_level l, const char *f, ...) { va_list a; va_start(a, f); printf("  core[%d]: ", l); vprintf(f, a); va_end(a); }
static bool env(unsigned cmd, void *data) {
    switch (cmd) {
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: ((struct retro_log_callback *)data)->log = lg; return true;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY: case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char **)data = sysdir; return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: fmt = *(unsigned *)data; return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        struct retro_variable *v = data;
        /* CycleStation's accuracy: every shortcut off */
        static const char *const off[] = {"bsnes_ppu_fast", "bsnes_dsp_fast", "bsnes_coprocessor_delayed_sync",
                                          "bsnes_coprocessor_prefer_hle"};
        for (size_t i = 0; i < sizeof(off) / sizeof(off[0]); ++i)
            if (!strcmp(v->key, off[i])) { v->value = accurate ? "OFF" : "ON"; return true; }
        v->value = NULL; return false; }
    case RETRO_ENVIRONMENT_SET_MESSAGE: printf("  message: %s\n", ((struct retro_message *)data)->msg); return true;
    default: return false; }
}
static void video(const void *d, unsigned w, unsigned h, size_t p) {
    if (d) { fw = w; fh = h; last_pitch = p; last = realloc(last, p * h); memcpy(last, d, p * h); }
    ++frames;
}
static void sample(int16_t l, int16_t r) { (void)l; (void)r; ++samples; }
static size_t batch(const int16_t *d, size_t n) { (void)d; samples += n; return n; }
static void poll(void) {}
static int16_t state(unsigned port, unsigned dev, unsigned idx, unsigned id) { (void)port; (void)dev; (void)idx; (void)id; return 0; }
static uint32_t pixel(unsigned x, unsigned y) {
    if (fmt == RETRO_PIXEL_FORMAT_XRGB8888) return ((const uint32_t *)(last + y * last_pitch))[x] & 0xffffff;
    uint16_t c = ((const uint16_t *)(last + y * last_pitch))[x];
    if (fmt == RETRO_PIXEL_FORMAT_RGB565) return ((c >> 11 & 31) * 255 / 31) << 16 | ((c >> 5 & 63) * 255 / 63) << 8 | (c & 31) * 255 / 31;
    return ((c >> 10 & 31) * 255 / 31) << 16 | ((c >> 5 & 31) * 255 / 31) << 8 | (c & 31) * 255 / 31;
}
int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "red.sfc";
    const int count = argc > 2 ? atoi(argv[2]) : 600;
    accurate = argc > 3 ? atoi(argv[3]) : 1;
    const long expect = argc > 4 && argv[4][0] ? strtol(argv[4], NULL, 16) : -1;
    if (argc > 5 && argv[5][0]) sysdir = argv[5];
    struct retro_system_info si; sn_retro_get_system_info(&si);
    printf("core %s %s, %s\n", si.library_name, si.library_version, accurate ? "cycle-accurate (shortcuts off)" : "fast (shortcuts on)");
    sn_retro_set_environment(env); sn_retro_set_video_refresh(video); sn_retro_set_audio_sample(sample);
    sn_retro_set_audio_sample_batch(batch); sn_retro_set_input_poll(poll); sn_retro_set_input_state(state);
    sn_retro_init();
    FILE *f = fopen(path, "rb"); if (!f) { printf("no %s\n", path); return 1; }
    static unsigned char rom[16 << 20]; size_t n = fread(rom, 1, sizeof(rom), f); fclose(f);
    struct retro_game_info gi = {path, rom, n, NULL};
    if (!sn_retro_load_game(&gi)) { printf("FAIL: load\n"); return 1; }
    sn_retro_set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
    if (getenv("BSNES_TEST_GUN")) /* a Justifier in port 2, aimed at the middle of the screen (the light gun at 0,0) */
        sn_retro_set_controller_port_device(1, RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_LIGHTGUN, 1));
    struct retro_system_av_info av; sn_retro_get_system_av_info(&av);
    printf("av: %ux%u %.4f fps %.0f Hz\n", av.geometry.base_width, av.geometry.base_height, av.timing.fps, av.timing.sample_rate);
    struct timespec t0, t1; clock_gettime(CLOCK_MONOTONIC, &t0);
    for (int i = 0; i < count; ++i) sn_retro_run();
    clock_gettime(CLOCK_MONOTONIC, &t1);
    const double secs = (double)(t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) / 1e9;
    printf("frames %u in %.2f s (%.0f fps, %.0f%% of real time, %.2f ms a frame), last %ux%u, audio %zu\n", frames, secs,
           count / secs, 100.0 * count / av.timing.fps / secs, 1000.0 * secs / count, fw, fh, samples);
    const uint32_t middle = last ? pixel(fw / 2, fh / 2) : 0;
    printf("middle pixel #%06x\n", (unsigned)middle);
    if (getenv("BSNES_TEST_DUMP") && last)
    {
        unsigned lit = 0, first_x = 0, first_y = 0;
        for (unsigned y = 0; y < fh; ++y)
            for (unsigned x = 0; x < fw; ++x)
                if (pixel(x, y) && !lit++)
                    first_x = x, first_y = y;
        printf("format %u, pitch %zu, %u lit pixels, the first at %u,%u (#%06x)\n", fmt, last_pitch, lit, first_x,
               first_y, lit ? (unsigned)pixel(first_x, first_y) : 0u);
    }
    size_t ss = sn_retro_serialize_size(); void *st = malloc(ss);
    bool ok = ss && sn_retro_serialize(st, ss) && sn_retro_unserialize(st, ss);
    printf("state %zu bytes: %s\n", ss, ok ? "saved and restored" : "FAIL");
    sn_retro_unload_game(); sn_retro_deinit();
    bool pass = frames >= (unsigned)count && fw >= 256 && ok && samples > (size_t)count * 500 && (expect < 0 || middle == (uint32_t)expect);
    printf("%s\n", pass ? "PASS" : "FAIL");
    return pass ? 0 : 1;
}
