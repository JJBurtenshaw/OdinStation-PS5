/*
 * RedStation - a PC test of the Beetle VB archive tools/build-beetle-vb.sh makes (tools/test-beetle-vb.sh builds and
 * runs it): a cartridge loaded through vb_retro_* with RedStation's options (src/core/host.c, apply_vb_options: both
 * eyes side by side, in white, the accurate CPU), frames run, a save state written and read back, and the two eyes
 * written as pictures.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 *   beetle-vb-core-test <game.vb> [frames] [out folder]
 *
 * VB_SNAP_EVERY=N   writes frame-NNNNN.ppm (both eyes, as the core hands them over) every N frames
 * VB_PRESS=F:B,...  holds button B (a RETRO_DEVICE_ID_JOYPAD_* number: 3 Start, 8 A, 0 B) for 10 frames from frame F
 * VB_FAST=1         the core's fast CPU instead of the accurate one (to compare their speed)
 *
 * The last frame also goes through src/core/stereo.c as the app's does: view-<n>-<name>.ppm, each TV view of it.
 */
#include "libretro.h"
#include "core/stereo.h" /* RedStation's views of the two eyes, as the app makes them (src/core/stereo.c) */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

void vb_retro_set_environment(retro_environment_t); void vb_retro_set_video_refresh(retro_video_refresh_t);
void vb_retro_set_audio_sample(retro_audio_sample_t); void vb_retro_set_audio_sample_batch(retro_audio_sample_batch_t);
void vb_retro_set_input_poll(retro_input_poll_t); void vb_retro_set_input_state(retro_input_state_t);
void vb_retro_init(void); void vb_retro_deinit(void); bool vb_retro_load_game(const struct retro_game_info *);
void vb_retro_unload_game(void); void vb_retro_get_system_av_info(struct retro_system_av_info *);
void vb_retro_get_system_info(struct retro_system_info *);
void vb_retro_set_controller_port_device(unsigned, unsigned); void vb_retro_run(void);
size_t vb_retro_serialize_size(void); bool vb_retro_serialize(void *, size_t); bool vb_retro_unserialize(const void *, size_t);
void *vb_retro_get_memory_data(unsigned); size_t vb_retro_get_memory_size(unsigned);

static unsigned fw, fh, frames, frames_new;
static size_t fpitch, samples;
static int pixfmt = -1;
static uint32_t *last; /* the last frame handed over, XRGB8888 */
static const char *outdir = ".";
static int press_frame[32], press_button[32], presses, frame_no;

/* RedStation's options (src/core/host.c, apply_vb_options) */
static const char *option(const char *key)
{
    if (!strcmp(key, "vb_3dmode")) return "side-by-side";
    if (!strcmp(key, "vb_sidebyside_separation")) return "0";
    if (!strcmp(key, "vb_color_mode")) return "black & white";
    if (!strcmp(key, "vb_cpu_emulation")) return getenv("VB_FAST") ? "fast" : "accurate";
    if (!strcmp(key, "vb_vr")) return "disabled";
    if (!strcmp(key, "vb_anaglyph_preset")) return "disabled";
    return NULL;
}

static void lg(enum retro_log_level l, const char *f, ...) { va_list a; va_start(a, f); printf("  core[%d]: ", l); vprintf(f, a); va_end(a); }
static bool env(unsigned cmd, void *data)
{
    switch (cmd)
    {
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: ((struct retro_log_callback *)data)->log = lg; return true;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY: case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char **)data = "."; return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: pixfmt = *(int *)data; return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE:
    {
        struct retro_variable *v = data;
        v->value = option(v->key);
        return v->value != NULL;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: *(bool *)data = false; return true;
    case RETRO_ENVIRONMENT_SET_MESSAGE: printf("  message: %s\n", ((struct retro_message *)data)->msg); return true;
    default: return false;
    }
}
static void video(const void *d, unsigned w, unsigned h, size_t p)
{
    ++frames;
    if (!d)
        return;
    ++frames_new;
    fw = w, fh = h, fpitch = p;
    last = realloc(last, (size_t)w * h * 4);
    for (unsigned y = 0; y < h; ++y)
        memcpy(last + (size_t)y * w, (const uint8_t *)d + y * p, (size_t)w * 4);
}
static void sample(int16_t l, int16_t r) { (void)l; (void)r; ++samples; }
static size_t batch(const int16_t *d, size_t n) { (void)d; samples += n; return n; }
static void poll(void) {}
static int16_t state(unsigned port, unsigned dev, unsigned idx, unsigned id)
{
    (void)dev, (void)idx;
    if (port)
        return 0;
    for (int i = 0; i < presses; ++i)
        if ((int)id == press_button[i] && frame_no >= press_frame[i] && frame_no < press_frame[i] + 10)
            return 1;
    return 0;
}

