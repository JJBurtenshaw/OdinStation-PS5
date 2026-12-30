/*
 * A USB keyboard read over USB itself, through FreeBSD's ugen devices as ps5_wheel_usb.c drives a G29's motor: for a
 * console that doesn't give the app libSceKeyboard (ps5_keyboard.c). A thread asks each keyboard for its state (HID's
 * GET_REPORT, a control request) every 8 ms. Some keyboards always answer that nothing is held, so until one has given
 * a key that way its own reports (its interrupt endpoint's) are taken too. The console's driver keeps the keyboard and
 * takes some of those itself: a key only they gave is let go after HOLD_MS, as the report that says so may not come.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "../SwanStationPS5.h"
#if defined(STATION_KEYBOARD) && defined(__PROSPERO__)
#include "ps5_keyboard_usb.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <dev/usb/usb.h>
#include <dev/usb/usb_ioctl.h>
#include <dev/usb/usbdi.h>
#include <dev/usb/usbhid.h>

#define POLL_US 8000
#define SCAN_US 2000000 /* between two looks for keyboards */
#define ERRORS_MOST 25  /* failed reads in a row before they are looked for again */
#define REPORT_BYTES 8  /* the boot keyboard's report: the modifiers, a spare byte, six keys */
#define HOLD_MS 400
#define KEYBOARDS_MOST 4 /* a mouse's receiver often has a keyboard's interface too: every one found is read */

typedef struct
{
    int fd, interface, endpoint; /* the interrupt IN endpoint, 0 for none */
    int errors;
    bool asked_gave;              /* a key came from GET_REPORT */
    uint8_t asked[256], sent[256]; /* the keys held by GET_REPORT, by the reports it sends */
    int sent_ms;                  /* since the last of those */
    bool sent_gave, listening;
    struct usb_fs_endpoint ep[1];
    void *frame[1];
    uint32_t length[1];
    uint8_t buffer[64];
} Keyboard;

static Keyboard keyboards[KEYBOARDS_MOST]; /* the thread's */
static int count;

static pthread_t thread;
static bool running;
static volatile bool stop;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static bool found;                  /* the lock's: a keyboard answers */
static uint8_t down[256], hit[256]; /* the lock's: the keys down, and those pressed since the last read */

/* a configuration's boot keyboard interface: its number and interrupt IN endpoint; false with none. `text`: its
 * interfaces, class/subclass/protocol, for the log */
static bool keyboard_interface(const uint8_t *cfg, int n, int *interface, int *endpoint, char *text, size_t size)
{
    bool have = false, inside = false;
    size_t at = 0;
    text[0] = '\0';
    for (int i = 0; i + 2 <= n && cfg[i] >= 2; i += cfg[i])
        if (cfg[i + 1] == UDESC_INTERFACE && cfg[i] >= 9 && i + 9 <= n)
        {
            if (at < size)
                at += (size_t)snprintf(text + at, size - at, " %d:%d/%d/%d", cfg[i + 2], cfg[i + 5], cfg[i + 6], cfg[i + 7]);
            inside = !have && cfg[i + 5] == UICLASS_HID && cfg[i + 6] == UISUBCLASS_BOOT &&
                     cfg[i + 7] == UIPROTO_BOOT_KEYBOARD;
            if (inside)
            {
                have = true;
                *interface = cfg[i + 2];
                *endpoint = 0;
            }
        }
        else if (cfg[i + 1] == UDESC_ENDPOINT && cfg[i] >= 7 && i + 7 <= n && inside && !*endpoint &&
                 (cfg[i + 2] & UE_DIR_IN) && (cfg[i + 3] & UE_XFERTYPE) == UE_INTERRUPT)
            *endpoint = cfg[i + 2];
    return have;
}

static int configuration(int fd, uint8_t *cfg, int size)
{
    struct usb_gen_descriptor g;
    memset(&g, 0, sizeof(g));
    g.ugd_data = cfg;
    g.ugd_maxlen = (uint16_t)size;
    g.ugd_config_index = USB_UNCONFIG_INDEX; /* the current configuration */
    if (ioctl(fd, USB_GET_FULL_DESC, &g) != 0)
        return 0;
    const int n = cfg[2] | cfg[3] << 8; /* wTotalLength */
    return n > size ? size : n;
}

