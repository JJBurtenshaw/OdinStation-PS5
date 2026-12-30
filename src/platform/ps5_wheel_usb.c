/*
 * Force feedback on a Logitech G29 (its switch on PS4 or PS5), sent straight to the wheel over
 * FreeBSD's usbfs: the PS5 port of Supermodel's (Supermodel-PS5, Src/OSD/PS5/PS5WheelUsb.c), with
 * the game's spring and damper besides.
 *
 * Adapted from thenayr's VIVR (native/auto/wheel_usb.inc, https://github.com/thenayr/vivr,
 * GPL-3.0), which found on a console that libScePad refuses an app's output reports for the wheel,
 * and that the wheel takes Logitech's classic 7-byte commands on its HID interface's interrupt OUT
 * endpoint with 0x30 before them. VIVR's usbfs use follows OmniPad-PS5 (diegobarbosaa/OmniPad-PS5,
 * src/usb_hotplug.c). The commands are Linux's hid-lg4ff's; the spring's and the damper's as
 * new-lg4ff (https://github.com/berarma/new-lg4ff, GPL-2.0-or-later) sends them. The console's own
 * driver keeps the wheel and its input: nothing is detached. SPDX-License-Identifier:
 * GPL-3.0-or-later
 */
#include "../SwanStationPS5.h"
#if defined(STATION_WHEEL) && defined(__PROSPERO__)
#include "ps5_wheel_usb.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <dev/usb/usb.h>
#include <dev/usb/usb_ioctl.h>
#include <dev/usb/usbdi.h>
#include <dev/usb/usbhid.h>

#define WUSB_VENDOR 0x046d  /* Logitech */
#define WUSB_PRODUCT 0xc260 /* G29 Driving Force Racing Wheel, switch on PS4 or PS5 */
#define WUSB_PREFIX 0x30    /* byte 0 of every command packet (VIVR) */
#define WUSB_TIMEOUT_MS 100

static struct
{
    int fd, ep_out, out_bytes, fs_ok;
    char path[24];
    struct usb_fs_endpoint ep[1];
    void *frame[1];
    uint32_t len[1];
    uint8_t tx[64];
} g_wusb = {.fd = -1, .ep_out = -1};

/* a HID report descriptor's first output report: its size in bytes (0: none) and ID */
static int output_bytes(const uint8_t *d, int n, int *id_out)
{
    static uint32_t bits[256];
    memset(bits, 0, sizeof(bits));
    uint32_t size = 0, count = 0;
    int id = 0;
    for (int i = 0; i < n;)
    {
        const uint8_t b = d[i];
        if (b == 0xfe) /* a long item */
        {
            if (i + 1 >= n)
                break;
            i += 3 + d[i + 1];
            continue;
        }
        const int sz = (b & 3) == 3 ? 4 : (b & 3);
        if (i + 1 + sz > n)
            break;
        uint32_t v = 0;
        for (int k = 0; k < sz; k++)
            v |= (uint32_t)d[i + 1 + k] << (8 * k);
        switch (b & 0xfc)
        {
        case 0x74:
            size = v;
            break; /* Report Size */
        case 0x94:
            count = v;
            break; /* Report Count */
        case 0x84:
            id = (int)(v & 0xff);
            break; /* Report ID */
        case 0x90:
            bits[id] += size * count;
            break; /* Output */
        }
        i += 1 + sz;
    }
    for (int k = 0; k < 256; k++)
        if (bits[k])
        {
            *id_out = k;
            return (int)((bits[k] + 7) / 8);
        }
    return 0;
}

/* the G29's ugen node, opened read-write (buses 0 to 5, addresses 1 to 20): 0, or the last errno
 * seen */
