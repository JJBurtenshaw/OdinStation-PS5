/*
 * Station - the Saves screen of a system whose games keep one save RAM each (STATION_SAV_SAVES: TurboStation,
 * StubStation): <saves>/<game>.sav, written by src/core/host.c from the core's RETRO_MEMORY_SAVE_RAM (TurboStation's:
 * the 2 KB the CD-ROM² and the Tennokoe kept saves in). The files listed by game, the saves inside the selected one by
 * name, exported (copied to <data>/saves-export), imported (a .sav from <data>/import, by the game's name) and deleted.
 * Included by memcards_screen.c in its place: the shelf's Saves button opens it.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#define MAX_SAV_FILES 512
#define MAX_SAV_ENTRIES 32
#define MAX_SAV_IMPORTS 64

/* What a file holds, which decides what the panel on the right shows */
enum SavKind
{
    SAV_HUBM, /* the PC Engine's backup RAM (HUBM): its saves listed by name */
    SAV_RAW,  /* a cartridge's save RAM (a Mega Drive game's, StubStation's): no directory, only its size */
    SAV_BRM,  /* MegaStation: a Sega CD backup RAM or RAM cartridge (.brm): blocks used and free */
};

typedef struct
{
    char title[112]; /* the game's title, or the file's name when no game on the shelf has it */
    char name[160];  /* the file's name without its extension */
    char ext[8];     /* ".sav", or ".brm" */
    enum SavKind kind;
    char path[SwanStationPS5_PATH_MAX];
} SavFile;

static struct
{
    SavFile files[MAX_SAV_FILES];
    int count, cursor;
    float scroll, sel_y;
    enum Screen back_to;
    /* the selected file's saves (its backup RAM's directory) */
    char entries[MAX_SAV_ENTRIES][16];
    int entry_count, used, total;
    bool formatted;
    enum SavKind kind; /* the shown file's */
    int brm_saves;     /* a Sega CD backup RAM's count of saves (their names are stored encoded) */
    int shown; /* the file the entries are of (-1: none read) */
    bool picking;  /* choosing a file to import */
    bool deleting; /* asking before the file is deleted */
    char imports[MAX_SAV_IMPORTS][160];
    int import_count, import_cursor;
} P;

/* The backup RAM's directory ("HUBM", the end of the used part, then each save: its length, checksum, ID and a
 * 10-character name), as far as it reads cleanly */
static void read_entries(const SavFile *f)
{
    P.entry_count = P.used = P.total = P.brm_saves = 0;
    P.formatted = false;
    P.kind = f->kind;
    static uint8_t ram[1024 * 1024 + 1]; /* a RAM cartridge's .brm is up to 8 Mbit */
    FILE *in = fopen(f->path, "rb");
    if (!in)
        return;
    const size_t n = fread(ram, 1, sizeof(ram), in);
    fclose(in);
    P.total = (int)n;
    if (f->kind == SAV_RAW)
        return; /* nothing inside to list: the panel says how big it is */
    if (f->kind == SAV_BRM)
    {
        /* the Sega CD's format block, the last 64 bytes: "SEGA_CD_ROM" 32 bytes from the end; 48 from the end the free
         * blocks (64 bytes each, the word written four times), 40 from the end the number of saves (the same); the
         * last 3 blocks' worth hold the format and the directory, whose entries are stored encoded */
        if (n < 0x40 || n > 1024 * 1024 || memcmp(ram + n - 0x20, "SEGA_CD_ROM", 11) != 0)
            return;
        P.formatted = true;
        const int blocks = (int)(n / 64) - 3;
        const int free_blocks = ram[n - 0x30] << 8 | ram[n - 0x2f];
        P.total = blocks * 64;
        P.used = free_blocks >= 0 && free_blocks <= blocks ? (blocks - free_blocks) * 64 : 0;
        const int saves = ram[n - 0x28] << 8 | ram[n - 0x27];
        P.brm_saves = saves <= blocks ? saves : 0;
        return;
    }
    if (n > 8192)
        return;
    if (n < 16 || memcmp(ram, "HUBM", 4) != 0)
        return;
    P.formatted = true;
    const unsigned end = (unsigned)(ram[4] | ram[5] << 8);
    P.used = end >= 0x8000 && end - 0x8000 <= n ? (int)(end - 0x8000) : (int)n;
    for (size_t at = 16; at + 16 <= (size_t)P.used && P.entry_count < MAX_SAV_ENTRIES;)
    {
        const unsigned len = (unsigned)(ram[at] | ram[at + 1] << 8);
        if (len < 16 || at + len > n)
            break;
        char *name = P.entries[P.entry_count++];
        for (int k = 0; k < 10; ++k)
        {
            const uint8_t c = ram[at + 6 + k];
            name[k] = c >= 0x20 && c < 0x7f ? (char)c : (c ? '?' : ' ');
        }
        name[10] = '\0';
        for (int k = 9; k >= 0 && name[k] == ' '; --k)
            name[k] = '\0';
        if (!name[0])
            str_copy(name, 16, "-");
        at += len;
    }
}

