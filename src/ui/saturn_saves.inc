/*
 * YmirStation - the Saves screen: the Saturn's backup memories (each game's own, <saves>/backup/<product number>.bup,
 * and the shared one, <saves>/ymir_internal.bup, as on the console; their cartridges too), switched with L1 / R1,
 * their saves listed with their comments and dates, exported one by one as .bup files (the standard format other
 * Saturn tools read) to <data>/saves-export, imported from <data>/import, copied or moved to another memory, and
 * deleted. Cross ticks saves; Options acts on the ticked ones (or the highlighted one when none is).
 * Ymir reads and writes the memory (cores/ymir/ymir_bup.h). Included by memcards_screen.c in its place: the shelf's
 * Saves button opens it (memcards_open).
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "../../cores/ymir/ymir_bup.h"

#define MAX_SAVES 256
#define MAX_BUP_IMPORTS 64
#define MAX_MEMORIES 512

typedef struct
{
    char title[112]; /* "Shared", or the game's title ("(cartridge)" after a cartridge's) */
    char key[40];    /* the file's name without .bup: the product number, "ymir_internal"... */
    char path[SwanStationPS5_PATH_MAX];
} Memory;

static struct
{
    YmirBupEntry saves[MAX_SAVES];
    char comments[MAX_SAVES][48]; /* the comments as UTF-8 (they are Shift-JIS) */
    int count, used, total, cursor;
    bool readable;
    float scroll, sel_y;
    enum Screen back_to;
    char path[SwanStationPS5_PATH_MAX];
    Memory memories[MAX_MEMORIES];
    int memory_count, memory; /* the one shown */
    bool ticked[MAX_SAVES]; /* the saves an action applies to (none: the highlighted one) */
    int ticked_count;
    bool picking;  /* choosing a file to import */
    bool deleting; /* asking before the saves are deleted */
    bool acting;   /* the actions menu (Options) */
    int act_cursor;
    bool copying;  /* choosing the memory to copy or move the saves to */
    bool moving;   /* ...and then deleting them here */
    int copy_cursor;
    char imports[MAX_BUP_IMPORTS][128];
    int import_count, import_cursor;
} V;

/* The memories there are: the shared one (and its cartridge), then each game's, by title */
static void memories_scan(void)
{
    V.memory_count = 0;
    static const char *const shared[][2] = {{"ymir_internal", "Shared"}, {"ymir_cartridge", "Shared (cartridge)"}};
    for (int i = 0; i < 2; ++i)
    {
        Memory *m = &V.memories[V.memory_count];
        char file[48];
        snprintf(file, sizeof(file), "%s.bup", shared[i][0]);
        path_join(m->path, sizeof(m->path), app.paths.saves, file);
        if (i > 0 && !path_exists(m->path))
            continue; /* the shared cartridge only once a game had one */
        str_copy(m->key, sizeof(m->key), shared[i][0]);
        str_copy(m->title, sizeof(m->title), tr(shared[i][1]));
        ++V.memory_count;
    }
    const int first_game = V.memory_count;
    char dir[SwanStationPS5_PATH_MAX];
    path_join(dir, sizeof(dir), app.paths.saves, "backup");
    DIR *d = opendir(dir);
    for (struct dirent *e; d && (e = readdir(d)) && V.memory_count < MAX_MEMORIES;)
    {
        const size_t len = strlen(e->d_name);
        if (len < 5 || len - 4 >= sizeof(V.memories[0].key) || str_icmp(e->d_name + len - 4, ".bup") != 0)
            continue;
        Memory *m = &V.memories[V.memory_count++];
        snprintf(m->key, sizeof(m->key), "%.*s", (int)(len - 4), e->d_name);
        path_join(m->path, sizeof(m->path), dir, e->d_name);
        char product[40];
        str_copy(product, sizeof(product), m->key);
        const bool cartridge = strlen(product) > 10 && !strcmp(product + strlen(product) - 10, "-cartridge");
        if (cartridge)
            product[strlen(product) - 10] = '\0';
        const char *title = product;
        for (int g = 0; g < app.library.count; ++g)
            if (!str_icmp(app.library.games[g].serial, product))
            {
                title = shelf_game_title(&app.library.games[g]);
                break;
            }
        snprintf(m->title, sizeof(m->title), cartridge ? "%s (%s)" : "%s", title, tr("cartridge"));
        text_add_glyphs(m->title);
    }
    if (d)
        closedir(d);
    for (int a = first_game; a < V.memory_count; ++a)
        for (int b = a + 1; b < V.memory_count; ++b)
            if (str_icmp(V.memories[b].title, V.memories[a].title) < 0)
            {
                Memory t = V.memories[a];
                V.memories[a] = V.memories[b];
                V.memories[b] = t;
            }
}

