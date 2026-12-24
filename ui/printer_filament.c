/* The spools of the Printer page: the filament block with the unit that feeds the print, and the tiles with all units of a
 * printer that has nothing to do. */
#include "printer_blocks.h"

#include <stdio.h>
#include <string.h>

#include "layout.h"
#include "text.h"

constexpr int SLOTS = 4;

/* The filament block, from its top left corner. A line over the slots pushes them down and makes the spools shorter. */
constexpr int LEFT = 23;
constexpr int HEADER_Y = 34;
constexpr int SPOOL_W = 26;
constexpr int SPOOL_Y = 38;
constexpr int SPOOL_H = 62;
constexpr int NAME_Y = 57;
constexpr int AMOUNT_Y = 93;
constexpr int DOWN = 23;             /* the slots under a header */
constexpr int SPOOL_DOWN = 28;
constexpr int SPOOL_LESS = 10;
constexpr int SPOOL_RADIUS = 8;
constexpr int SPOOL_GAP = 14;        /* from a spool to its words */
constexpr int SLOT_GAP = 16;         /* at least this between two slots */
constexpr int IN_USE = 3;            /* the ring around the spool in use, and the gap inside it */

/* A tile of the overview, from its top left corner. */
constexpr int COLUMNS = 2;
constexpr int TILE_PAD = 19;
constexpr int TILE_NAME_Y = 35;
constexpr int TILE_DROP_Y = 15;
constexpr int TILE_DROP_GAP = 2;
constexpr int TILE_SLOT_STEP = 111;
constexpr int TILE_SPOOL_Y = 55;
constexpr int TILE_SPOOL_W = 16;
constexpr int TILE_SPOOL_H = 46;
constexpr int TILE_SPOOL_RADIUS = 6;
constexpr int TILE_SPOOL_GAP = 8;
constexpr int TILE_TYPE_Y = 71;
constexpr int TILE_AMOUNT_Y = 98;

typedef struct {
    lv_obj_t *spool, *name, *amount;
} slot_t;

static struct {
    printer_canvas_t *c;
    int               slots;
    slot_t            slot[SLOTS];
    lv_obj_t         *unit, *humidity;                   /* the header, nullptr without one */
    struct {
        slot_t    slot[SLOTS];
        lv_obj_t *humidity, *drop;
        int       right;
    } tile[PRINTER_TILES_MAX];
} fi;

