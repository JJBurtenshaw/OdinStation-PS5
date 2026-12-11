/*
 * YmirStation - what the shelf knows about Saturn discs, from Redump's list. See saturn_db.h.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "saturn_db.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void copy_text(char *out, size_t size, const char *text, size_t n)
{
    if (size == 0)
        return;
    if (n >= size)
        n = size - 1;
    memcpy(out, text, n);
    out[n] = '\0';
}

bool saturn_serial_key(const char *serial, char *out, size_t size)
{
    size_t w = 0;
    for (const unsigned char *p = (const unsigned char *)serial; p && *p; ++p)
    {
        if (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
            continue;
        if (!isalnum(*p) && *p != '-')
            return false;
        if (w + 1 >= size)
            return false;
        out[w++] = (char)toupper(*p);
    }
    if (size)
        out[w < size ? w : size - 1] = '\0';
    return w > 0;
}

void saturn_title(const char *name, char *out, size_t size)
{
    char buf[256];
    size_t w = 0;
    int depth = 0;
    for (const char *p = name; *p && w + 1 < sizeof(buf); ++p)
    {
        if (*p == '(' || *p == '[')
            ++depth;
        else if ((*p == ')' || *p == ']') && depth > 0)
            --depth;
        else if (depth == 0)
            buf[w++] = *p;
    }
    buf[w] = '\0';
    /* spaces the tags leave: doubled, and at either end */
    char tidy[256];
    size_t t = 0;
    for (size_t i = 0; buf[i] && t + 1 < sizeof(tidy); ++i)
        if (!(buf[i] == ' ' && (t == 0 || tidy[t - 1] == ' ')))
            tidy[t++] = buf[i];
    while (t > 0 && tidy[t - 1] == ' ')
        --t;
    copy_text(out, size, tidy, t);
}

static const char *const REGIONS[] = {"USA",     "Japan",  "Europe", "Asia",      "Korea",  "Taiwan", "Brazil",
                                      "World",   "Germany", "France", "Spain",     "Italy",  "UK",     "Netherlands",
                                      "Sweden",  "Australia"};

static bool is_region(const char *word, size_t n)
{
    for (size_t i = 0; i < sizeof(REGIONS) / sizeof(REGIONS[0]); ++i)
        if (strlen(REGIONS[i]) == n && !strncmp(REGIONS[i], word, n))
            return true;
    return false;
}

void saturn_name_region(const char *name, char *out, size_t size)
{
    if (size)
        out[0] = '\0';
    for (const char *open = strchr(name, '('); open; open = strchr(open + 1, '('))
    {
        const char *close = strchr(open, ')');
        if (!close)
            return;
        /* "(USA, Europe)": the group is a region list when its first word is a region */
        const char *word = open + 1;
        size_t n = strcspn(word, ",)");
        if (is_region(word, n))
        {
            copy_text(out, size, word, n);
            return;
        }
    }
}

static bool ends_with(const char *s, const char *tail)
{
    size_t a = strlen(s), b = strlen(tail);
    return a >= b && !strcmp(s + a - b, tail);
}

int saturn_region_code(const char *region, const char *serial)
{
    static const char *const usa[] = {"USA", "Brazil", "World"};
    static const char *const europe[] = {"Europe", "Germany", "France", "Spain", "Italy",
                                         "UK",     "Netherlands", "Sweden", "Australia"};
    static const char *const japan[] = {"Japan", "Asia", "Korea", "Taiwan"};
    if (region && region[0])
    {
        for (size_t i = 0; i < sizeof(usa) / sizeof(usa[0]); ++i)
            if (!strcmp(region, usa[i]))
                return 1;
        for (size_t i = 0; i < sizeof(europe) / sizeof(europe[0]); ++i)
            if (!strcmp(region, europe[i]))
                return 2;
        for (size_t i = 0; i < sizeof(japan) / sizeof(japan[0]); ++i)
            if (!strcmp(region, japan[i]))
                return 3;
    }
    char key[32];
    if (!serial || !saturn_serial_key(serial, key, sizeof(key)))
        return 0;
    /* Sega's own codes and the licensees' suffixes: -50 Europe, G Japan, H North America; GS-, HSS- and SGS- are
     * Sega Japan's, MK- Sega of America's. */
    if (strstr(key, "-50"))
        return 2;
    if (!strncmp(key, "GS-", 3) || !strncmp(key, "HSS-", 4) || !strncmp(key, "SGS-", 4) || ends_with(key, "G"))
        return 3;
    if (!strncmp(key, "MK-", 3) || ends_with(key, "H"))
        return 1;
    return 0;
}

void saturn_thumbnail_name(const char *name, char *out, size_t size)
{
    size_t w = 0;
    for (const char *p = name; *p && w + 1 < size; ++p)
        out[w++] = strchr("&*/:`<>?\\|\"", *p) ? '_' : *p;
    if (size)
        out[w] = '\0';
}