static void saves_scan(void)
{
    if (V.memory < 0 || V.memory >= V.memory_count)
        V.memory = 0;
    str_copy(V.path, sizeof(V.path), V.memories[V.memory].path);
    int n = ymir_retro_bup_list(V.path, V.saves, MAX_SAVES, &V.used, &V.total);
    V.readable = n >= 0;
    V.count = n > 0 ? n : 0;
    memset(V.ticked, 0, sizeof(V.ticked)); /* the list may have changed: nothing ticked */
    V.ticked_count = 0;
    for (int i = 0; i < V.count; ++i)
    {
        sjis_to_utf8((const uint8_t *)V.saves[i].comment, sizeof(V.saves[i].comment), V.comments[i],
                     sizeof(V.comments[i]));
        text_add_glyphs(V.comments[i]);
    }
    if (V.cursor >= V.count)
        V.cursor = V.count > 0 ? V.count - 1 : 0;
}

void memcards_open(enum Screen back_to)
{
    V.back_to = back_to;
    V.cursor = 0;
    V.scroll = 0;
    V.sel_y = 0;
    V.picking = V.deleting = V.copying = V.acting = false;
    memories_scan();
    /* the playing game's memory, or the one of the game on the shelf; else the shared one */
    const Game *g = app.game ? app.game : shelf_current_game();
    V.memory = 0;
    for (int i = 0; g && g->serial[0] && i < V.memory_count; ++i)
        if (!str_icmp(V.memories[i].key, g->serial))
            V.memory = i;
    saves_scan();
    app.screen = SCREEN_MEMCARDS;
}

/* "1997-03-14 18:05" from minutes since 1980-01-01 */
static void save_date(unsigned minutes, char *out, size_t size)
{
    long days = (long)(minutes / 1440u) + 3652; /* 1970-01-01 to 1980-01-01 */
    /* days since 1970 -> the civil date (Howard Hinnant's algorithm) */
    days += 719468;
    const long era = days / 146097, doe = days - era * 146097;
    const long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const long doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    const long d = doy - (153 * mp + 2) / 5 + 1, m = mp < 10 ? mp + 3 : mp - 9, y = yoe + era * 400 + (m <= 2);
    snprintf(out, size, "%04ld-%02ld-%02ld %02u:%02u", y, m, d, (minutes / 60u) % 24u, minutes % 60u);
}

static const char *save_language(unsigned language)
{
    static const char *const names[] = {"Japanese", "English", "French", "German", "Spanish", "Italian"};
    return language < 6 ? tr(names[language]) : "?";
}

/* The saves an action applies to: the ticked ones, or the highlighted one when none is */
static int selection(int out[MAX_SAVES])
{
    int n = 0;
    for (int i = 0; i < V.count; ++i)
        if (V.ticked[i])
            out[n++] = i;
    if (!n && V.count)
        out[n++] = V.cursor;
    return n;
}