static int find(void)
{
    int seen = 0, err = ENOENT;
    for (int bus = 0; bus <= 5; bus++)
        for (int a = 1; a <= 20; a++)
        {
            char path[24];
            snprintf(path, sizeof(path), "/dev/ugen%d.%d", bus, a);
            const int fd = open(path, O_RDWR | O_NONBLOCK);
            if (fd < 0)
            {
                if (errno != ENOENT)
                    err = errno;
                continue;
            }
            seen++;
            struct usb_device_descriptor dd;
            memset(&dd, 0, sizeof(dd));
            if (ioctl(fd, USB_GET_DEVICE_DESC, &dd) == 0 && UGETW(dd.idVendor) == WUSB_VENDOR &&
                UGETW(dd.idProduct) == WUSB_PRODUCT)
            {
                g_wusb.fd = fd;
                snprintf(g_wusb.path, sizeof(g_wusb.path), "%s", path);
                return 0;
            }
            close(fd);
        }
    SwanStationPS5_log(
        "[ps5-wheel] force feedback: no G29 among %d USB devices opened (last error %d%s)", seen,
        err,
        err == EPERM || err == EACCES ? ": the app may not have the rights to open USB devices"
                                      : "");
    return err;
}

/* the HID interface's interrupt OUT endpoint, and its output report's size */
static void describe(void)
{
    static uint8_t cfg[1024], rep[1024];
    struct usb_gen_descriptor g;
    memset(&g, 0, sizeof(g));
    g.ugd_data = cfg;
    g.ugd_maxlen = sizeof(cfg);
    g.ugd_config_index = USB_UNCONFIG_INDEX; /* the current configuration */
    if (ioctl(g_wusb.fd, USB_GET_FULL_DESC, &g) != 0)
    {
        SwanStationPS5_log("[ps5-wheel] force feedback: %s: configuration descriptor error %d",
                           g_wusb.path, errno);
        return;
    }
    int n = cfg[2] | cfg[3] << 8; /* wTotalLength */
    if (n > (int)sizeof(cfg))
        n = sizeof(cfg);
    int iface = -1, hid = 0, out_id = -1;
    for (int i = 0; i + 2 <= n && cfg[i] >= 2; i += cfg[i])
    {
        const uint8_t *d = cfg + i;
        if (d[1] == UDESC_INTERFACE && d[0] >= 9)
            iface = d[2], hid = d[5] == UICLASS_HID;
        else if (d[1] == UDESC_ENDPOINT && d[0] >= 7 && hid && !(d[2] & UE_DIR_IN) &&
                 (d[3] & UE_XFERTYPE) == UE_INTERRUPT && g_wusb.ep_out < 0)
            g_wusb.ep_out = d[2];
        else if (d[1] == UDESC_HID && d[0] >= 9 && hid && iface >= 0 && d[6] == UDESC_REPORT &&
                 !g_wusb.out_bytes)
        {
            struct usb_ctl_request r;
            memset(&r, 0, sizeof(r));
            int len = d[7] | d[8] << 8;
            if (len > (int)sizeof(rep))
                len = sizeof(rep);
            r.ucr_data = rep;
            r.ucr_flags = USB_SHORT_XFER_OK;
            r.ucr_request.bmRequestType = UT_READ_INTERFACE;
            r.ucr_request.bRequest = UR_GET_DESCRIPTOR;
            USETW(r.ucr_request.wValue, UDESC_REPORT << 8);
            USETW(r.ucr_request.wIndex, iface);
            USETW(r.ucr_request.wLength, len);
            if (ioctl(g_wusb.fd, USB_DO_REQUEST, &r) == 0)
                g_wusb.out_bytes = output_bytes(rep, r.ucr_actlen, &out_id);
        }
    }
    SwanStationPS5_log(
        "[ps5-wheel] force feedback: %s, interrupt OUT %#04x, output report %d of %d bytes (%s)",
        g_wusb.path, g_wusb.ep_out, out_id, g_wusb.out_bytes,
        out_id == 5   ? "switch on PS4"
        : out_id == 2 ? "switch on PS5"
                      : "?");
}