/* the keyboard's state: its report's bytes, or -errno */
static int get_report(int fd, int interface, uint8_t *report)
{
    struct usb_ctl_request r;
    memset(&r, 0, sizeof(r));
    memset(report, 0, REPORT_BYTES);
    r.ucr_data = report;
    r.ucr_flags = USB_SHORT_XFER_OK;
    r.ucr_request.bmRequestType = UT_READ_CLASS_INTERFACE;
    r.ucr_request.bRequest = UR_GET_REPORT;
    USETW(r.ucr_request.wValue, UHID_INPUT_REPORT << 8);
    USETW(r.ucr_request.wIndex, interface);
    USETW(r.ucr_request.wLength, REPORT_BYTES);
    return ioctl(fd, USB_DO_REQUEST, &r) == 0 ? r.ucr_actlen : -errno;
}

static bool listen_next(Keyboard *k)
{
    struct usb_fs_start s;
    memset(&s, 0, sizeof(s));
    k->length[0] = sizeof(k->buffer);
    k->ep[0].status = -1;
    return ioctl(k->fd, USB_FS_START, &s) == 0;
}

static void listen_stop(Keyboard *k)
{
    if (!k->listening)
        return;
    struct usb_fs_uninit u;
    memset(&u, 0, sizeof(u));
    (void)ioctl(k->fd, USB_FS_UNINIT, &u);
    k->listening = false;
    memset(k->sent, 0, sizeof(k->sent));
}

/* usbfs on the node, with the interrupt IN endpoint at index 0, and the first report waited for */
static void listen_start(Keyboard *k)
{
    if (!k->endpoint)
        return;
    struct usb_fs_init init;
    memset(&init, 0, sizeof(init));
    memset(k->ep, 0, sizeof(k->ep));
    init.pEndpoints = k->ep;
    init.ep_index_max = 1;
    if (ioctl(k->fd, USB_FS_INIT, &init) != 0)
    {
        SwanStationPS5_log("keyboard: USB: its reports aren't listened to: USB_FS_INIT error %d", errno);
        return;
    }
    k->listening = true;
    k->frame[0] = k->buffer;
    k->ep[0].ppBuffer = k->frame;
    k->ep[0].pLength = k->length;
    k->ep[0].nFrames = 1;
    k->ep[0].flags = USB_FS_FLAG_SINGLE_SHORT_OK;
    struct usb_fs_open o;
    memset(&o, 0, sizeof(o));
    o.max_bufsize = sizeof(k->buffer);
    o.max_frames = 1;
    o.ep_no = (uint8_t)k->endpoint;
    if (ioctl(k->fd, USB_FS_OPEN, &o) != 0 || !listen_next(k))
    {
        SwanStationPS5_log("keyboard: USB: its reports aren't listened to: endpoint 0x%02x error %d", k->endpoint, errno);
        listen_stop(k);
    }
}

/* the keyboards' nodes, opened; how many. What was seen is logged when it changes. */
static int find(void)
{
    static uint8_t cfg[1024];
    static int last_seen = -1, last_err = -1;
    int seen = 0, err = 0;
    count = 0;
    for (int bus = 0; bus <= 5 && !stop; bus++)
        for (int a = 1; a <= 20 && !stop && count < KEYBOARDS_MOST; a++)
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
            Keyboard *k = &keyboards[count];
            memset(k, 0, sizeof(*k));
            k->fd = fd;
            char text[96];
            if (!keyboard_interface(cfg, configuration(fd, cfg, sizeof(cfg)), &k->interface, &k->endpoint, text, sizeof(text)))
            {
                close(fd);
                continue;
            }
            uint8_t report[REPORT_BYTES];
            const int got = get_report(fd, k->interface, report);
            listen_start(k);
            SwanStationPS5_log("keyboard: USB: %s, interface %d of%s: its state %s (%d), its reports %s (0x%02x)", path,
                               k->interface, text, got >= 3 ? "read" : "not given", got,
                               k->listening ? "listened to" : "not", k->endpoint);
            if (got < 3 && !k->listening)
            {
                close(fd);
                continue;
            }
            ++count;
        }
    if (!count && (seen != last_seen || err != last_err))
        SwanStationPS5_log("keyboard: USB: no keyboard to read among %d USB devices opened (last error %d)", seen, err);
    last_seen = count ? -1 : seen;
    last_err = err;
    return count;
}

/* a report's keys into `held`, left as it was by one that doesn't tell them; true when it holds a key */
static bool take_report(const uint8_t *report, int n, uint8_t held[256])
{
    for (int i = 2; i < n; ++i)
        if (report[i] >= 1 && report[i] <= 3)
            return false; /* too many keys held to tell them, or an error */
    bool any = false;
    memset(held, 0, 256);
    for (int i = 0; i < 8; ++i)
        any |= (held[0xE0 + i] = report[0] >> i & 1u) != 0;
    for (int i = 2; i < n; ++i)
        if (report[i])
            any = held[report[i]] = 1;
    return any;
}

