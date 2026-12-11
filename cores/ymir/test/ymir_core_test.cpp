// SwanStationPS5 Saturn edition - a PC test of the Ymir libretro core (cores/ymir/ymir_libretro.cpp), as a minimal
// frontend: no window, no sound device.
// SPDX-License-Identifier: GPL-3.0-or-later
//
//   ymir-core-test <bios folder> <disc image, or "" for the BIOS alone> [frames] [out.ppm]
//
// Loads the game the way src/core/host.c does, runs it for `frames` frames (default 600, ten seconds), and checks
// what a frontend relies on: a picture every few frames, about 735 stereo samples a frame, controller input asked for,
// and a save state that loads back and runs on. The last picture goes to out.ppm (default ymir-frame.ppm). Then: a
// disc swap when the game is a playlist (.m3u), each Saturn controller in port 1, and the backup memory functions of
// the Saves screen (a save imported, listed, exported, compared and deleted, in the BIOS folder's backup memory).

#include <libretro.h>

extern "C" bool retro_ds(const char *path, char *out, size_t size); // SwanStationPS5's addition (ymir_libretro.cpp)
extern "C" bool retro_dp(const char *path, char *out, size_t size); // YmirStation's: the disc's controller codes
#include "../ymir_bup.h"
extern "C" { // the Saves screen's, before tools/build-ymir.sh renames them ymir_retro_bup_*
int retro_bup_list(const char *path, YmirBupEntry *out, int max, int *used_blocks, int *total_blocks);
bool retro_bup_delete(const char *path, const char *name);
bool retro_bup_export(const char *path, const char *name, const char *file);
int retro_bup_import(const char *path, const char *file, bool overwrite);
}

#include <chrono>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

std::string g_system, g_saves;
unsigned g_format = RETRO_PIXEL_FORMAT_0RGB1555;
std::vector<uint32_t> g_last;
unsigned g_w = 0, g_h = 0, g_frames_new = 0, g_frames_dupe = 0;
size_t g_audio_frames = 0;
unsigned g_input_queries = 0;
unsigned g_devices_asked = 0; // a bit per libretro device class asked about on port 1
retro_disk_control_ext_callback g_disk{};
bool g_disk_set = false;
bool g_press_start = false;

void LogCb(enum retro_log_level level, const char *fmt, ...) {
    static const char *names[] = {"debug", "info", "warn", "error"};
    std::printf("  core %-5s ", names[level < 4 ? level : 3]);
    va_list ap;
    va_start(ap, fmt);
    std::vprintf(fmt, ap);
    va_end(ap);
}

bool Environment(unsigned cmd, void *data) {
    switch (cmd) {
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: static_cast<retro_log_callback *>(data)->log = LogCb; return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
        g_format = *static_cast<const enum retro_pixel_format *>(data);
        return g_format == RETRO_PIXEL_FORMAT_XRGB8888;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY: *static_cast<const char **>(data) = g_system.c_str(); return true;
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *static_cast<const char **>(data) = g_saves.c_str(); return true;
    case RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME: return true;
    case RETRO_ENVIRONMENT_GET_DISK_CONTROL_INTERFACE_VERSION: *static_cast<unsigned *>(data) = 1; return true;
    case RETRO_ENVIRONMENT_SET_DISK_CONTROL_EXT_INTERFACE:
        g_disk = *static_cast<const retro_disk_control_ext_callback *>(data);
        g_disk_set = true;
        return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: { // an option from the environment: ymir_region=japan ymir-core-test ...
        auto *var = static_cast<retro_variable *>(data);
        var->value = var->key ? std::getenv(var->key) : nullptr;
        return var->value != nullptr;
    }
    default: return false;
    }
}

