// RedStation: the PS VR2 screen fixed in the room (src/platform/vr/vr.cpp), checked on this PC with a fake headset:
// facing it, the screen is where Follows your head puts it; turning moves it the right way; nothing shows beside or
// behind; the tracker's re-anchor and Options held place it again. `make test-vr`.
// SPDX-License-Identifier: GPL-3.0-or-later
#define STATION_SYSTEM_VB 1
#include <cstdarg>
#include <initializer_list>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cmath>
static const int EW = 512, EH = 512;
#include "../third_party/hmd2/hmd2.h"
namespace hmd2 {
int eye_size() { return EW; }
int eye_height() { return EH; }
Fov field_of_view() { return {1.84f, 0.95f, 1.33f, 1.33f}; }
uint32_t pixel(uint8_t r, uint8_t g, uint8_t b) { return b | (g << 8) | (r << 16) | 0xff000000u; }
size_t pixel_offset(uint32_t x, uint32_t y, uint32_t width) {
    const uint32_t offset = ((y << 4) & 0x70u) ^ ((y << 5) & 0xf00u) ^ ((y << 9) & 0x1000u) ^
                            ((y << 8) & 0x4000u) ^ ((x << 2) & 0xcu) ^ ((x << 5) & 0x380u) ^
                            ((x << 4) & 0x400u) ^ ((x << 6) & 0x800u) ^ ((x << 9) & 0xa000u);
    const uint32_t tiles_per_row = (width + 127u) >> 7;
    const uint32_t tile = (y >> 7) * tiles_per_row + (x >> 7);
    return (static_cast<size_t>(tile) << 16) + offset;
}
size_t image_bytes() { return (size_t)((2 * EW + 127) / 128) * ((EH + 127) / 128) * 65536; }
EyeBuffer acquire() { return {}; }
bool begin_frame() { return false; }
int buffer_count() { return 3; }
bool device_status(uint32_t &) { return false; }
Error error() { return {}; }
int firmware_table() { return 0; }
bool headset_ready() { return false; }
bool init(const Config &) { return false; }
Pose predicted_pose() { return {}; }
int refresh_hz() { return 120; }
void set_logger(Logger) {}
void shutdown() {}
bool submit() { return false; }
bool wait_slot() { return false; }

}
extern "C" {
void SwanStationPS5_log(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); printf("\n"); }
uint32_t stereo_copy_eyes(uint8_t *, uint8_t *, uint32_t k) { return k; }
uint32_t vkp_mirror_copy(uint8_t *, int *, int *, uint32_t k) { return k; }
int sceSysmoduleLoadModule(uint32_t) { return 0; }
const uint32_t STEREO_COLOURS[5] = {0xff0000, 0xffffff, 0x30ff50, 0xffa000, 0x3070ff};
}
#include <cstdarg>
#include "../src/platform/vr/vr.cpp"