static void export_saves(void)
{
    int sel[MAX_SAVES];
    const int n = selection(sel);
    char dir[SwanStationPS5_PATH_MAX], to[SwanStationPS5_PATH_MAX], file[32], msg[SwanStationPS5_PATH_MAX + 48];
    path_join(dir, sizeof(dir), app.paths.root, "saves-export");
    make_dirs(dir);
    int done = 0;
    for (int k = 0; k < n; ++k)
    {
        snprintf(file, sizeof(file), "%s.bup", V.saves[sel[k]].name);
        path_join(to, sizeof(to), dir, file);
        done += ymir_retro_bup_export(V.path, V.saves[sel[k]].name, to);
    }
    if (n == 1 && done)
        snprintf(msg, sizeof(msg), tr("Exported to %s"), to);
    else if (done)
        snprintf(msg, sizeof(msg), tr("Exported %d saves to %s"), done, dir);
    else
        str_copy(msg, sizeof(msg), tr("Export failed"));
    app_toast(msg);
}

/* The saves copied (or moved) to another memory: each exported to a file, then imported there; a move deletes it
 * here only once it is there */
static void copy_saves(const Memory *to, bool move)
{
    int sel[MAX_SAVES];
    const int n = selection(sel);
    char temp[SwanStationPS5_PATH_MAX], msg[256], name[16] = "";
    path_join(temp, sizeof(temp), app.paths.cache, "save-copy.bup");
    make_dirs(app.paths.cache);
    int done = 0, last = YMIR_BUP_ERROR;
    for (int k = 0; k < n; ++k)
    {
        const YmirBupEntry *e = &V.saves[sel[k]];
        last = YMIR_BUP_ERROR;
        if (ymir_retro_bup_export(V.path, e->name, temp))
            last = ymir_retro_bup_import(to->path, temp, false);
        remove(temp);
        if (last == YMIR_BUP_IMPORTED || last == YMIR_BUP_OVERWRITTEN)
        {
            ++done;
            if (move)
                ymir_retro_bup_delete(V.path, e->name);
        }
        str_copy(name, sizeof(name), e->name);
    }
    if (n == 1)
        switch (last)
        {
        case YMIR_BUP_IMPORTED:
        case YMIR_BUP_OVERWRITTEN: snprintf(msg, sizeof(msg), tr(move ? "Moved %s to %s" : "Copied %s to %s"), name, to->title); break;
        case YMIR_BUP_EXISTS: snprintf(msg, sizeof(msg), tr("%s already has a save of that name"), to->title); break;
        case YMIR_BUP_NO_SPACE: snprintf(msg, sizeof(msg), tr("Not enough room in %s"), to->title); break;
        default: str_copy(msg, sizeof(msg), tr("The copy failed")); break;
        }
    else if (done == n)
        snprintf(msg, sizeof(msg), tr(move ? "Moved %d saves to %s" : "Copied %d saves to %s"), done, to->title);
    else
        snprintf(msg, sizeof(msg),
                 tr(move ? "Moved %d of %d saves to %s (the others: already there, or no room)"
                         : "Copied %d of %d saves to %s (the others: already there, or no room)"),
                 done, n, to->title);
    app_toast(msg);
    if (move)
        saves_scan();
}

static void delete_saves(void)
{
    int sel[MAX_SAVES];
    const int n = selection(sel);
    char msg[64];
    int done = 0;
    for (int k = 0; k < n; ++k)
        done += ymir_retro_bup_delete(V.path, V.saves[sel[k]].name);
    if (n == 1)
        snprintf(msg, sizeof(msg), done ? tr("Deleted %s") : tr("Couldn't delete %s"), V.saves[sel[0]].name);
    else
        snprintf(msg, sizeof(msg), tr("Deleted %d saves"), done);
    app_toast(msg);
    saves_scan();
}

/* The actions menu: what it offers here */
enum SaveAction
{
    ACT_EXPORT,
    ACT_COPY,
    ACT_MOVE,
    ACT_DELETE,
    ACT_TICK_ALL
};

static int actions_list(int out[5])
{
    int n = 0;
    out[n++] = ACT_EXPORT;
    if (V.memory_count > 1)
    {
        out[n++] = ACT_COPY;
        out[n++] = ACT_MOVE;
    }
    out[n++] = ACT_DELETE;
    out[n++] = ACT_TICK_ALL;
    return n;
}

static const char *action_name(int action)
{
    switch (action)
    {
    case ACT_EXPORT: return tr("Export");
    case ACT_COPY: return tr("Copy to");
    case ACT_MOVE: return tr("Move to");
    case ACT_DELETE: return tr("Delete");
    default: return tr(V.ticked_count == V.count ? "Untick all" : "Tick all");
    }
}

