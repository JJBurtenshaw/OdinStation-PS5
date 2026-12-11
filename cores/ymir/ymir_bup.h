/*
 * YmirStation - the Saturn's backup memory, for the frontend's Saves screen (src/ui/saturn_saves.inc): Ymir's own
 * reading and writing of a backup memory image (cores/ymir/ymir_libretro.cpp), as plain C. The functions work on the
 * image file and don't need the emulator running (nor should a game be running: it has the file open).
 * tools/build-ymir.sh renames them ymir_retro_bup_*, as it does the libretro API.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef YMIR_BUP_H
#define YMIR_BUP_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct
{
    char name[12];          /* the save's file name, up to 11 characters ("NIGHTS__001") */
    char comment[11];       /* its comment, up to 10 bytes: ASCII or Shift-JIS */
    unsigned char language; /* 0 Japanese, 1 English, 2 French, 3 German, 4 Spanish, 5 Italian */
    unsigned date;          /* minutes since 1980-01-01 */
    unsigned size;          /* bytes */
    unsigned blocks;        /* blocks it takes */
} YmirBupEntry;

enum
{
    YMIR_BUP_IMPORTED = 0,
    YMIR_BUP_OVERWRITTEN = 1,
    YMIR_BUP_EXISTS = 2,    /* a save of that name is there (not overwritten) */
    YMIR_BUP_NO_SPACE = 3,
    YMIR_BUP_NOT_A_SAVE = -1,
    YMIR_BUP_ERROR = -2,    /* the backup memory couldn't be opened or created */
};

/* The saves in the image at `path` (up to `max`, sorted by name) and its blocks used and in all. A missing image is an
 * empty, formatted one. -1 when it can't be read. */
int ymir_retro_bup_list(const char *path, YmirBupEntry *out, int max, int *used_blocks, int *total_blocks);
bool ymir_retro_bup_delete(const char *path, const char *name);
/* One save to a .bup file in the standard format ("Vmem" magic; Ymir, SS Save Parser and others read it). */
bool ymir_retro_bup_export(const char *path, const char *name, const char *file);
/* A .bup file ("Vmem" or Ymir's "YmBP") into the image (created and formatted when missing). */
int ymir_retro_bup_import(const char *path, const char *file, bool overwrite);

#ifdef __cplusplus
}
#endif

#endif