static void sav_scan(void)
{
    P.count = 0;
    DIR *d = opendir(app.paths.saves);
    for (struct dirent *e; d && (e = readdir(d)) && P.count < MAX_SAV_FILES;)
    {
        const size_t len = strlen(e->d_name);
        if (len < 5 || len - 4 >= sizeof(P.files[0].name))
            continue;
        const bool sav = !str_icmp(e->d_name + len - 4, ".sav");
#if defined(STATION_MD)
        const bool brm = !str_icmp(e->d_name + len - 4, ".brm"); /* the Sega CD's backup RAM, and RAM cartridges */
#else
        const bool brm = false;
#endif
        if (!sav && !brm)
            continue;
        SavFile *f = &P.files[P.count++];
        snprintf(f->name, sizeof(f->name), "%.*s", (int)(len - 4), e->d_name);
        str_copy(f->ext, sizeof(f->ext), e->d_name + len - 4);
#if defined(STATION_PCE)
        f->kind = SAV_HUBM;
#else
        f->kind = brm ? SAV_BRM : SAV_RAW;
#endif
        path_join(f->path, sizeof(f->path), app.paths.saves, e->d_name);
        str_copy(f->title, sizeof(f->title), f->name);
        if (brm)
        {
            /* scd_U.brm: the one each region's games share; <size>_cart.brm: the RAM cartridge's */
            static const char *const regions[][2] = {{"scd_U", "USA"}, {"scd_E", "Europe"}, {"scd_J", "Japan"}};
            for (int r = 0; r < 3; ++r)
                if (!str_icmp(f->name, regions[r][0]))
                    snprintf(f->title, sizeof(f->title), "%s (%s)", tr("Sega CD backup RAM"), tr(regions[r][1]));
            const size_t nl = strlen(f->name);
            if (nl > 5 && !str_icmp(f->name + nl - 5, "_cart"))
                snprintf(f->title, sizeof(f->title), "%s (%.*s)", tr("Backup RAM cartridge"), (int)(nl - 5), f->name);
        }
        for (int g = 0; g < app.library.count; ++g)
        {
            const Game *game = &app.library.games[g];
            const char *base = strrchr(game->path, '/');
            char stem[160];
            snprintf(stem, sizeof(stem), "%s", base ? base + 1 : game->path);
            char *dot = strrchr(stem, '.');
            if (dot)
                *dot = '\0';
            if (!str_icmp(stem, f->name))
            {
                str_copy(f->title, sizeof(f->title), shelf_game_title(game));
                break;
            }
        }
        text_add_glyphs(f->title);
    }
    if (d)
        closedir(d);
    for (int a = 0; a < P.count; ++a)
        for (int b = a + 1; b < P.count; ++b)
            if (str_icmp(P.files[b].title, P.files[a].title) < 0)
            {
                SavFile t = P.files[a];
                P.files[a] = P.files[b];
                P.files[b] = t;
            }
    if (P.cursor >= P.count)
        P.cursor = P.count > 0 ? P.count - 1 : 0;
    P.shown = -1;
}