/* "YSTEST_0001" or "3 saves": what an action applies to */
static void selection_name(char *out, size_t size)
{
    int sel[MAX_SAVES];
    const int n = selection(sel);
    if (n == 1)
        str_copy(out, size, V.saves[sel[0]].name);
    else
        snprintf(out, size, tr("%d saves"), n);
}

static void list_bup_imports(void)
{
    V.import_count = 0;
    char dir[SwanStationPS5_PATH_MAX];
    path_join(dir, sizeof(dir), app.paths.root, "import");
    make_dirs(dir);
    DIR *d = opendir(dir);
    if (!d)
        return;
    struct dirent *e;
    while ((e = readdir(d)) && V.import_count < MAX_BUP_IMPORTS)
        if (!str_icmp(path_ext(e->d_name), "bup") || !str_icmp(path_ext(e->d_name), "ymbup"))
            str_copy(V.imports[V.import_count++], sizeof(V.imports[0]), e->d_name);
    closedir(d);
    /* by name */
    for (int a = 0; a < V.import_count; ++a)
        for (int b = a + 1; b < V.import_count; ++b)
            if (str_icmp(V.imports[b], V.imports[a]) < 0)
            {
                char t[128];
                memcpy(t, V.imports[a], sizeof(t));
                memcpy(V.imports[a], V.imports[b], sizeof(t));
                memcpy(V.imports[b], t, sizeof(t));
            }
}

static void import_save(const char *name)
{
    char dir[SwanStationPS5_PATH_MAX], from[SwanStationPS5_PATH_MAX], msg[256];
    path_join(dir, sizeof(dir), app.paths.root, "import");
    path_join(from, sizeof(from), dir, name);
    switch (ymir_retro_bup_import(V.path, from, false))
    {
    case YMIR_BUP_IMPORTED:
    case YMIR_BUP_OVERWRITTEN:
        snprintf(msg, sizeof(msg), tr("Imported: %s"), name);
        break;
    case YMIR_BUP_EXISTS: str_copy(msg, sizeof(msg), tr("A save of that name is already here: delete it first")); break;
    case YMIR_BUP_NO_SPACE: str_copy(msg, sizeof(msg), tr("Not enough room in the backup memory")); break;
    case YMIR_BUP_NOT_A_SAVE: str_copy(msg, sizeof(msg), tr("That file isn't a Saturn save (.bup)")); break;
    default: str_copy(msg, sizeof(msg), tr("The backup memory couldn't be opened")); break;
    }
    app_toast(msg);
    saves_scan();
}