/* the frame as it came (both eyes side by side), as a picture */
static void write_ppm(const char *name)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", outdir, name);
    FILE *f = fopen(path, "wb");
    if (!f || !last)
        return;
    fprintf(f, "P6\n%u %u\n255\n", fw, fh);
    for (size_t i = 0; i < (size_t)fw * fh; ++i)
    {
        uint32_t c = last[i];
        unsigned char rgb[3] = {(c >> 16) & 0xff, (c >> 8) & 0xff, c & 0xff};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

int main(int argc, char **argv)
{
    if (argc < 2) { printf("usage: beetle-vb-core-test game.vb [frames] [out folder]\n"); return 2; }
    const char *path = argv[1];
    int count = argc > 2 ? atoi(argv[2]) : 600;
    if (argc > 3) outdir = argv[3];
    const char *every_s = getenv("VB_SNAP_EVERY"), *press_s = getenv("VB_PRESS");
    int every = every_s ? atoi(every_s) : 0;
    for (const char *p = press_s; p && *p && presses < 32;)
    {
        if (sscanf(p, "%d:%d", &press_frame[presses], &press_button[presses]) == 2) ++presses;
        p = strchr(p, ',');
        if (p) ++p;
    }

    FILE *f = fopen(path, "rb"); if (!f) { printf("no %s\n", path); return 1; }
    static unsigned char rom[16 << 20]; size_t n = fread(rom, 1, sizeof(rom), f); fclose(f);
    struct retro_system_info si; vb_retro_get_system_info(&si);
    printf("core %s %s, need_fullpath %d, exts %s\n", si.library_name, si.library_version, si.need_fullpath, si.valid_extensions);
    vb_retro_set_environment(env); vb_retro_set_video_refresh(video); vb_retro_set_audio_sample(sample);
    vb_retro_set_audio_sample_batch(batch); vb_retro_set_input_poll(poll); vb_retro_set_input_state(state);
    vb_retro_init();
    struct retro_game_info gi = {path, rom, n, NULL};
    if (!vb_retro_load_game(&gi)) { printf("FAIL: load\n"); return 1; }
    vb_retro_set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
    struct retro_system_av_info av; vb_retro_get_system_av_info(&av);
    printf("av: %ux%u (max %ux%u, aspect %.3f) %.3f fps %.0f Hz, pixel format %d\n", av.geometry.base_width,
           av.geometry.base_height, av.geometry.max_width, av.geometry.max_height, av.geometry.aspect_ratio,
           av.timing.fps, av.timing.sample_rate, pixfmt);

    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (frame_no = 0; frame_no < count; ++frame_no)
    {
        vb_retro_run();
        if (every && (frame_no + 1) % every == 0)
        {
            char name[64];
            snprintf(name, sizeof(name), "frame-%05d.ppm", frame_no + 1);
            write_ppm(name);
        }
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double secs = (t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) / 1e9;
    printf("frames %u (%u new), last %ux%u, audio %zu (%.0f per frame), %.2f ms a frame (%.0fx full speed)\n", frames,
           frames_new, fw, fh, samples, samples / (double)count, secs * 1000 / count, (count / av.timing.fps) / secs);

    /* the two eyes: left 0..383, right 384..767; lit pixels and how many differ */
    unsigned lit_l = 0, lit_r = 0, differ = 0, coloured = 0;
    if (last && fw == 768)
        for (unsigned y = 0; y < fh; ++y)
            for (unsigned x = 0; x < 384; ++x)
            {
                uint32_t l = last[y * fw + x] & 0xffffff, r = last[y * fw + 384 + x] & 0xffffff;
                lit_l += l != 0, lit_r += r != 0, differ += l != r;
                coloured += ((l >> 16) & 0xff) != (l & 0xff) || ((l >> 8) & 0xff) != (l & 0xff);
            }
    printf("eyes: left %u lit, right %u lit, %u pixels differ (depth), %u not grey\n", lit_l, lit_r, differ, coloured);
    write_ppm("last-frame.ppm");

    /* every TV view of the last frame, as RedStation shows it */
    static const char *const views[] = {"2d", "red-cyan", "red-blue", "3dtv", "crossed"};
    bool views_ok = last && stereo_take(last, fw, fh, (size_t)fw * 4);
    for (int v = 0; views_ok && v < STEREO_VIEW_COUNT; ++v)
    {
        unsigned pw, ph;
        size_t pp;
        stereo_set_view(v, 0);
        const uint32_t *pic = stereo_picture(&pw, &ph, &pp);
        char name[512];
        snprintf(name, sizeof(name), "%s/view-%d-%s.ppm", outdir, v, views[v]);
        FILE *vf = fopen(name, "wb");
        if (!pic || !vf) { views_ok = false; if (vf) fclose(vf); break; }
        fprintf(vf, "P6\n%u %u\n255\n", pw, ph);
        for (size_t i = 0; i < (size_t)pw * ph; ++i)
        {
            unsigned char rgb[3] = {(pic[i] >> 16) & 0xff, (pic[i] >> 8) & 0xff, pic[i] & 0xff};
            fwrite(rgb, 1, 3, vf);
        }
        fclose(vf);
        printf("view %d (%s): %ux%u, shown at %.3f:1\n", v, views[v], pw, ph, stereo_aspect());
    }

    size_t ss = vb_retro_serialize_size(); void *st = malloc(ss);
    bool ok = ss && vb_retro_serialize(st, ss) && vb_retro_unserialize(st, ss);
    printf("state %zu bytes: %s\n", ss, ok ? "saved and restored" : "FAIL");
    printf("save RAM %zu bytes\n", vb_retro_get_memory_size(RETRO_MEMORY_SAVE_RAM));
    vb_retro_unload_game(); vb_retro_deinit();
    bool pass = frames == (unsigned)count && fw == 768 && fh == 224 && pixfmt == RETRO_PIXEL_FORMAT_XRGB8888 &&
                coloured == 0 && samples > (size_t)count * 500 && ok && views_ok;
    printf("%s\n", pass ? "PASS" : "FAIL");
    return pass ? 0 : 1;
}