/* usbfs on the node, with the interrupt OUT endpoint at index 0 */
static int fs_open(void)
{
    if (g_wusb.ep_out < 0)
    {
        SwanStationPS5_log(
            "[ps5-wheel] force feedback: no interrupt OUT endpoint on a HID interface");
        return -1;
    }
    memset(g_wusb.ep, 0, sizeof(g_wusb.ep));
    struct usb_fs_init init;
    memset(&init, 0, sizeof(init));
    init.pEndpoints = g_wusb.ep;
    init.ep_index_max = 1;
    if (ioctl(g_wusb.fd, USB_FS_INIT, &init) != 0)
    {
        SwanStationPS5_log("[ps5-wheel] force feedback: USB_FS_INIT error %d", errno);
        return -1;
    }
    struct usb_fs_open o;
    memset(&o, 0, sizeof(o));
    o.max_bufsize = sizeof(g_wusb.tx);
    o.max_frames = 1;
    o.ep_index = 0;
    o.ep_no = (uint8_t)g_wusb.ep_out;
    if (ioctl(g_wusb.fd, USB_FS_OPEN, &o) != 0)
    {
        SwanStationPS5_log("[ps5-wheel] force feedback: USB_FS_OPEN endpoint %#04x error %d",
                           g_wusb.ep_out, errno);
        struct usb_fs_uninit u;
        memset(&u, 0, sizeof(u));
        (void)ioctl(g_wusb.fd, USB_FS_UNINIT, &u);
        return -1;
    }
    g_wusb.frame[0] = g_wusb.tx;
    g_wusb.ep[0].ppBuffer = g_wusb.frame;
    g_wusb.ep[0].pLength = g_wusb.len;
    g_wusb.ep[0].nFrames = 1;
    g_wusb.ep[0].flags = USB_FS_FLAG_SINGLE_SHORT_OK;
    g_wusb.fs_ok = 1;
    return 0;
}

void wheel_usb_close(void)
{
    if (g_wusb.fd >= 0)
    {
        if (g_wusb.fs_ok)
        {
            struct usb_fs_uninit u;
            memset(&u, 0, sizeof(u));
            (void)ioctl(g_wusb.fd, USB_FS_UNINIT, &u);
        }
        close(g_wusb.fd);
    }
    g_wusb.fd = -1, g_wusb.ep_out = -1, g_wusb.out_bytes = 0, g_wusb.fs_ok = 0;
}

int wheel_usb_open(void)
{
    if (g_wusb.fs_ok)
        return 0;
    wheel_usb_close();
    if (find() != 0)
        return -1;
    describe();
    if (fs_open() != 0)
    {
        wheel_usb_close();
        return -1;
    }
    return 0;
}

/* one command: 0 when the wheel took it, else its USB_ERR_* status or -errno */
static int wusb_send(const uint8_t cmd[7])
{
    if (!g_wusb.fs_ok)
        return -ENODEV;
    memset(g_wusb.tx, 0, sizeof(g_wusb.tx));
    g_wusb.tx[0] = WUSB_PREFIX;
    memcpy(g_wusb.tx + 1, cmd, 7);
    g_wusb.len[0] = (uint32_t)(1 + (g_wusb.out_bytes < 7    ? 7
                                    : g_wusb.out_bytes > 63 ? 63
                                                            : g_wusb.out_bytes));
    g_wusb.ep[0].timeout = WUSB_TIMEOUT_MS;
    g_wusb.ep[0].status = -1;
    struct usb_fs_start s;
    memset(&s, 0, sizeof(s));
    s.ep_index = 0;
    if (ioctl(g_wusb.fd, USB_FS_START, &s) != 0 && errno != EBUSY)
        return -errno;
    for (int spin = 0; spin < WUSB_TIMEOUT_MS + 20; spin++)
    {
        struct usb_fs_complete c;
        memset(&c, 0, sizeof(c));
        c.ep_index = 0;
        if (ioctl(g_wusb.fd, USB_FS_COMPLETE, &c) == 0)
            return g_wusb.ep[0].status;
        if (errno != EBUSY)
            return -errno;
        usleep(1000);
    }
    struct usb_fs_stop st;
    memset(&st, 0, sizeof(st));
    st.ep_index = 0;
    (void)ioctl(g_wusb.fd, USB_FS_STOP, &st);
    return -ETIMEDOUT;
}