void memcards_open(enum Screen back_to)
{
    P.back_to = back_to;
    P.cursor = 0;
    P.scroll = 0;
    P.sel_y = 0;
    P.picking = P.deleting = false;
    sav_scan();
    /* the playing game's file, or the one of the game on the shelf */
    const Game *g = app.game ? app.game : shelf_current_game();
    const char *base = g ? strrchr(g->path, '/') : NULL;
    for (int i = 0; base && i < P.count; ++i)
        if (!strncmp(base + 1, P.files[i].name, strlen(P.files[i].name)) && base[1 + strlen(P.files[i].name)] == '.')
            P.cursor = i;
    app.screen = SCREEN_MEMCARDS;
}

/* a whole file (a backup RAM: a few KB), through a temporary one */
static bool sav_copy(const char *from, const char *to)
{
    FILE *in = fopen(from, "rb");
    if (!in)
        return false;
    static uint8_t data[64 * 1024];
    const size_t n = fread(data, 1, sizeof(data), in);
    const bool whole = feof(in) != 0;
    fclose(in);
    if (!whole || !n)
        return false;
    char temp[SwanStationPS5_PATH_MAX + 8];
    snprintf(temp, sizeof(temp), "%s.tmp", to);
    FILE *out = fopen(temp, "wb");
    bool ok = out && fwrite(data, 1, n, out) == n;
    if (out)
        ok = fclose(out) == 0 && ok;
    return ok && rename(temp, to) == 0;
}

static void export_sav(const SavFile *f)
{
    char dir[SwanStationPS5_PATH_MAX], to[SwanStationPS5_PATH_MAX], file[200], msg[SwanStationPS5_PATH_MAX + 48];
    path_join(dir, sizeof(dir), app.paths.root, "saves-export");
    make_dirs(dir);
    snprintf(file, sizeof(file), "%s%s", f->name, f->ext);
    path_join(to, sizeof(to), dir, file);
    if (sav_copy(f->path, to))
        snprintf(msg, sizeof(msg), tr("Exported to %s"), to);
    else
        str_copy(msg, sizeof(msg), tr("Export failed"));
    app_toast(msg);
}

static void list_sav_imports(void)
{
    P.import_count = 0;
    char dir[SwanStationPS5_PATH_MAX];
    path_join(dir, sizeof(dir), app.paths.root, "import");
    make_dirs(dir);
    DIR *d = opendir(dir);
    for (struct dirent *e; d && (e = readdir(d)) && P.import_count < MAX_SAV_IMPORTS;)
#if defined(STATION_MD)
        if (!str_icmp(path_ext(e->d_name), "sav") || !str_icmp(path_ext(e->d_name), "brm"))
#else
        if (!str_icmp(path_ext(e->d_name), "sav"))
#endif
            str_copy(P.imports[P.import_count++], sizeof(P.imports[0]), e->d_name);
    if (d)
        closedir(d);
    for (int a = 0; a < P.import_count; ++a)
        for (int b = a + 1; b < P.import_count; ++b)
            if (str_icmp(P.imports[b], P.imports[a]) < 0)
            {
                char t[160];
                memcpy(t, P.imports[a], sizeof(t));
                memcpy(P.imports[a], P.imports[b], sizeof(t));
                memcpy(P.imports[b], t, sizeof(t));
            }
}