bool saturn_without_disc(const char *name, char *out, size_t size)
{
    const char *at = strstr(name, " (Disc ");
    if (!at)
        return false;
    const char *close = strchr(at, ')');
    if (!close)
        return false;
    char buf[256];
    size_t head = (size_t)(at - name);
    if (head >= sizeof(buf))
        return false;
    memcpy(buf, name, head);
    snprintf(buf + head, sizeof(buf) - head, "%s", close + 1);
    copy_text(out, size, buf, strlen(buf));
    return true;
}

/* ---------------------------------------------------------------- the .dat */

typedef struct
{
    char key[24];
    char name[200];
    int rank; /* lower is better for the product number's name */
} Entry;

static int name_rank(const char *name)
{
    int rank = 0;
    if (strstr(name, "(Disc ") && !strstr(name, "(Disc 1)"))
        rank += 4;
    static const char *const tags[] = {"(Rev ", "(Beta", "(Demo", "(Proto", "(Sample", "(Kiosk", "(Taikenban"};
    for (size_t i = 0; i < sizeof(tags) / sizeof(tags[0]); ++i)
        if (strstr(name, tags[i]))
        {
            rank += 2;
            break;
        }
    return rank;
}

static int cmp_entries(const void *a, const void *b)
{
    const Entry *x = a, *y = b;
    int c = strcmp(x->key, y->key);
    if (c)
        return c;
    if (x->rank != y->rank)
        return x->rank - y->rank;
    size_t lx = strlen(x->name), ly = strlen(y->name);
    if (lx != ly)
        return lx < ly ? -1 : 1;
    return strcmp(x->name, y->name);
}

/* The quoted value after `field` on one line of a game block (`name "..."`), else false. */
static bool quoted(const char *line, const char *field, char *out, size_t size)
{
    while (*line == ' ' || *line == '\t')
        ++line;
    size_t n = strlen(field);
    if (strncmp(line, field, n) || line[n] != ' ')
        return false;
    const char *open = strchr(line + n, '"');
    const char *close = open ? strrchr(open + 1, '"') : NULL;
    if (!open || !close)
        return false;
    copy_text(out, size, open + 1, (size_t)(close - open - 1));
    return true;
}

static bool add_entry(Entry **entries, int *count, int *cap, const char *key, const char *name)
{
    if (*count == *cap)
    {
        int more = *cap ? *cap * 2 : 1024;
        Entry *grown = realloc(*entries, sizeof(Entry) * (size_t)more);
        if (!grown)
            return false;
        *entries = grown;
        *cap = more;
    }
    Entry *e = &(*entries)[(*count)++];
    copy_text(e->key, sizeof(e->key), key, strlen(key));
    copy_text(e->name, sizeof(e->name), name, strlen(name));
    e->rank = name_rank(name);
    return true;
}

int saturn_dat_index(const char *dat_path, const char *index_path)
{
    FILE *f = fopen(dat_path, "r");
    if (!f)
        return -1;
    Entry *entries = NULL;
    int count = 0, cap = 0;
    char line[1024], name[200] = "", serials[200] = "";
    bool in_game = false, ok = true;
    while (ok && fgets(line, sizeof(line), f))
    {
        line[strcspn(line, "\r\n")] = '\0';
        if (!in_game)
        {
            in_game = !strncmp(line, "game (", 6);
            name[0] = serials[0] = '\0';
            continue;
        }
        if (line[0] == ')') /* the game block's end */
        {
            in_game = false;
            /* "serial "T-8111G, T-8111G-01"": every code the disc carries */
            for (char *s = serials; ok && *s;)
            {
                char *end = strchr(s, ',');
                if (end)
                    *end = '\0';
                char key[24];
                if (name[0] && saturn_serial_key(s, key, sizeof(key)))
                    ok = add_entry(&entries, &count, &cap, key, name);
                if (!end)
                    break;
                s = end + 1;
            }
            continue;
        }
        /* the block's own name and serial lines (a rom line starts "rom (" and is skipped) */
        if (!quoted(line, "name", name, sizeof(name)))
            quoted(line, "serial", serials, sizeof(serials));
    }
    fclose(f);
    if (!ok)
    {
        free(entries);
        return -1;
    }

    qsort(entries, (size_t)count, sizeof(Entry), cmp_entries);
    char temp[1024];
    snprintf(temp, sizeof(temp), "%s.tmp", index_path);
    FILE *out = fopen(temp, "w");
    if (!out)
    {
        free(entries);
        return -1;
    }
    fprintf(out, "%s\n", SATURN_DB_HEADER);
    int written = 0;
    for (int i = 0; i < count; ++i)
    {
        if (i > 0 && !strcmp(entries[i].key, entries[i - 1].key))
            continue; /* the best name of this product number is already out */
        char title[200], region[24];
        saturn_title(entries[i].name, title, sizeof(title));
        saturn_name_region(entries[i].name, region, sizeof(region));
        fprintf(out, "%s\t%s\t\t0\t\t\t0\t0\t0\t\t%s\t%s\n", entries[i].key, title, entries[i].name, region);
        ++written;
    }
    free(entries);
    if (fclose(out) != 0 || rename(temp, index_path) != 0)
    {
        remove(temp);
        return -1;
    }
    return written;
}