static uint32_t W = 2 * EW;
static uint8_t *buf;
static uint32_t get(int x, int y) { uint32_t v; memcpy(&v, buf + hmd2::pixel_offset(x, y, W), 4); return v; }
static void lit_box(int e, int &x0, int &y0, int &x1, int &y1, int &n) {
    x0 = y0 = 1 << 30; x1 = y1 = -1; n = 0;
    for (int y = 0; y < EH; ++y) for (int x = 0; x < EW; ++x) {
        uint32_t v = get(e * EW + x, y);
        if ((v & 0xff0000) >> 16 > 128) { ++n; if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; }
    }
}
static hmd2::Pose yawed(float deg, float pitch = 0) {
    hmd2::Pose p{}; p.tracked = true; p.pos[1] = 1.2f;
    // yaw about +y then pitch about local x: q = qy * qx
    float a = deg * 3.14159265f / 360, b = pitch * 3.14159265f / 360;
    float qy[4] = {0, sinf(a), 0, cosf(a)}, qx[4] = {sinf(b), 0, 0, cosf(b)};
    p.quat[0] = qy[3]*qx[0] + qy[0]*qx[3] + qy[1]*qx[2] - qy[2]*qx[1];
    p.quat[1] = qy[3]*qx[1] - qy[0]*qx[2] + qy[1]*qx[3] + qy[2]*qx[0];
    p.quat[2] = qy[3]*qx[2] + qy[0]*qx[1] - qy[1]*qx[0] + qy[2]*qx[3];
    p.quat[3] = qy[3]*qx[3] - qy[0]*qx[0] - qy[1]*qx[1] - qy[2]*qx[2];
    return p;
}
int main() {
    buf = (uint8_t *)calloc(1, hmd2::image_bytes());
    hmd2::EyeBuffer b{}; b.pixels = buf; b.width = W; b.height = EH; b.index = 0;
    // the follow geometry for comparison
    build_geometry(MODE_GAME, 1, 1, W);
    // all-white eyes
    memset(eye_left, 255, sizeof eye_left); memset(eye_right, 255, sizeof eye_right); eye_serial = 1;
    build_lut(1);
    build_offsets(W, EH);
    hmd2::Pose head = yawed(30);
    place(head, "test");
    build_textures(MODE_GAME);
    int fails = 0;
    for (int e = 0; e < 2; ++e) {
        draw_fixed(b, head, 1, 1);
        int x0, y0, x1, y1, n; lit_box(e, x0, y0, x1, y1, n);
        printf("eye %d facing: lit %d..%d x %d..%d (%d px); follow geometry %d..%d x %d..%d\n", e, x0, x1, y0, y1, n,
               screens[e].x0, screens[e].x0 + screen_w - 1, screens[e].y0, screens[e].y0 + screen_h - 1);
        if (abs(x0 - screens[e].x0) > 2 || abs(x1 - (screens[e].x0 + screen_w - 1)) > 2 || abs(y0 - screens[e].y0) > 2) ++fails;
    }
    // turn the head 20 degrees left (positive yaw): the screen moves right in the picture
    int bx0, by0, bx1, by1, bn; lit_box(0, bx0, by0, bx1, by1, bn);
    draw_fixed(b, yawed(50), 1, 1);
    int x0, y0, x1, y1, n; lit_box(0, x0, y0, x1, y1, n);
    printf("head 20 left: left eye lit %d..%d (was %d..%d)\n", x0, x1, bx0, bx1);
    if (!(x0 > bx0 + 50)) ++fails;
    // look down 15 degrees: the screen moves up in the picture
    draw_fixed(b, yawed(30, -15), 1, 1);
    lit_box(0, x0, y0, x1, y1, n);
    printf("head 15 down: lit rows %d..%d (was %d..%d)\n", y0, y1, by0, by1);
    if (!(y0 < by0 - 30)) ++fails;
    // turned right round: nothing lit, and the old picture cleared
    for (float yaw : {120.0f, 210.0f, -60.0f}) {
        draw_fixed(b, yawed(yaw), 1, 1);
        int t = 0;
        for (int e = 0; e < 2; ++e) { lit_box(e, x0, y0, x1, y1, n); t += n; }
        printf("head at %.0f degrees: %d lit pixels\n", yaw, t);
        if (t) ++fails;
    }
    // back: the same as at first
    draw_fixed(b, head, 1, 1);
    lit_box(0, x0, y0, x1, y1, n);
    printf("back: lit %d..%d x %d..%d (%d)\n", x0, x1, y0, y1, n);
    if (x0 != bx0 || x1 != bx1 || n != bn) ++fails;
    // placement: steady for half a second, then the tracker's 90 degree jump, then steady again
    placement = Placement();
    uint64_t t = 1000000;
    int placed_at = -1;
    for (int i = 0; i < 60; ++i, t += 16667)
        if (track(yawed(10), t) && placed_at < 0) placed_at = i;
    printf("placed after %d frames (%s)\n", placed_at, placed_at >= 29 && placed_at <= 31 ? "half a second" : "WRONG");
    if (!(placed_at >= 29 && placed_at <= 31)) ++fails;
    bool p1 = track(yawed(100), t); t += 16667;
    printf("after the jump: %s\n", p1 ? "still placed (WRONG)" : "following the head until steady");
    if (p1) ++fails;
    for (int i = 0; i < 40; ++i, t += 16667) track(yawed(100), t);
    printf("placed again facing %.0f degrees\n", placement.yaw * 57.29578f);
    if (fabsf(placement.yaw * 57.29578f - 100) > 1 || !placement.placed) ++fails;
    // a fast real turn (300 degrees a second) is not a jump
    for (int i = 0; i < 20; ++i, t += 16667) if (!track(yawed(100 + i * 5), t)) { ++fails; printf("a real turn lost the screen (WRONG)\n"); break; }
    // Options held: placed at once where the head is
    vr_recentre(); track(yawed(-45), t);
    printf("Options held: facing %.0f degrees\n", placement.yaw * 57.29578f);
    if (fabsf(placement.yaw * 57.29578f + 45) > 1) ++fails;
    // the interface: the mirror's left half to the left eye, its right half to the right (the 3D shelf's eyes)
    {
        mirror = (uint8_t *)calloc(1, (size_t)kMirrorMax * 4);
        mirror_w = 1920, mirror_h = 540, mirror_serial = 1;
        for (int y = 0; y < 540; ++y)
            memset(&mirror[(size_t)y * 1920 * 4], 255, 960 * 4); // the left eye's picture white, the right's black
        placement = Placement(); place(yawed(0), "ui");
        build_textures(MODE_UI);
        draw_fixed(b, yawed(0), 1, 1);
        int l, r;
        lit_box(0, x0, y0, x1, y1, l); lit_box(1, x0, y0, x1, y1, r);
        printf("interface: left eye %d lit pixels, right eye %d\n", l, r);
        if (!(l > 1000 && r == 0)) ++fails;
    }
    printf("%s\n", fails ? "FAILED" : "all good");
    return fails != 0;
}
