/*
 * SwanStationPS5 - logging and path helpers.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "SwanStationPS5.h"

#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>

static FILE *log_file;

/* Writing a line to the log file and to stderr takes milliseconds on the PS5 at times: done on the main loop it made a
 * game's frame late (the speed, pacing and clock lines every 4 s). The lines go into a queue instead and a thread of
 * their own writes them, in order. The disc daemon (a payload, no threads wanted) writes them at once as before. */
#if !defined(SwanStationPS5_PAYLOAD)
#include <pthread.h>
#define LOG_QUEUE 512
static char log_queue[LOG_QUEUE][1024];
static unsigned log_head, log_tail; /* lines written / lines queued */
static pthread_mutex_t log_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t log_wake = PTHREAD_COND_INITIALIZER, log_done = PTHREAD_COND_INITIALIZER,
                      log_space = PTHREAD_COND_INITIALIZER;
static bool log_thread_on;

static void log_write_line(const char *line)
{
    fputs("[" SwanStationPS5_TITLE "] ", stderr);
    fputs(line, stderr);
    if (log_file)
    {
        fputs(line, log_file);
        fflush(log_file);
    }
}

static void *log_writer(void *arg)
{
    (void)arg;
    char line[1024];
    pthread_mutex_lock(&log_mutex);
    for (;;)
    {
        while (log_head == log_tail)
            pthread_cond_wait(&log_wake, &log_mutex);
        memcpy(line, log_queue[log_head % LOG_QUEUE], sizeof(log_queue[0]));
        ++log_head;
        pthread_cond_signal(&log_space);
        pthread_mutex_unlock(&log_mutex);
        log_write_line(line);
        pthread_mutex_lock(&log_mutex);
        if (log_head == log_tail)
            pthread_cond_broadcast(&log_done);
    }
    return NULL;
}

/* Waits until every queued line is written (the app closing, a crash report about to follow). */
void SwanStationPS5_log_flush(void)
{
    pthread_mutex_lock(&log_mutex);
    while (log_thread_on && log_head != log_tail)
        pthread_cond_wait(&log_done, &log_mutex);
    pthread_mutex_unlock(&log_mutex);
}
#else
void SwanStationPS5_log_flush(void) {}
#endif

void SwanStationPS5_log_open(const char *path)
{
    SwanStationPS5_log_flush();
    if (log_file)
        fclose(log_file);
    char old_path[SwanStationPS5_PATH_MAX];
    size_t n = strlen(path);
    if (n > 4 && !strcmp(path + n - 4, ".log") && n + 5 < sizeof(old_path))
    {
        snprintf(old_path, sizeof(old_path), "%.*s.old.log", (int)(n - 4), path);
        remove(old_path);
        rename(path, old_path);
    }
    log_file = fopen(path, "w");
#if !defined(SwanStationPS5_PAYLOAD)
    pthread_mutex_lock(&log_mutex);
    if (!log_thread_on)
    {
        pthread_t thread;
        if (pthread_create(&thread, NULL, log_writer, NULL) == 0)
        {
            pthread_detach(thread);
            log_thread_on = true;
        }
    }
    pthread_mutex_unlock(&log_mutex);
#endif
}

void SwanStationPS5_log(const char *fmt, ...)
{
    char line[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(line, sizeof(line) - 1, fmt, args);
    va_end(args);

    size_t len = strlen(line);
    if (len == 0 || line[len - 1] != '\n')
    {
        line[len++] = '\n';
        line[len] = '\0';
    }
#if !defined(SwanStationPS5_PAYLOAD)
    pthread_mutex_lock(&log_mutex);
    if (log_thread_on)
    {
        /* a full queue (a burst of lines): wait for room, as writing them here would have; no line is lost */
        while (log_tail - log_head >= LOG_QUEUE)
            pthread_cond_wait(&log_space, &log_mutex);
        memcpy(log_queue[log_tail % LOG_QUEUE], line, len + 1);
        ++log_tail;
        pthread_cond_signal(&log_wake);
        pthread_mutex_unlock(&log_mutex);
        return;
    }
    pthread_mutex_unlock(&log_mutex);
    log_write_line(line);
#else
    fprintf(stderr, "[" SwanStationPS5_TITLE "] %s", line);
    if (log_file)
    {
        fputs(line, log_file);
        fflush(log_file);
    }
#endif
}

void str_copy(char *dst, size_t size, const char *src)
{
    if (size == 0)
        return;
    size_t n = strlen(src);
    if (n >= size)
        n = size - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

void path_join(char *dst, size_t size, const char *a, const char *b)
{
    size_t la = strlen(a);
    if (la > 0 && a[la - 1] == '/')
        snprintf(dst, size, "%s%s", a, b);
    else
        snprintf(dst, size, "%s/%s", a, b);
}

bool path_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

bool path_is_dir(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

bool make_dirs(const char *path)
{
    char tmp[SwanStationPS5_PATH_MAX];
    str_copy(tmp, sizeof(tmp), path);
    for (char *p = tmp + 1; *p; ++p)
    {
        if (*p != '/')
            continue;
        *p = '\0';
        if (mkdir(tmp, 0777) != 0 && errno != EEXIST)
            return false;
        *p = '/';
    }
    return mkdir(tmp, 0777) == 0 || errno == EEXIST;
}

bool file_copy(const char *from, const char *to)
{
    FILE *in = fopen(from, "rb");
    if (!in)
        return false;
    FILE *out = fopen(to, "wb");
    bool ok = out != NULL;
    char buf[64 * 1024];
    size_t n;
    while (ok && (n = fread(buf, 1, sizeof(buf), in)) > 0)
        ok = fwrite(buf, 1, n, out) == n;
    fclose(in);
    if (out && fclose(out) != 0)
        ok = false;
    if (!ok)
        remove(to);
    return ok;
}

const char *path_ext(const char *path)
{
    const char *slash = strrchr(path, '/');
    const char *dot = strrchr(path, '.');
    if (!dot || (slash && dot < slash))
        return "";
    return dot + 1;
}

int str_icmp(const char *a, const char *b)
{
    for (;; ++a, ++b)
    {
        int ca = tolower((unsigned char)*a), cb = tolower((unsigned char)*b);
        if (ca != cb || ca == 0)
            return ca - cb;
    }
}

bool local_time(long long when, struct tm *out)
{
    time_t t = (time_t)when;
    struct tm *r = localtime(&t); /* main thread only */
    if (!r)
        return false;
    *out = *r;
    return true;
}