/* <data>/import/<game>.sav becomes <saves>/<game>.sav: the game's file name decides whose it is */
static void import_sav(const char *name)
{
    char from[SwanStationPS5_PATH_MAX], to[SwanStationPS5_PATH_MAX], dir[SwanStationPS5_PATH_MAX], msg[256];
    path_join(dir, sizeof(dir), app.paths.root, "import");
    path_join(from, sizeof(from), dir, name);
    path_join(to, sizeof(to), app.paths.saves, name);
    if (path_exists(to))
        str_copy(msg, sizeof(msg), tr("That game already has saves: delete them first"));
    else if (make_dirs(app.paths.saves) && sav_copy(from, to))
        snprintf(msg, sizeof(msg), tr("Imported: %s"), name);
    else
        str_copy(msg, sizeof(msg), tr("Import failed"));
    app_toast(msg);
    sav_scan();
}

void memcards_screen(uint32_t pressed)
{
    if (P.picking)
    {
        if (pressed & BIT(BTN_UP) && P.import_count)
            P.import_cursor = (P.import_cursor + P.import_count - 1) % P.import_count;
        if (pressed & BIT(BTN_DOWN) && P.import_count)
            P.import_cursor = (P.import_cursor + 1) % P.import_count;
        if ((pressed & BIT(BTN_CROSS)) && P.import_count)
        {
            import_sav(P.imports[P.import_cursor]);
            P.picking = false;
            sfx_play(SFX_SELECT);
        }
        if (pressed & BIT(BTN_CIRCLE))
        {
            P.picking = false;
            sfx_play(SFX_BACK);
        }
        pressed = 0;
    }
    if (P.deleting)
    {
        if ((pressed & BIT(BTN_CROSS)) && P.count)
        {
            if (remove(P.files[P.cursor].path) == 0)
                app_toast(tr("Deleted"));
            else
                app_toast(tr("Delete failed"));
            sav_scan();
            P.deleting = false;
            sfx_play(SFX_SELECT);
        }
        if (pressed & BIT(BTN_CIRCLE))
        {
            P.deleting = false;
            sfx_play(SFX_BACK);
        }
        pressed = 0;
    }
    if (P.count)
    {
        const int before = P.cursor;
        if (pressed & BIT(BTN_UP))
            P.cursor = (P.cursor + P.count - 1) % P.count;
        if (pressed & BIT(BTN_DOWN))
            P.cursor = (P.cursor + 1) % P.count;
        if (P.cursor != before)
            sfx_play(SFX_CLICK);
        if (pressed & BIT(BTN_CROSS))
        {
            export_sav(&P.files[P.cursor]);
            sfx_play(SFX_SELECT);
        }
        if (pressed & BIT(BTN_TRIANGLE))
        {
            if (app.game)
                app_toast(tr("Quit the game first"));
            else
            {
                P.deleting = true;
                sfx_play(SFX_SELECT);
            }
        }
    }
    if (pressed & BIT(BTN_SQUARE))
    {
        if (app.game)
            app_toast(tr("Quit the game first"));
        else
        {
            list_sav_imports();
            P.import_cursor = 0;
            P.picking = true;
            sfx_play(SFX_SELECT);
        }
    }
    if (pressed & BIT(BTN_CIRCLE))
    {
        sfx_play(SFX_BACK);
        app.screen = P.back_to;
        return;
    }
    if (P.count && P.shown != P.cursor)
    {
        read_entries(&P.files[P.cursor]);
        P.shown = P.cursor;
    }

    if (app.game)
    {
        app_draw_game(40);
        draw_rect(0, 0, plat_width(), plat_height(), TH_SCRIM);
    }
    else
        shelf_backdrop();
    text_draw(TH_MARGIN, 40, 44, FONT_BOLD, TH_TEXT, ALIGN_LEFT, tr("Saves"));
    text_draw(TH_MARGIN + 2, 110, 18, FONT_REGULAR, TH_TEXT_DIM, ALIGN_LEFT,
              tr("Exported to " SwanStationPS5_DATA_ROOT "/saves-export, imported from " SwanStationPS5_DATA_ROOT "/import."));

    /* the games with saves, on the left */
    const int rows = 10;
    const float x = TH_MARGIN, w = 760, top = 170, row_h = 76;
    draw_rrect(x - 8, top - 8, w + 16, rows * row_h + 16, TH_RADIUS, TH_CARD);
    static int top_row;
    top_row = list_top_row(top_row, P.cursor, rows, P.count);
    anim_approach(&P.scroll, (float)top_row, app.dt, TH_SNAP);
    plat_set_clip((int)x - 4, (int)top - 4, (int)w + 8, (int)(rows * row_h) + 4);
    if (P.count)
    {
        const float target = top + (P.cursor - P.scroll) * row_h;
        if (P.sel_y == 0)
            P.sel_y = target;
        anim_approach(&P.sel_y, target, app.dt, TH_SNAP * 1.5f);
        draw_rrect(x, P.sel_y, w, row_h - 8, TH_RADIUS_SMALL, TH_ROW_SELECTED);
        draw_rrect_outline(x, P.sel_y, w, row_h - 8, TH_RADIUS_SMALL, 3, TH_FOCUS);
    }
    const int first = (int)floorf(P.scroll);
    for (int i = first; i < P.count && i <= first + rows; ++i)
    {
        const float y = top + (i - P.scroll) * row_h;
        text_draw_fit(x + 28, y + 8, 24, FONT_BOLD, TH_TEXT, ALIGN_LEFT, w - 56, P.files[i].title);
        text_draw_fit(x + 28, y + 40, 18, FONT_REGULAR, TH_TEXT_DIM, ALIGN_LEFT, w - 56, P.files[i].name);
    }
    plat_set_clip(0, 0, 0, 0);
    if (!P.count)
        text_draw(x + w * 0.5f, top + 300, 24, FONT_REGULAR, TH_TEXT_DIM, ALIGN_CENTER,
                  tr("No saves yet: they appear once a game saves"));

    /* the selected game's backup RAM */
    const float px = x + w + 40, pw = plat_width() - TH_MARGIN - px;
    draw_rrect(px, top - 8, pw, rows * row_h + 16, TH_RADIUS, TH_CARD);
    if (P.count)
    {
        char room[64];
        if (P.kind == SAV_RAW)
        {
            /* a cartridge's save RAM: the game's own layout, nothing to list */
            if (P.total >= 1024)
                snprintf(room, sizeof(room), tr("Save memory: %d KB"), (P.total + 1023) / 1024);
            else
                snprintf(room, sizeof(room), tr("Save memory: %d bytes"), P.total);
            text_draw(px + 32, top + 20, 24, FONT_BOLD, TH_TEXT, ALIGN_LEFT, room);
            text_draw_fit(px + 32, top + 70, 22, FONT_REGULAR, TH_TEXT_DIM, ALIGN_LEFT, pw - 64,
                          tr("The game keeps its saves in its own way: open it to see them."));
        }
        else
        {
            if (P.formatted)
                snprintf(room, sizeof(room), tr("%d of %d bytes used"), P.used, P.total);
            else
                str_copy(room, sizeof(room), tr("Not formatted yet"));
            text_draw(px + 32, top + 20, 24, FONT_BOLD, TH_TEXT, ALIGN_LEFT, room);
            const float bw = pw - 64, bh = 18, by = top + 64;
            draw_rrect(px + 32, by, bw, bh, bh * 0.5f, TH_PILL);
            if (P.total > 0 && P.used > 0)
                draw_rrect(px + 32, by, fmaxf(bh, bw * (float)P.used / (float)P.total), bh, bh * 0.5f, TH_FOCUS);
            for (int k = 0; k < P.entry_count && k < 9; ++k)
                text_draw_fit(px + 32, top + 120 + k * 60, 24, FONT_REGULAR, TH_TEXT, ALIGN_LEFT, pw - 64, P.entries[k]);
            if (P.kind == SAV_BRM && P.brm_saves > 0)
            {
                char inside[64];
                snprintf(inside, sizeof(inside), tr(P.brm_saves == 1 ? "%d save inside" : "%d saves inside"), P.brm_saves);
                text_draw(px + 32, top + 120, 24, FONT_REGULAR, TH_TEXT, ALIGN_LEFT, inside);
                text_draw_fit(px + 32, top + 170, 22, FONT_REGULAR, TH_TEXT_DIM, ALIGN_LEFT, pw - 64,
                              tr("The Sega CD keeps their names encoded: each game shows its own."));
            }
            else if (P.formatted && !P.entry_count && !P.used)
                text_draw(px + 32, top + 120, 22, FONT_REGULAR, TH_TEXT_DIM, ALIGN_LEFT, tr("No saves inside"));
        }
    }

    if (P.picking)
    {
        draw_rect(0, 0, plat_width(), plat_height(), 0xc0000000u);
        const float dw = 900, dh = 600, dx = (plat_width() - dw) * 0.5f, dy = 220;
        draw_rrect(dx, dy, dw, dh, TH_RADIUS, TH_CARD);
        text_draw(dx + 40, dy + 30, 30, FONT_BOLD, TH_TEXT, ALIGN_LEFT, tr("Import a save"));
        if (!P.import_count)
        {
            char hint[SwanStationPS5_PATH_MAX + 64];
            snprintf(hint, sizeof(hint), tr("Put .sav files in %s/import"), app.paths.root);
            text_draw_fit(dx + 40, dy + 110, 22, FONT_REGULAR, TH_TEXT_DIM, ALIGN_LEFT, dw - 80, hint);
        }
        for (int i = 0; i < P.import_count && i < 9; ++i)
        {
            const float iy = dy + 100 + i * 52;
            if (i == P.import_cursor)
                draw_rrect(dx + 24, iy - 6, dw - 48, 46, 10, TH_ROW_SELECTED);
            text_draw_fit(dx + 48, iy, 24, FONT_REGULAR, TH_TEXT, ALIGN_LEFT, dw - 96, P.imports[i]);
        }
        text_draw_fit(dx + 40, dy + dh - 50, 20, FONT_REGULAR, TH_TEXT_DIM, ALIGN_LEFT, dw - 80,
                      tr("Named like the game's file: Bonk's Adventure (USA).sav"));
    }
    if (P.deleting && P.count)
    {
        draw_rect(0, 0, plat_width(), plat_height(), 0xc0000000u);
        const float dw = 900, dh = 260, dx = (plat_width() - dw) * 0.5f, dy = 380;
        draw_rrect(dx, dy, dw, dh, TH_RADIUS, TH_CARD);
        char q[200];
        snprintf(q, sizeof(q), tr("Delete %s?"), P.files[P.cursor].title);
        text_draw_fit(dx + 40, dy + 40, 30, FONT_BOLD, TH_TEXT, ALIGN_LEFT, dw - 80, q);
        text_draw_fit(dx + 40, dy + 100, 22, FONT_REGULAR, TH_TEXT_DIM, ALIGN_LEFT, dw - 80,
                      tr("They can't be brought back unless you exported them first."));
    }

    static const int glyphs[] = {GLYPH_CROSS, GLYPH_SQUARE, GLYPH_TRIANGLE, GLYPH_CIRCLE};
    static const char *const labels[] = {"Export", "Import", "Delete", "Back"};
    static const int pick_glyphs[] = {GLYPH_CROSS, GLYPH_CIRCLE};
    static const char *const pick_labels[] = {"Import", "Back"};
    static const char *const delete_labels[] = {"Delete", "Cancel"};
    if (P.picking)
        app_draw_hints(pick_glyphs, pick_labels, 2, NULL);
    else if (P.deleting)
        app_draw_hints(pick_glyphs, delete_labels, 2, NULL);
    else if (P.count)
        app_draw_hints(glyphs, labels, 4, NULL);
    else
    {
        static const int few_glyphs[] = {GLYPH_SQUARE, GLYPH_CIRCLE};
        static const char *const few_labels[] = {"Import", "Back"};
        app_draw_hints(few_glyphs, few_labels, 2, NULL);
    }
    app_draw_toast();
}
