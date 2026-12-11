/*
 * TurboStation - a PC test of the Geargrafx archive tools/build-geargrafx.sh makes (tools/test-geargrafx.sh builds
 * and runs it): a HuCard loaded through gg_retro_*, 120 frames run, a save state written and read back.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "libretro.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
void gg_retro_set_environment(retro_environment_t); void gg_retro_set_video_refresh(retro_video_refresh_t);
void gg_retro_set_audio_sample(retro_audio_sample_t); void gg_retro_set_audio_sample_batch(retro_audio_sample_batch_t);
void gg_retro_set_input_poll(retro_input_poll_t); void gg_retro_set_input_state(retro_input_state_t);
void gg_retro_init(void); void gg_retro_deinit(void); bool gg_retro_load_game(const struct retro_game_info *);
void gg_retro_unload_game(void); void gg_retro_get_system_av_info(struct retro_system_av_info *);
void gg_retro_get_system_info(struct retro_system_info *);
void gg_retro_set_controller_port_device(unsigned, unsigned); void gg_retro_run(void);
size_t gg_retro_serialize_size(void); bool gg_retro_serialize(void *, size_t); bool gg_retro_unserialize(const void *, size_t);
void *gg_retro_get_memory_data(unsigned); size_t gg_retro_get_memory_size(unsigned);
static unsigned fw, fh, frames; static size_t samples; static const char *sysdir = ".";
static void lg(enum retro_log_level l, const char *f, ...) { va_list a; va_start(a, f); printf("  core[%d]: ", l); vprintf(f, a); va_end(a); }
static bool env(unsigned cmd, void *data) {
    switch (cmd) {
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: ((struct retro_log_callback *)data)->log = lg; return true;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY: case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char **)data = sysdir; return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: printf("  pixel format %d\n", *(int *)data); return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: { struct retro_variable *v = data; v->value = NULL; return false; }
    case RETRO_ENVIRONMENT_SET_MESSAGE: printf("  message: %s\n", ((struct retro_message *)data)->msg); return true;
    default: return false; }
}
static void video(const void *d, unsigned w, unsigned h, size_t p) { (void)p; if (d) { fw = w; fh = h; } ++frames; }
static void sample(int16_t l, int16_t r) { (void)l; (void)r; ++samples; }
static size_t batch(const int16_t *d, size_t n) { (void)d; samples += n; return n; }
static void poll(void) {}
static int16_t state(unsigned port, unsigned dev, unsigned idx, unsigned id) { (void)port; (void)dev; (void)idx; (void)id; return 0; }
int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "loop.pce";
    FILE *f = fopen(path, "rb"); if (!f) { printf("no %s\n", path); return 1; }
    static unsigned char rom[4 << 20]; size_t n = fread(rom, 1, sizeof(rom), f); fclose(f);
    struct retro_system_info si; gg_retro_get_system_info(&si);
    printf("core %s %s, need_fullpath %d, exts %s\n", si.library_name, si.library_version, si.need_fullpath, si.valid_extensions);
    gg_retro_set_environment(env); gg_retro_set_video_refresh(video); gg_retro_set_audio_sample(sample);
    gg_retro_set_audio_sample_batch(batch); gg_retro_set_input_poll(poll); gg_retro_set_input_state(state);
    gg_retro_init();
    struct retro_game_info gi = {path, rom, n, NULL};
    if (!gg_retro_load_game(&gi)) { printf("FAIL: load\n"); return 1; }
    gg_retro_set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
    struct retro_system_av_info av; gg_retro_get_system_av_info(&av);
    printf("av: %ux%u (max %ux%u) %.3f fps %.0f Hz\n", av.geometry.base_width, av.geometry.base_height, av.geometry.max_width, av.geometry.max_height, av.timing.fps, av.timing.sample_rate);
    for (int i = 0; i < 120; ++i) gg_retro_run();
    printf("frames %u, last %ux%u, audio %zu (%.0f per frame)\n", frames, fw, fh, samples, samples / 120.0);
    size_t ss = gg_retro_serialize_size(); void *st = malloc(ss);
    bool ok = gg_retro_serialize(st, ss) && gg_retro_unserialize(st, ss);
    printf("state %zu bytes: %s\n", ss, ok ? "saved and restored" : "FAIL");
    printf("save RAM %zu bytes at %p\n", gg_retro_get_memory_size(RETRO_MEMORY_SAVE_RAM), gg_retro_get_memory_data(RETRO_MEMORY_SAVE_RAM));
    gg_retro_unload_game(); gg_retro_deinit();
    bool pass = frames == 120 && fw >= 256 && fh >= 200 && samples > 120 * 600 && ok;
    printf("%s\n", pass ? "PASS" : "FAIL");
    return pass ? 0 : 1;
}