/* the reports the keyboard sent since the last call, their keys kept in `hits` as well */
static void listen(Keyboard *k, uint8_t hits[256])
{
    k->sent_ms += POLL_US / 1000;
    for (int i = 0; i < 8 && k->listening; ++i)
    {
        struct usb_fs_complete c;
        memset(&c, 0, sizeof(c));
        if (ioctl(k->fd, USB_FS_COMPLETE, &c) != 0)
        {
            if (errno == EBUSY)
                break; /* none yet */
            k->ep[0].status = -errno;
        }
        if (k->ep[0].status != 0)
        {
            SwanStationPS5_log("keyboard: USB: its reports stopped (%d)", k->ep[0].status);
            listen_stop(k);
            break;
        }
        const int n = k->length[0] > REPORT_BYTES ? REPORT_BYTES : (int)k->length[0];
        if (n >= 3 && take_report(k->buffer, n, k->sent) && !k->sent_gave)
        {
            k->sent_gave = true;
            SwanStationPS5_log("keyboard: USB: keys come in its own reports (%u bytes)", (unsigned)k->length[0]);
        }
        k->sent_ms = 0;
        for (int key = 0; key < 256; ++key)
            hits[key] |= k->sent[key];
        if (!listen_next(k))
            listen_stop(k);
    }
    if (k->sent_ms >= HOLD_MS)
        memset(k->sent, 0, sizeof(k->sent));
}

/* one look at a keyboard; false once it is gone */
static bool look(Keyboard *k, uint8_t now[256], uint8_t hits[256])
{
    uint8_t report[REPORT_BYTES];
    const int got = get_report(k->fd, k->interface, report);
    k->errors = got >= 3 ? 0 : k->errors + 1;
    if (k->errors >= ERRORS_MOST && (!k->listening || got == -ENXIO))
    {
        SwanStationPS5_log("keyboard: USB: the keyboard stopped answering (%d)", got);
        return false;
    }
    if (got >= 3 && take_report(report, got, k->asked) && !k->asked_gave)
    {
        k->asked_gave = true;
        SwanStationPS5_log("keyboard: USB: keys come from its state");
        listen_stop(k); /* the console's driver gets them all again */
    }
    if (k->listening)
        listen(k, hits);
    for (int i = 0; i < 256; ++i)
        now[i] |= k->asked[i] | k->sent[i];
    return true;
}

static void close_all(void)
{
    for (int i = 0; i < count; ++i)
    {
        listen_stop(&keyboards[i]);
        close(keyboards[i].fd);
    }
    count = 0;
}

static void *keyboard_thread(void *unused)
{
    (void)unused;
    int wait = 0;
    while (!stop)
    {
        if (!count)
        {
            if (wait <= 0)
            {
                find();
                wait = SCAN_US;
            }
            wait -= POLL_US;
        }
        uint8_t now[256] = {0}, hits[256] = {0};
        bool there = count > 0;
        for (int i = 0; i < count && there; ++i)
            there = look(&keyboards[i], now, hits);
        if (!there)
        {
            memset(now, 0, sizeof(now));
            close_all(); /* one gone: they are all looked for again */
        }
        pthread_mutex_lock(&lock);
        for (int i = 0; i < 256; ++i)
            hit[i] |= (now[i] | hits[i]) && !down[i];
        memcpy(down, now, sizeof(down));
        found = there;
        pthread_mutex_unlock(&lock);
        usleep(POLL_US);
    }
    close_all();
    return NULL;
}

bool keyboard_usb_start(void)
{
    if (running)
        return true;
    stop = false;
    found = false;
    memset(down, 0, sizeof(down));
    memset(hit, 0, sizeof(hit));
    running = pthread_create(&thread, NULL, keyboard_thread, NULL) == 0;
    if (!running)
        SwanStationPS5_log("keyboard: USB: no thread");
    return running;
}

void keyboard_usb_stop(void)
{
    if (!running)
        return;
    stop = true;
    pthread_join(thread, NULL);
    running = false;
}

bool keyboard_usb_read(uint8_t held[256])
{
    pthread_mutex_lock(&lock);
    for (int i = 0; i < 256; ++i)
        held[i] = down[i] | hit[i];
    memset(hit, 0, sizeof(hit));
    const bool there = found;
    pthread_mutex_unlock(&lock);
    return there;
}
#endif