static slot_t create_slot(int x, int y, int w, int h, int radius, lv_color_t edge)
{
    lv_obj_t *spool = lv_obj_create(fi.c->page);
    lv_obj_remove_style_all(spool);
    lv_obj_set_clickable(spool, false);
    lv_obj_set_pos(spool, x, y);
    lv_obj_set_size(spool, w, h);
    lv_obj_set_style_radius(spool, radius, 0);
    lv_obj_set_style_bg_opa(spool, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(spool, 1, 0);
    lv_obj_set_style_border_color(spool, printer_ink(fi.c, edge), 0);
    lv_obj_set_style_outline_pad(spool, IN_USE, 0);
    return (slot_t){.spool = spool};
}

static void set_color(lv_obj_t *spool, const printer_tray_t *t)
{
    lv_color_t color = printer_ink(fi.c, t->present && t->has_color ? lv_color_hex(t->rgb) : STYLE_SPOOL_EMPTY);
    if (!lv_color_eq(lv_obj_get_style_bg_color(spool, 0), color)) {
        lv_obj_set_style_bg_color(spool, color, 0);
    }
}

/* The ring around the spool in use, in place of the thin edge. */
static void set_in_use(lv_obj_t *spool, bool on, lv_color_t color)
{
    if ((lv_obj_get_style_outline_width(spool, 0) > 0) != on) {
        lv_obj_set_style_outline_width(spool, on ? IN_USE : 0, 0);
        lv_obj_set_style_border_width(spool, on ? 0 : 1, 0);
    }
    if (on && !lv_color_eq(lv_obj_get_style_outline_color(spool, 0), color)) {
        lv_obj_set_style_outline_color(spool, color, 0);
    }
}

static void set_words(const slot_t *slot, const printer_slot_t *words)
{
    text_set(slot->name, words->name);
    text_set(slot->amount, words->amount);
    text_set_color(slot->amount, printer_ink(fi.c, words->low ? STYLE_WARNING : STYLE_TEXT));
}

/* ---- the filament block ---- */

void printer_filament_build(printer_canvas_t *c, int slots, bool header)
{
    const layout_rect_t at = layout_grid(c->bar)->printer_filament;
    fi.c = c;
    fi.slots = slots;
    fi.unit = fi.humidity = nullptr;
    printer_block(c, at, BLOCK_NORMAL, GRID_BLOCK_RADIUS);
    if (header) {
        fi.unit = printer_words(c, at.x + LEFT, at.y + HEADER_Y, LV_TEXT_ALIGN_LEFT, STYLE_LABEL, STYLE_QUIET, "");
        fi.humidity = printer_words(c, at.x + at.w - LEFT, at.y + HEADER_Y, LV_TEXT_ALIGN_RIGHT, STYLE_LABEL, STYLE_QUIET, "");
    }
    for (int i = 0; i < slots; i++) {
        fi.slot[i] = create_slot(at.x + LEFT, at.y + SPOOL_Y + (header ? SPOOL_DOWN : 0), SPOOL_W,
                                 SPOOL_H - (header ? SPOOL_LESS : 0), SPOOL_RADIUS, STYLE_SPOOL_EDGE);
        int down = header ? DOWN : 0;
        fi.slot[i].name = printer_words(c, 0, at.y + NAME_Y + down, LV_TEXT_ALIGN_LEFT, STYLE_LABEL, STYLE_QUIET, "");
        fi.slot[i].amount = printer_words(c, 0, at.y + AMOUNT_Y + down, LV_TEXT_ALIGN_LEFT, STYLE_TITLE, STYLE_TEXT, "");
    }
}

static int slot_width(const printer_slot_t *words)
{
    int name = text_width(STYLE_LABEL, words->name), amount = text_width(STYLE_TITLE, words->amount);
    return SPOOL_W + SPOOL_GAP + LV_MAX(name, amount);
}

/* The slots stand as far apart as they can: the first at the left end, the last at the right. */
static void spread(const printer_slot_t *words, const int *width, int all)
{
    const layout_rect_t at = layout_grid(fi.c->bar)->printer_filament;
    int free = at.w - 2 * LEFT - all, x = 0;
    for (int i = 0; i < fi.slots; i++) {
        int left = at.x + LEFT + x + (fi.slots > 1 ? free * i / (fi.slots - 1) : 0);
        printer_set_x(fi.slot[i].spool, left);
        printer_set_x(fi.slot[i].name, left + SPOOL_W + SPOOL_GAP);
        printer_set_x(fi.slot[i].amount, left + SPOOL_W + SPOOL_GAP);
        set_words(&fi.slot[i], &words[i]);
        x += width[i];
    }
}

void printer_filament_refresh(const printer_rec_t *r, const printer_unit_t *units, int n, int shown, bool warning)
{
    const printer_unit_t *u = &units[shown];
    int slot, feeding = printer_unit_feeding(r, units, n, &slot), width[SLOTS], all = 0;
    printer_slot_t words[SLOTS];
    char text[32];
    if (fi.unit != nullptr) {
        printer_unit_name(text, sizeof text, units, n, shown);
        text_set(fi.unit, text);
        text[0] = '\0';
        if (u->humidity >= 0) {
            snprintf(text, sizeof text, "Humidity %d%%", u->humidity);
        }
        text_set(fi.humidity, text);
    }
    lv_color_t ring = printer_ink(fi.c, warning ? STYLE_WARNING : STYLE_PRINT.from);
    for (int i = 0; i < fi.slots; i++) {
        printer_slot_words(&u->tray[i], fi.slots == 1 ? PRINTER_SLOT_ALONE : PRINTER_SLOT_USUAL, u->kind == PRINTER_UNIT_BACK, &words[i]);
        width[i] = slot_width(&words[i]);
        all += width[i];
        set_color(fi.slot[i].spool, &u->tray[i]);
        set_in_use(fi.slot[i].spool, feeding == shown && slot == i, ring);
    }
    if (all + (fi.slots - 1) * SLOT_GAP > layout_grid(fi.c->bar)->printer_filament.w - 2 * LEFT) {   /* no room for ", low": the colour says it */
        all = 0;
        for (int i = 0; i < fi.slots; i++) {
            char *low = strchr(words[i].name, ',');
            if (low != nullptr) {
                *low = '\0';
            }
            width[i] = slot_width(&words[i]);
            all += width[i];
        }
    }
    spread(words, width, all);
}

void printer_filament_shapes(printer_canvas_t *c)
{
    const layout_rect_t at = layout_grid(c->bar)->printer_filament;
    for (int i = 0; i < SLOTS; i++) {
        int x = at.x + LEFT + i * 180;
        printer_shape(c, x, at.y + SPOOL_Y, SPOOL_W, SPOOL_H);
        printer_shape(c, x + SPOOL_W + SPOOL_GAP, at.y + NAME_Y - 17, 50, 20);
        printer_shape(c, x + SPOOL_W + SPOOL_GAP, at.y + AMOUNT_Y - 24, 64, 26);
    }
}

/* ---- all units at once ---- */

/* Two columns from three units on; the last one takes both when it stands alone. */
static layout_rect_t tile_place(int i, int n, bool bar)
{
    const layout_rect_t room = layout_grid(bar)->printer_units;
    int columns = n > COLUMNS ? COLUMNS : 1, rows = (n + columns - 1) / columns, row = i / columns;
    int all = room.h + GRID_UNIT_GAP, y = all * row / rows, h = all * (row + 1) / rows - y - GRID_UNIT_GAP;
    int w = (room.w - (columns - 1) * GRID_UNIT_GAP) / columns, x = (i % columns) * (w + GRID_UNIT_GAP);
    if (i == n - 1 && i % columns == 0) {
        w = room.w;
    }
    return (layout_rect_t){(int16_t)(room.x + x), (int16_t)(room.y + y), (int16_t)w, (int16_t)h};
}

void printer_units_build(printer_canvas_t *c, const printer_tile_t *tiles, int n)
{
    fi.c = c;
    for (int i = 0; i < n; i++) {
        layout_rect_t at = tile_place(i, n, c->bar);
        int x = at.x + TILE_PAD, down = (at.h - TILE_SPOOL_Y - TILE_SPOOL_H) / 4, step = TILE_SLOT_STEP;
        printer_block(c, at, BLOCK_NORMAL, GRID_BLOCK_RADIUS);
        (void)printer_words(c, x, at.y + TILE_NAME_Y, LV_TEXT_ALIGN_LEFT, STYLE_BODY, STYLE_TEXT, tiles[i].name);
        fi.tile[i].right = at.x + at.w - TILE_PAD;
        fi.tile[i].humidity = printer_words(c, fi.tile[i].right, at.y + TILE_NAME_Y - 1, LV_TEXT_ALIGN_RIGHT, STYLE_LABEL, STYLE_QUIET, "");
        fi.tile[i].drop = printer_icon(c, 0, at.y + TILE_DROP_Y, ICON_DROP, STYLE_ICON_24, STYLE_QUIET);
        down = at.h > 2 * TILE_SPOOL_Y + TILE_SPOOL_H ? down : 0;   /* in a high tile the slots stand lower */
        for (int k = 0; k < tiles[i].slots; k++) {
            int left = x + k * step;
            slot_t *s = &fi.tile[i].slot[k];
            *s = create_slot(left, at.y + TILE_SPOOL_Y + down, TILE_SPOOL_W, TILE_SPOOL_H, TILE_SPOOL_RADIUS, STYLE_SPOOL_EDGE_SMALL);
            left += TILE_SPOOL_W + TILE_SPOOL_GAP;
            s->name = printer_words(c, left, at.y + TILE_TYPE_Y + down, LV_TEXT_ALIGN_LEFT, STYLE_LABEL, STYLE_QUIET, "");
            s->amount = printer_words(c, left, at.y + TILE_AMOUNT_Y + down, LV_TEXT_ALIGN_LEFT, STYLE_BODY, STYLE_TEXT, "");
        }
    }
}

void printer_units_refresh(const printer_tile_t *tiles, int n)
{
    for (int i = 0; i < n; i++) {
        const printer_tile_t *t = &tiles[i];
        char text[8] = "";
        if (t->humidity >= 0) {
            snprintf(text, sizeof text, "%d%%", t->humidity);
        }
        text_set(fi.tile[i].humidity, text);
        printer_set_x(fi.tile[i].drop, fi.tile[i].right - text_width(STYLE_LABEL, text) - TILE_DROP_GAP - STYLE_ICON_24);
        if (lv_obj_is_hidden(fi.tile[i].drop) != (t->humidity < 0)) {
            lv_obj_set_hidden(fi.tile[i].drop, t->humidity < 0);
        }
        bool back = strcmp(t->name, "Back spool") == 0;
        for (int k = 0; k < t->slots; k++) {
            printer_slot_t words;
            printer_slot_words(t->tray[k], PRINTER_SLOT_SHORT, back, &words);
            set_words(&fi.tile[i].slot[k], &words);
            set_color(fi.tile[i].slot[k].spool, t->tray[k]);
        }
    }
}
