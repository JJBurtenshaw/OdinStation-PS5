/* An arcade Station's title screens and gameplay pictures from the web, by MAME's set names: the address of a set's
 * title screen (snap false) or gameplay picture (snap true), for the shelf (src/covers.c) and Details (src/art.c).
 * False for a set the list doesn't know. Only while Download missing covers is on. */
#ifndef STATION_ARCADE_ART_H
#define STATION_ARCADE_ART_H

#include <stdbool.h>
#include <stddef.h>

bool arcade_art_url(const char *set, bool snap, char *url, size_t size);

#endif