void memcards_screen(uint32_t pressed)
{
    if (V.picking)
    {
        if (pressed & BIT(BTN_UP) && V.import_count)
            V.import_cursor = (V.import_cursor + V.import_count - 1) % V.import_count;
        if (pressed & BIT(BTN_DOWN) && V.import_count)
            V.import_cursor = (V.import_cursor + 1) % V.import_count;
        if ((pressed & BIT(BTN_CROSS)) && V.import_count)
        {
            import_save(V.imports[V.import_cursor]);
            V.picking = false;
            sfx_play(SFX_SELECT);
        }
        if (pressed & BIT(BTN_CIRCLE))
        {
            V.picking = false;
            sfx_play(SFX_BACK);
        }
        pressed = 0;
    }
    if (V.copying)
    {
        const int targets = V.memory_count - 1; /* every memory but the one shown */
        if (pressed & BIT(BTN_UP) && targets > 0)
            V.copy_cursor = (V.copy_cursor + targets - 1) % targets;
        if (pressed & BIT(BTN_DOWN) && targets > 0)
            V.copy_cursor = (V.copy_cursor + 1) % targets;
        if ((pressed & BIT(BTN_CROSS)) && targets > 0 && V.count)
        {
            const int to = V.copy_cursor + (V.copy_cursor >= V.memory);
            copy_saves(&V.memories[to], V.moving);
            V.copying = false;
            sfx_play(SFX_SELECT);
        }
        if (pressed & BIT(BTN_CIRCLE))
        {
            V.copying = false;
            sfx_play(SFX_BACK);
        }
        pressed = 0;
    }
    if (V.deleting)
    {
        if ((pressed & BIT(BTN_CROSS)) && V.count)
        {
            delete_saves();
            V.deleting = false;
            sfx_play(SFX_SELECT);
        }
        if (pressed & BIT(BTN_CIRCLE))
        {
            V.deleting = false;
            sfx_play(SFX_BACK);
        }
        pressed = 0;
    }
    if (V.acting)
    {
        int actions[5];
        const int n = actions_list(actions);
        if (pressed & BIT(BTN_UP))
            V.act_cursor = (V.act_cursor + n - 1) % n;
        if (pressed & BIT(BTN_DOWN))
            V.act_cursor = (V.act_cursor + 1) % n;
        if ((pressed & BIT(BTN_CROSS)) && V.count)
        {
            const int action = actions[V.act_cursor % n];
            V.acting = false;
            sfx_play(SFX_SELECT);
            /* the memory may be in use by the game: only exporting and ticking while one runs */
            if (app.game && action != ACT_EXPORT && action != ACT_TICK_ALL)
                app_toast(tr("Quit the game first"));
            else if (action == ACT_EXPORT)
                export_saves();
            else if (action == ACT_COPY || action == ACT_MOVE)
            {
                V.copying = true;
                V.moving = action == ACT_MOVE;
                V.copy_cursor = 0;
            }
            else if (action == ACT_DELETE)
                V.deleting = true;
            else
            {
                const bool tick = V.ticked_count != V.count;
                for (int i = 0; i < V.count; ++i)
                    V.ticked[i] = tick;
                V.ticked_count = tick ? V.count : 0;
            }
        }
        if (pressed & (BIT(BTN_CIRCLE) | BIT(BTN_START)))
        {
            V.acting = false;
            sfx_play(SFX_BACK);
        }
        pressed = 0;
    }
    if ((pressed & (BIT(BTN_L1) | BIT(BTN_R1))) && V.memory_count > 1)
    {
        V.memory = (V.memory + ((pressed & BIT(BTN_R1)) ? 1 : V.memory_count - 1)) % V.memory_count;
        V.cursor = 0;
        V.sel_y = 0;
        saves_scan();
        sfx_play(SFX_CLICK);
    }
    if (V.count)
    {
        int before = V.cursor;
        if (pressed & BIT(BTN_UP))
            V.cursor = (V.cursor + V.count - 1) % V.count;
        if (pressed & BIT(BTN_DOWN))
            V.cursor = (V.cursor + 1) % V.count;
        if (V.cursor != before)
            sfx_play(SFX_CLICK);
        if (pressed & BIT(BTN_CROSS))
        {
            V.ticked[V.cursor] = !V.ticked[V.cursor];
            V.ticked_count += V.ticked[V.cursor] ? 1 : -1;
            sfx_play(SFX_CLICK);
        }
        if (pressed & BIT(BTN_START))
        {
            V.acting = true;
            V.act_cursor = 0;
            sfx_play(SFX_SELECT);
        }
        if (pressed & BIT(BTN_TRIANGLE))
        {
            if (app.game)
                app_toast(tr("Quit the game first"));
            else
            {
                V.deleting = true;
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
            list_bup_imports();
            V.import_cursor = 0;
            V.picking = true;
            sfx_play(SFX_SELECT);
        }
    }
    if (pressed & BIT(BTN_CIRCLE))
    {
        sfx_play(SFX_BACK);
        app.screen = V.back_to;
        return;
    }

    if (app.game)
    {
        app_draw_game(40);
        draw_rect(0, 0, plat_width(), plat_height(), TH_SCRIM);
    }
    else
        shelf_backdrop();
    text_draw(TH_MARGIN, 40, 44, FONT_BOLD, TH_TEXT, ALIGN_LEFT, tr("Saturn backup memory"));
    {
        char which[160];
        snprintf(which, sizeof(which), V.memory_count > 1 ? "%s  (%d / %d)" : "%s", V.memories[V.memory].title,
                 V.memory + 1, V.memory_count);
        text_draw_fit(TH_MARGIN + 2, 100, 26, FONT_BOLD, TH_FOCUS, ALIGN_LEFT, plat_width() - 2 * TH_MARGIN, which);
    }

    /* the saves, on the left */
    const int rows = 10;
    const float x = TH_MARGIN, w = 760, top = 170, row_h = 76;
    text_draw(TH_MARGIN + 2, 140, 18, FONT_REGULAR, TH_TEXT_DIM, ALIGN_LEFT,
              tr("Exported to " SwanStationPS5_DATA_ROOT "/saves-export, imported from " SwanStationPS5_DATA_ROOT "/import."));
    if (V.ticked_count)
    {
        char ticked[48];
        snprintf(ticked, sizeof(ticked), tr("%d ticked"), V.ticked_count);
        text_draw(x + w, 138, 22, FONT_BOLD, TH_FOCUS, ALIGN_RIGHT, ticked);
    }
    draw_rrect(x - 8, top - 8, w + 16, rows * row_h + 16, TH_RADIUS, TH_CARD);
    static int top_row;
    top_row = list_top_row(top_row, V.cursor, rows, V.count);
    anim_approach(&V.scroll, (float)top_row, app.dt, TH_SNAP);
    plat_set_clip((int)x - 4, (int)top - 4, (int)w + 8, (int)(rows * row_h) + 4);
    if (V.count)
    {
        float target = top + (V.cursor - V.scroll) * row_h;
        if (V.sel_y == 0)
            V.sel_y = target;
        anim_approach(&V.sel_y, target, app.dt, TH_SNAP * 1.5f);
        draw_rrect(x, V.sel_y, w, row_h - 8, TH_RADIUS_SMALL, TH_ROW_SELECTED);
        draw_rrect_outline(x, V.sel_y, w, row_h - 8, TH_RADIUS_SMALL, 3, TH_FOCUS);
    }
    int first = (int)floorf(V.scroll);
    for (int i = first; i < V.count && i <= first + rows; ++i)
    {
        const YmirBupEntry *e = &V.saves[i];
        float y = top + (i - V.scroll) * row_h;
        /* the tick box */
        const float bx = x + 22, by = y + 20, bs = 30;
        if (V.ticked[i])
        {
            draw_rrect(bx, by, bs, bs, 7, TH_FOCUS);
            icon_draw(ICON_CHECK, bx + 3, by + 3, 24, theme.light ? 0xffffffffu : TH_BG);
        }
        else
            draw_rrect_outline(bx, by, bs, bs, 7, 2, TH_TEXT_DIM);
        text_draw_fit(x + 70, y + 8, 24, FONT_BOLD, TH_TEXT, ALIGN_LEFT, w - 260, e->name);
        text_draw_fit(x + 70, y + 40, 18, FONT_REGULAR, TH_TEXT_DIM, ALIGN_LEFT, w - 260, V.comments[i]);
        char blocks[32];
        snprintf(blocks, sizeof(blocks), tr(e->blocks == 1 ? "%u block" : "%u blocks"), e->blocks);
        text_draw(x + w - 20, y + 22, 20, FONT_REGULAR, TH_TEXT_SOFT, ALIGN_RIGHT, blocks);
    }
    plat_set_clip(0, 0, 0, 0);
    if (!V.count)
        text_draw(x + w * 0.5f, top + 300, 24, FONT_REGULAR, TH_TEXT_DIM, ALIGN_CENTER,
                  V.readable ? tr("No saves yet: they appear once a game saves") : tr("The backup memory couldn't be read"));

    /* the memory's room, and the selected save */
    const float px = x + w + 40, pw = plat_width() - TH_MARGIN - px;
    draw_rrect(px, top - 8, pw, rows * row_h + 16, TH_RADIUS, TH_CARD);
    {
        char room[64];
        snprintf(room, sizeof(room), tr("%d of %d blocks used"), V.used, V.total);
        text_draw(px + 32, top + 20, 24, FONT_BOLD, TH_TEXT, ALIGN_LEFT, room);
        const float bw = pw - 64, bh = 18, by = top + 64;
        draw_rrect(px + 32, by, bw, bh, bh * 0.5f, TH_PILL);
        if (V.total > 0 && V.used > 0)
            draw_rrect(px + 32, by, fmaxf(bh, bw * (float)V.used / (float)V.total), bh, bh * 0.5f, TH_FOCUS);
    }
    if (V.count)
    {
        const YmirBupEntry *e = &V.saves[V.cursor];
        char date[32], size[48];
        save_date(e->date, date, sizeof(date));
        snprintf(size, sizeof(size), tr(e->blocks == 1 ? "%u bytes, %u block" : "%u bytes, %u blocks"), e->size,
                 e->blocks);
        const char *labels[] = {"File", "Comment", "Saved", "Language", "Size"};
        const char *values[] = {e->name, V.comments[V.cursor], date, save_language(e->language), size};
        for (int k = 0; k < 5; ++k)
        {
            const float ly = top + 130 + k * 74;
            text_draw(px + 32, ly, 20, FONT_REGULAR, TH_TEXT_DIM, ALIGN_LEFT, tr(labels[k]));
            text_draw_fit(px + 32, ly + 28, 26, FONT_BOLD, TH_TEXT, ALIGN_LEFT, pw - 64, values[k]);
        }
    }

    if (V.picking)
    {
        draw_rect(0, 0, plat_width(), plat_height(), 0xc0000000u);
        const float dw = 900, dh = 600, dx = (plat_width() - dw) * 0.5f, dy = 220;
        draw_rrect(dx, dy, dw, dh, TH_RADIUS, TH_CARD);
        text_draw(dx + 40, dy + 30, 30, FONT_BOLD, TH_TEXT, ALIGN_LEFT, tr("Import a save"));
        if (!V.import_count)
        {
            char hint[SwanStationPS5_PATH_MAX + 64];
            snprintf(hint, sizeof(hint), tr("Put .bup files in %s/import"), app.paths.root);
            text_draw_fit(dx + 40, dy + 110, 22, FONT_REGULAR, TH_TEXT_DIM, ALIGN_LEFT, dw - 80, hint);
        }
        for (int i = 0; i < V.import_count && i < 9; ++i)
        {
            float iy = dy + 100 + i * 52;
            if (i == V.import_cursor)
                draw_rrect(dx + 24, iy - 6, dw - 48, 46, 10, TH_ROW_SELECTED);
            text_draw_fit(dx + 48, iy, 24, FONT_REGULAR, TH_TEXT, ALIGN_LEFT, dw - 96, V.imports[i]);
        }
        text_draw_fit(dx + 40, dy + dh - 50, 20, FONT_REGULAR, TH_TEXT_DIM, ALIGN_LEFT, dw - 80,
                      tr("Added to the backup memory beside the saves already there"));
    }
    if (V.copying && V.count)
    {
        draw_rect(0, 0, plat_width(), plat_height(), 0xc0000000u);
        const float dw = 900, dh = 600, dx = (plat_width() - dw) * 0.5f, dy = 220;
        draw_rrect(dx, dy, dw, dh, TH_RADIUS, TH_CARD);
        char what[48], q[112];
        selection_name(what, sizeof(what));
        snprintf(q, sizeof(q), tr(V.moving ? "Move %s to" : "Copy %s to"), what);
        text_draw_fit(dx + 40, dy + 30, 30, FONT_BOLD, TH_TEXT, ALIGN_LEFT, dw - 80, q);
        const int targets = V.memory_count - 1, shown = 9;
        const int first_target = V.copy_cursor >= shown ? V.copy_cursor - shown + 1 : 0;
        for (int k = first_target; k < targets && k < first_target + shown; ++k)
        {
            const int m = k + (k >= V.memory);
            float iy = dy + 100 + (k - first_target) * 52;
            if (k == V.copy_cursor)
                draw_rrect(dx + 24, iy - 6, dw - 48, 46, 10, TH_ROW_SELECTED);
            text_draw_fit(dx + 48, iy, 24, FONT_REGULAR, TH_TEXT, ALIGN_LEFT, dw - 96, V.memories[m].title);
        }
    }
    if (V.deleting && V.count)
    {
        draw_rect(0, 0, plat_width(), plat_height(), 0xc0000000u);
        const float dw = 900, dh = 260, dx = (plat_width() - dw) * 0.5f, dy = 380;
        draw_rrect(dx, dy, dw, dh, TH_RADIUS, TH_CARD);
        char what[48], q[96];
        selection_name(what, sizeof(what));
        snprintf(q, sizeof(q), tr("Delete %s?"), what);
        text_draw_fit(dx + 40, dy + 40, 30, FONT_BOLD, TH_TEXT, ALIGN_LEFT, dw - 80, q);
        int sel[MAX_SAVES];
        text_draw_fit(dx + 40, dy + 100, 22, FONT_REGULAR, TH_TEXT_DIM, ALIGN_LEFT, dw - 80,
                      selection(sel) > 1 ? tr("They can't be brought back unless you exported them first.")
                                         : tr("It can't be brought back unless you exported it first."));
    }
    if (V.acting && V.count)
    {
        draw_rect(0, 0, plat_width(), plat_height(), 0xc0000000u);
        int actions[5];
        const int n = actions_list(actions);
        const float dw = 700, dh = 130 + n * 60, dx = (plat_width() - dw) * 0.5f, dy = (plat_height() - dh) * 0.5f;
        draw_rrect(dx, dy, dw, dh, TH_RADIUS, TH_CARD);
        char what[48];
        selection_name(what, sizeof(what));
        text_draw_fit(dx + 40, dy + 30, 30, FONT_BOLD, TH_TEXT, ALIGN_LEFT, dw - 80, what);
        for (int k = 0; k < n; ++k)
        {
            const float iy = dy + 100 + k * 60;
            if (k == V.act_cursor % n)
                draw_rrect(dx + 24, iy - 8, dw - 48, 50, 10, TH_ROW_SELECTED);
            text_draw(dx + 48, iy, 26, FONT_REGULAR, actions[k] == ACT_DELETE ? TH_DANGER : TH_TEXT, ALIGN_LEFT,
                      action_name(actions[k]));
        }
    }

    static const int glyphs[] = {GLYPH_CROSS, GLYPH_START, GLYPH_SQUARE, GLYPH_TRIANGLE, GLYPH_CIRCLE};
    const char *const labels[] = {V.count && V.ticked[V.cursor] ? "Untick" : "Tick", "Actions", "Import", "Delete", "Back"};
    static const char *const act_labels[] = {"Choose", "Back"};
    static const char *const copy_labels[] = {"Copy", "Cancel"};
    static const int pick_glyphs[] = {GLYPH_CROSS, GLYPH_CIRCLE};
    static const char *const pick_labels[] = {"Import", "Back"};
    static const char *const delete_labels[] = {"Delete", "Cancel"};
    if (V.picking)
        app_draw_hints(pick_glyphs, pick_labels, 2, NULL);
    else if (V.copying)
        app_draw_hints(pick_glyphs, copy_labels, 2, NULL);
    else if (V.deleting)
        app_draw_hints(pick_glyphs, delete_labels, 2, NULL);
    else if (V.acting)
        app_draw_hints(pick_glyphs, act_labels, 2, NULL);
    else if (V.count)
        app_draw_hints(glyphs, labels, 5, NULL);
    else
    {
        static const int few_glyphs[] = {GLYPH_SQUARE, GLYPH_CIRCLE};
        static const char *const few_labels[] = {"Import", "Back"};
        app_draw_hints(few_glyphs, few_labels, 2, NULL);
    }
    if (V.memory_count > 1 && !V.picking && !V.copying && !V.deleting && !V.acting)
    {
        const HintCombo memories[1] = {{{GLYPH_L1, GLYPH_R1}, 2, '/', "Memory"}};
        app_draw_hints_right(memories, 1);
    }
    app_draw_toast();
}