void Video(const void *data, unsigned w, unsigned h, size_t pitch) {
    if (!data) {
        ++g_frames_dupe;
        return;
    }
    ++g_frames_new;
    g_w = w, g_h = h;
    g_last.resize(size_t(w) * h);
    for (unsigned y = 0; y < h; ++y) {
        std::memcpy(&g_last[size_t(y) * w], static_cast<const uint8_t *>(data) + y * pitch, w * 4);
    }
}

size_t AudioBatch(const int16_t *, size_t frames) {
    g_audio_frames += frames;
    return frames;
}
void Audio(int16_t, int16_t) {
    ++g_audio_frames;
}
void InputPoll() {}
unsigned g_triggers_asked = 0; // bit 0: L2's travel asked for on port 1, bit 1: R2's
int16_t InputState(unsigned port, unsigned device, unsigned index, unsigned id) {
    ++g_input_queries;
    if (port == 0) {
        g_devices_asked |= 1u << (device & RETRO_DEVICE_MASK);
        if ((device & RETRO_DEVICE_MASK) == RETRO_DEVICE_ANALOG && index == RETRO_DEVICE_INDEX_ANALOG_BUTTON) {
            g_triggers_asked |= id == RETRO_DEVICE_ID_JOYPAD_L2 ? 1u : id == RETRO_DEVICE_ID_JOYPAD_R2 ? 2u : 0u;
        }
    }
    // Press Start now and then on pad 1, so a game gets past its title screen.
    return g_press_start && port == 0 && device == RETRO_DEVICE_JOYPAD && id == RETRO_DEVICE_ID_JOYPAD_START;
}

// A save in the standard .bup layout ("Vmem" header, then the data): YSTEST_0001, "TEST SAVE", 300 bytes
std::vector<uint8_t> WriteTestSave(const std::string &path) {
    std::vector<uint8_t> file(0x40 + 300, 0);
    std::memcpy(&file[0], "Vmem", 4);
    std::memcpy(&file[0x10], "YSTEST_0001", 11);
    std::memcpy(&file[0x1C], "TEST SAVE", 9);
    file[0x27] = 1;                                 // English
    file[0x28] = 0x00, file[0x29] = 0x10;            // a date
    file[0x2E] = 300 >> 8, file[0x2F] = 300 & 0xFF; // 300 bytes
    for (int i = 0; i < 300; ++i) {
        file[0x40 + i] = uint8_t(i * 7);
    }
    std::FILE *f = std::fopen(path.c_str(), "wb");
    std::fwrite(file.data(), 1, file.size(), f);
    std::fclose(f);
    return file;
}

bool WritePPM(const char *path) {
    if (g_last.empty()) {
        return false;
    }
    std::FILE *f = std::fopen(path, "wb");
    if (!f) {
        return false;
    }
    std::fprintf(f, "P6\n%u %u\n255\n", g_w, g_h);
    for (uint32_t c : g_last) {
        const unsigned char rgb[3] = {uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c)};
        std::fwrite(rgb, 1, 3, f);
    }
    std::fclose(f);
    return true;
}

int Fail(const char *why) {
    std::printf("FAIL: %s\n", why);
    return 1;
}

} // namespace

