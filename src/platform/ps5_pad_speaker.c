/*
 * NaomiStation - a maraca's rattle from the speaker of the DualSense being shaken (plat_pad_rattle).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * libSceAudioOut has a port for each signed-in user's controller speaker (type 4, 48 kHz, 16-bit mono). Each has a
 * thread of its own while a maraca game runs, because sceAudioOutOutput waits for the last block to be played. The
 * sound is made here: noise through a band-pass, dying away.
 */
#include "../SwanStationPS5.h"
#if defined(STATION_NAOMI)
#include "platform.h"

#include <math.h>

/* The next `count` samples of a rattle `*age` samples old; true while it can still be heard. */
bool pad_rattle_samples(int16_t *out, int count, int *age, float strength, uint32_t *seed, float state[2])
{
    const float f = 2.0f * sinf(3.14159265f * 5200.0f / 48000.0f), damping = 0.45f;
    for (int i = 0; i < count; ++i, ++*age)
    {
        const float t = (float)*age / 48000.0f;
        const float env = t < 0.004f ? t / 0.004f : expf(-(t - 0.004f) * 38.0f);
        *seed = *seed * 1664525u + 1013904223u;
        const float noise = (float)(int32_t)*seed / 2147483648.0f;
        /* a state-variable filter: state is its low and band outputs */
        state[0] += f * state[1];
        state[1] += f * (noise - state[0] - damping * state[1]);
        const float v = state[1] * env * strength * 22000.0f;
        out[i] = (int16_t)(v > 32767.0f ? 32767.0f : v < -32767.0f ? -32767.0f : v);
    }
    return *age < 48000 / 4;
}

#if defined(__PROSPERO__)
#include <pthread.h>
#include <string.h>

int sceAudioOutInit(void);
int sceAudioOutOpen(int user_id, int type, int index, uint32_t samples, uint32_t rate, uint32_t format);
int sceAudioOutOutput(int handle, const void *samples);
int sceAudioOutClose(int handle);

#define PORT_PAD_SPEAKER 4
#define GRAIN 256

static struct
{
    pthread_t thread;
    bool running;  /* the thread is there to be joined */
    int user, handle;
    float strength; /* a rattle asked for, 0 none; under `lock` */
    bool stop;      /* under `lock` */
} speakers[SwanStationPS5_MAX_PADS];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static void *speaker_run(void *arg)
{
    const int n = (int)(intptr_t)arg;
    int16_t block[GRAIN];
    float state[2] = {0, 0}, strength = 0.0f;
    uint32_t seed = 0x5a3b1u + (uint32_t)n * 7919u;
    int age = 0;
    for (;;)
    {
        pthread_mutex_lock(&lock);
        const bool stop = speakers[n].stop;
        const float asked = speakers[n].strength;
        speakers[n].strength = 0.0f;
        pthread_mutex_unlock(&lock);
        if (stop)
            break;
        if (asked > 0.0f)
            strength = asked, age = 0;
        if (strength <= 0.0f)
            memset(block, 0, sizeof(block));
        else if (!pad_rattle_samples(block, GRAIN, &age, strength, &seed, state))
            strength = 0.0f;
        const int err = sceAudioOutOutput(speakers[n].handle, block);
        if (err < 0)
        {
            SwanStationPS5_log("[pad-speaker] pad %d: stopped (0x%08x)", n + 1, (unsigned)err);
            break;
        }
    }
    sceAudioOutOutput(speakers[n].handle, NULL); /* waits for the last block */
    sceAudioOutClose(speakers[n].handle);
    return NULL;
}

static void speaker_stop(int n)
{
    if (!speakers[n].running)
        return;
    pthread_mutex_lock(&lock);
    speakers[n].stop = true;
    pthread_mutex_unlock(&lock);
    pthread_join(speakers[n].thread, NULL);
    speakers[n].running = false;
}

void plat_pad_speakers(bool on)
{
    for (int n = 0; n < SwanStationPS5_MAX_PADS; ++n)
    {
        const int user = on ? plat_pad_user(n) : -1;
        if (user == speakers[n].user && user >= 0)
            continue; /* as it was, even if it couldn't be opened: not tried each frame */
        speaker_stop(n);
        speakers[n].user = user;
        if (user < 0)
            continue;
        sceAudioOutInit(); /* (SDL's sound has already: it only says so) */
        speakers[n].handle = sceAudioOutOpen(user, PORT_PAD_SPEAKER, 0, GRAIN, 48000, 0);
        SwanStationPS5_log("[pad-speaker] pad %d: %s (0x%08x)", n + 1, speakers[n].handle < 0 ? "not opened" : "open",
                           (unsigned)speakers[n].handle);
        if (speakers[n].handle < 0)
            continue;
        speakers[n].stop = false;
        speakers[n].strength = 0.0f;
        speakers[n].running = pthread_create(&speakers[n].thread, NULL, speaker_run, (void *)(intptr_t)n) == 0;
        if (!speakers[n].running)
            sceAudioOutClose(speakers[n].handle);
    }
}

void plat_pad_rattle(int port, float strength)
{
    if (port < 0 || port >= SwanStationPS5_MAX_PADS)
        return;
    pthread_mutex_lock(&lock);
    speakers[port].strength = strength;
    pthread_mutex_unlock(&lock);
}
#else
void plat_pad_speakers(bool on)
{
    (void)on;
}

void plat_pad_rattle(int port, float strength)
{
    (void)port, (void)strength;
}
#endif
#endif