int wheel_usb_force(int level)
{
    if (level < -127)
        level = -127;
    if (level > 127)
        level = 127;
    if (level == 0)
    {
        static const uint8_t STOP[7] = {0x13}; /* slot 1 stopped */
        return wusb_send(STOP);
    }
    /* hid-lg4ff lg4ff_play, FF_CONSTANT: 0x80 is no force */
    const uint8_t play[7] = {0x11, 0x08, (uint8_t)(0x80 + level), 0x80, 0, 0, 0};
    return wusb_send(play);
}

/* a 16-bit coefficient as the wheel's 4 bits (new-lg4ff's SCALE_COEFF) */
static unsigned coeff4(int k)
{
    const unsigned v = (unsigned)k * 2u;
    return (v > 0xffffu ? 0xffffu : v) >> 12;
}

static int most_of(int most)
{
    return most < 0 ? 0 : most > 255 ? 255 : most;
}

/* slot 2, new-lg4ff's FF_SPRING: each side's edge (11 bits across the wheel's whole turn) and
 * stiffness, and the clip */
int wheel_usb_spring(int stiffness, int center, int most)
{
    if (stiffness > 32767)
        stiffness = 32767;
    if (stiffness < 2048 || most <= 0) /* weaker than the wheel's first step */
    {
        static const uint8_t STOP[7] = {0x23};
        return wusb_send(STOP);
    }
    center = center < -32768 ? -32768 : center > 32767 ? 32767 : center;
    const unsigned d = (unsigned)(center + 32768) >> 5;
    const unsigned k = coeff4(stiffness - 2048);
    const uint8_t set[7] = {0x21,
                            0x0b,
                            (uint8_t)(d >> 3),
                            (uint8_t)(d >> 3),
                            (uint8_t)(k << 4 | k),
                            (uint8_t)((d & 7) << 5 | (d & 7) << 1),
                            (uint8_t)most_of(most)};
    return wusb_send(set);
}

/* slot 3, new-lg4ff's FF_DAMPER */
int wheel_usb_damper(int strength, int most)
{
    const unsigned k = coeff4(strength < 0 ? 0 : strength > 32767 ? 32767 : strength);
    if (!k || most <= 0)
    {
        static const uint8_t STOP[7] = {0x43};
        return wusb_send(STOP);
    }
    const uint8_t set[7] = {0x41, 0x0c, (uint8_t)k, 0, (uint8_t)k, 0, (uint8_t)most_of(most)};
    return wusb_send(set);
}

int wheel_usb_autocentre(unsigned pct)
{
    if (pct > 100)
        pct = 100;
    if (!pct)
    {
        static const uint8_t OFF[7] = {0xf5}; /* autocentre off */
        return wusb_send(OFF);
    }
    /* hid-lg4ff lg4ff_set_autocenter_default */
    const uint32_t mag = 65535u * pct / 100u;
    uint32_t a = mag <= 0xaaaau ? 0x0cu * mag : 0x0cu * 0xaaaau + 0x06u * (mag - 0xaaaau);
    const uint32_t b = mag <= 0xaaaau ? 0x80u * mag : 0x80u * 0xaaaau + 0xffu * (mag - 0xaaaau);
    a >>= 1; /* not a MOMO wheel */
    const uint8_t set[7] = {
        0xfe, 0x0d, (uint8_t)(a / 0xaaaau), (uint8_t)(a / 0xaaaau), (uint8_t)(b / 0xaaaau), 0, 0};
    static const uint8_t ON[7] = {0x14};
    const int r = wusb_send(set);
    return r ? r : wusb_send(ON);
}

int wheel_usb_lights(unsigned count)
{
    if (count > 5)
        count = 5;
    const uint8_t leds[7] = {0xf8, 0x12, (uint8_t)((1u << count) - 1u), 0, 0,
                             0,    0}; /* lg4ff_set_leds */
    return wusb_send(leds);
}
#endif