int main(int argc, char **argv) {
    if (argc < 3) {
        std::printf("usage: %s <bios folder> <disc image or \"\"> [frames] [out.ppm]\n", argv[0]);
        return 2;
    }
    g_system = argv[1];
    g_saves = argv[1];
    const char *game = argv[2];
    const int frames = argc > 3 ? std::atoi(argv[3]) : 600;
    const char *ppm = argc > 4 ? argv[4] : "ymir-frame.ppm";

    retro_system_info sys{};
    retro_get_system_info(&sys);
    std::printf("core: %s %s, extensions %s\n", sys.library_name, sys.library_version, sys.valid_extensions);
    if (*game) {
        // What the shelf's library asks the core for a .chd: the disc's product number.
        char code[32] = "";
        std::printf("disc code (retro_ds): %s\n", retro_ds(game, code, sizeof(code)) ? code : "(none)");
        char codes[20];
        std::printf("controllers (retro_dp): %s\n", retro_dp(game, codes, sizeof(codes)) ? codes : "(none)");
    }

    retro_set_environment(Environment);
    retro_set_video_refresh(Video);
    retro_set_audio_sample(Audio);
    retro_set_audio_sample_batch(AudioBatch);
    retro_set_input_poll(InputPoll);
    retro_set_input_state(InputState);
    retro_init();

    // A game's own memory, made the first time it starts, begins empty: a save in the shared memory stays there.
    // (YMIR_TEST_KEY: the memory's file name, the disc's product number; skipped without it.)
    const char *test_key = std::getenv("YMIR_TEST_KEY");
    const std::string shared_bup = g_saves + "/ymir_internal.bup", seed = g_saves + "/test-seed.bup";
    std::string own_bup;
    if (*game && test_key && *test_key) {
        own_bup = g_saves + "/backup/" + test_key + ".bup";
        std::remove(own_bup.c_str());
        WriteTestSave(seed);
        retro_bup_import(shared_bup.c_str(), seed.c_str(), true);
        std::remove(seed.c_str());
    }

    retro_game_info info{*game ? game : nullptr, nullptr, 0, nullptr};
    if (!retro_load_game(*game ? &info : nullptr)) {
        retro_deinit();
        return Fail("retro_load_game (the core lines above say why)");
    }
    int new_memory_failures = 0;
    if (!own_bup.empty()) {
        YmirBupEntry seen[64];
        const int own = retro_bup_list(own_bup.c_str(), seen, 64, nullptr, nullptr);
        const int shared = retro_bup_list(shared_bup.c_str(), seen, 64, nullptr, nullptr);
        const bool ok = own == 0 && shared >= 1;
        std::printf("new game memory: %d saves (shared has %d): %s\n", own, shared,
                    ok ? "starts empty" : "NOT EMPTY");
        new_memory_failures += !ok;
        retro_bup_delete(shared_bup.c_str(), "YSTEST_0001");
    }
    retro_system_av_info av{};
    retro_get_system_av_info(&av);
    std::printf("loaded: %.3f fps, %.0f Hz, region %s\n", av.timing.fps, av.timing.sample_rate,
                retro_get_region() == RETRO_REGION_PAL ? "PAL" : "NTSC");

    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < frames; ++i) {
        g_press_start = (i / 30) % 4 == 3; // held for half a second every two seconds
        retro_run();
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    const double speed = frames / av.timing.fps / seconds;
    std::printf("%d frames in %.2f s (%.0f%% of real time): %u pictures, %u repeats, last %ux%u\n", frames, seconds,
                speed * 100, g_frames_new, g_frames_dupe, g_w, g_h);
    const double perFrame = double(g_audio_frames) / frames;
    std::printf("sound: %.1f stereo samples a frame (%.0f expected)\n", perFrame, av.timing.sample_rate / av.timing.fps);

    int failures = new_memory_failures;
    if (g_format != RETRO_PIXEL_FORMAT_XRGB8888) {
        std::printf("FAIL: pixel format not set to XRGB8888\n"), ++failures;
    }
    if (g_frames_new < unsigned(frames) / 4) {
        std::printf("FAIL: too few pictures\n"), ++failures;
    }
    if (perFrame < 0.9 * av.timing.sample_rate / av.timing.fps || perFrame > 1.1 * av.timing.sample_rate / av.timing.fps) {
        std::printf("FAIL: sound rate off\n"), ++failures;
    }
    if (g_input_queries == 0) {
        std::printf("FAIL: the controllers were never read\n"), ++failures;
    }

    const size_t stateSize = retro_serialize_size();
    if (stateSize == 0) {
        std::printf("save states: not built in (YMIR_LIBRETRO_NO_STATES)\n");
    } else {
        std::vector<uint8_t> state(stateSize);
        const bool saved = retro_serialize(state.data(), state.size());
        for (int i = 0; i < 60; ++i) {
            retro_run();
        }
        const bool restored = saved && retro_unserialize(state.data(), state.size());
        for (int i = 0; i < 60; ++i) {
            retro_run();
        }
        std::printf("save state: %zu bytes offered, saved %s, loaded back %s\n", stateSize, saved ? "yes" : "NO",
                    restored ? "yes" : "NO");
        if (!saved || !restored) {
            ++failures;
        }
    }

    // a playlist: the second disc in, as the frontend's Disc menu does it
    if (g_disk_set && g_disk.get_num_images && g_disk.get_num_images() > 1) {
        const bool opened = g_disk.set_eject_state(true);
        const bool chosen = g_disk.set_image_index(1);
        for (int i = 0; i < 30; ++i) {
            retro_run();
        }
        const bool closed = g_disk.set_eject_state(false);
        for (int i = 0; i < 60; ++i) {
            retro_run();
        }
        const bool ok = opened && chosen && closed && g_disk.get_image_index() == 1 && !g_disk.get_eject_state();
        std::printf("disc swap: %u discs, now disc %u: %s\n", g_disk.get_num_images(), g_disk.get_image_index() + 1,
                    ok ? "ok" : "FAILED");
        failures += !ok;
    } else {
        std::printf("disc swap: not a playlist (%s)\n", g_disk_set ? "the interface is there" : "NO INTERFACE");
        failures += !g_disk_set;
    }

    // each Saturn controller in port 1: the device the core asks the frontend about
    static const struct {
        unsigned device;
        unsigned asks;
        const char *name;
    } kDevices[] = {
        {RETRO_DEVICE_ANALOG, RETRO_DEVICE_ANALOG, "3D Control Pad"},
        {RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_ANALOG, 1), RETRO_DEVICE_ANALOG, "Arcade Racer"},
        {RETRO_DEVICE_LIGHTGUN, RETRO_DEVICE_LIGHTGUN, "Virtua Gun"},
        {RETRO_DEVICE_JOYPAD, RETRO_DEVICE_JOYPAD, "Control Pad"},
    };
    for (const auto &d : kDevices) {
        retro_set_controller_port_device(0, d.device);
        g_devices_asked = 0;
        g_triggers_asked = 0;
        for (int i = 0; i < 30; ++i) {
            retro_run();
        }
        const bool ok = (g_devices_asked >> d.asks) & 1;
        std::printf("controller %s: %s\n", d.name, ok ? "read" : "NOT READ");
        failures += !ok;
        if (d.device == RETRO_DEVICE_ANALOG) {
            // the 3D Control Pad's analog L and R: how far L2 and R2 are pressed
            const bool both = g_triggers_asked == 3;
            std::printf("3D Control Pad triggers: %s\n", both ? "L2 and R2 read as analog" : "NOT READ AS ANALOG");
            failures += !both;
        }
        if (d.device == RETRO_DEVICE_LIGHTGUN && ok) {
            // the gun aims at the middle (this frontend reports 0, 0): the crosshair's white is drawn there
            bool drawn = false;
            for (int dy = -2; dy <= 2 && g_w && g_h; ++dy) {
                for (int dx = -2; dx <= 2; ++dx) {
                    drawn |= (g_last[size_t(g_h / 2 + dy) * g_w + g_w / 2 + dx] & 0xFFFFFF) == 0xF4F4F4;
                }
            }
            std::printf("Virtua Gun crosshair: %s\n", drawn ? "drawn where it aims" : "NOT DRAWN");
            failures += !drawn;
        }
    }

    std::printf("%s %s\n", WritePPM(ppm) ? "last picture written to" : "no picture to write to", ppm);
    retro_unload_game();
    retro_deinit();

    // the Saves screen: a save in the standard .bup layout imported, listed, exported, compared, deleted
    {
        const std::string bup = g_saves + "/ymir_internal.bup", in = g_saves + "/test-save.bup",
                          out = g_saves + "/test-save-out.bup";
        const std::vector<uint8_t> file = WriteTestSave(in);
        std::FILE *f = nullptr;
        YmirBupEntry entries[64];
        int used0 = 0, total = 0;
        const int before = retro_bup_list(bup.c_str(), entries, 64, &used0, &total);
        const int imported = retro_bup_import(bup.c_str(), in.c_str(), false);
        int used1 = 0;
        const int after = retro_bup_list(bup.c_str(), entries, 64, &used1, &total);
        bool listed = false;
        for (int i = 0; i < after; ++i) {
            listed |= !std::strcmp(entries[i].name, "YSTEST_0001") && !std::strcmp(entries[i].comment, "TEST SAVE") &&
                      entries[i].size >= 300;
        }
        const int again = retro_bup_import(bup.c_str(), in.c_str(), false);
        const bool exported = retro_bup_export(bup.c_str(), "YSTEST_0001", out.c_str());
        std::vector<uint8_t> back(file.size() + 64);
        f = std::fopen(out.c_str(), "rb");
        const size_t got = f ? std::fread(back.data(), 1, back.size(), f) : 0;
        if (f) {
            std::fclose(f);
        }
        const bool same = got == file.size() && !std::memcmp(back.data() + 0x40, file.data() + 0x40, 300) &&
                          !std::memcmp(back.data() + 0x10, "YSTEST_0001", 11);
        const bool deleted = retro_bup_delete(bup.c_str(), "YSTEST_0001");
        const int last = retro_bup_list(bup.c_str(), entries, 64, nullptr, nullptr);
        const bool ok = before >= 0 && imported == YMIR_BUP_IMPORTED && after == before + 1 && listed &&
                        used1 > used0 && again == YMIR_BUP_EXISTS && exported && same && deleted && last == before;
        std::printf("backup memory: %d saves, %d of %d blocks; import %d, listed %s, again %d, export %s, same %s, "
                    "delete %s, %d saves: %s\n",
                    before, used0, total, imported, listed ? "yes" : "no", again, exported ? "yes" : "no",
                    same ? "yes" : "no", deleted ? "yes" : "no", last, ok ? "ok" : "FAILED");
        failures += !ok;
        std::remove(in.c_str());
        std::remove(out.c_str());
        // a name shorter than 11 characters (most games'): exported, seen as already there, deleted
        {
            std::vector<uint8_t> short_save = WriteTestSave(in);
            std::memset(&short_save[0x10], 0, 11);
            std::memcpy(&short_save[0x10], "SHORT01", 7);
            f = std::fopen(in.c_str(), "wb");
            std::fwrite(short_save.data(), 1, short_save.size(), f);
            std::fclose(f);
            const int first = retro_bup_import(bup.c_str(), in.c_str(), false);
            const int twice = retro_bup_import(bup.c_str(), in.c_str(), false);
            const bool out_ok = retro_bup_export(bup.c_str(), "SHORT01", out.c_str());
            const bool gone = retro_bup_delete(bup.c_str(), "SHORT01");
            const int left = retro_bup_list(bup.c_str(), entries, 64, nullptr, nullptr);
            const bool short_ok = first == YMIR_BUP_IMPORTED && twice == YMIR_BUP_EXISTS && out_ok && gone && left == before;
            std::printf("short save name: import %d, again %d, export %s, delete %s: %s\n", first, twice,
                        out_ok ? "yes" : "no", gone ? "yes" : "no", short_ok ? "ok" : "FAILED");
            failures += !short_ok;
            std::remove(in.c_str());
            std::remove(out.c_str());
        }
        const int missing = retro_bup_list((g_saves + "/no-such.bup").c_str(), entries, 64, &used0, &total);
        std::printf("backup memory not made yet: %d saves, %d of %d blocks\n", missing, used0, total);
        failures += missing != 0;
    }
    std::printf(failures ? "FAIL\n" : "PASS\n");
    return failures ? 1 : 0;
}
