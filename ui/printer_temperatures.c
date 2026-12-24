/* The temperatures of the Printer page: three tiles beside a print, or three lines under "Ready". */
#include "printer_blocks.h"

#include <stdio.h>

#include "layout.h"
#include "text.h"
#include "weather/weather.h"

enum { NOZZLE, BED, CHAMBER, COUNT };

/* A tile, from its top left corner. */
constexpr int LEFT = 23;
constexpr int ICON_Y = 19;
constexpr int NAME_X = 55;
constexpr int NAME_Y = 38;
constexpr int VALUE_UP = 27;         /* the value's baseline above the bottom */

/* The block with "Ready". */
constexpr int OVER_Y = 41;
constexpr int WORD_Y = 126;
constexpr int LAST_UP = 27;          /* the lowest line above the bottom, */
constexpr int LINE_STEP = 50;        /* and each other above the next */
constexpr int LINE_NAME_X = 55;
constexpr int LINE_ARROW_X = 104;    /* from the right edge: left of the widest value */

static const struct {
    icon_t      icon;
    const char *name;
} PARTS[COUNT] = {[NOZZLE] = {ICON_NOZZLE, "Nozzle"}, [BED] = {ICON_BED, "Bed"}, [CHAMBER] = {ICON_TEMP, "Chamber"}};

static struct {
    lv_obj_t       *value[COUNT], *target[COUNT];   /* nullptr for one that is not there */
    lv_obj_t       *icon[COUNT];
    lv_obj_t       *arrow[COUNT];                   /* shown while it heats or cools */
    lv_color_t      ink[4], icon_ink[4];            /* a value and its icon, by printer_heat_t */
    bool            old;
    printer_heat_t  heat[COUNT];
} te;

static void begin(const printer_canvas_t *c)
{
    te = (typeof(te)){.old = c->old,
                      .ink = {[PRINTER_HEAT_COLD] = printer_ink(c, STYLE_TEXT), [PRINTER_HEAT_HEATING] = STYLE_HEATING,
                              [PRINTER_HEAT_HOT] = STYLE_TEXT, [PRINTER_HEAT_COOLING] = STYLE_COOLING},
                      .icon_ink = {[PRINTER_HEAT_COLD] = printer_ink(c, STYLE_QUIET), [PRINTER_HEAT_HEATING] = STYLE_HEATING,
                                   [PRINTER_HEAT_HOT] = STYLE_HEATING, [PRINTER_HEAT_COOLING] = STYLE_COOLING}};
}

static lv_obj_t *add_arrow(const printer_canvas_t *c, int x, int y)
{
    lv_obj_t *arrow = printer_icon(c, x, y, ICON_UPL, STYLE_ICON_24, STYLE_HEATING);
    lv_obj_set_hidden(arrow, true);
    return arrow;
}

/* The last tile ends with the column. */
static layout_rect_t tile_place(int i, int n, bool bar)
{
    const layout_rect_t room = layout_grid(bar)->printer_temperatures;
    int all = room.h + GRID_GAP, y = all * i / n;
    return (layout_rect_t){room.x, (int16_t)(room.y + y), room.w, (int16_t)(all * (i + 1) / n - y - GRID_GAP)};
}

void printer_temperatures_build(printer_canvas_t *c, bool chamber)
{
    begin(c);
    int n = chamber ? COUNT : COUNT - 1;
    for (int i = 0; i < n; i++) {
        layout_rect_t at = tile_place(i, n, c->bar);
        printer_block(c, at, BLOCK_NORMAL, GRID_BLOCK_RADIUS);
        te.icon[i] = printer_icon(c, at.x + LEFT, at.y + ICON_Y, PARTS[i].icon, STYLE_ICON_24, STYLE_QUIET);
        (void)printer_words(c, at.x + NAME_X, at.y + NAME_Y, LV_TEXT_ALIGN_LEFT, STYLE_LABEL, STYLE_QUIET, PARTS[i].name);
        te.value[i] = printer_words(c, at.x + LEFT, at.y + at.h - VALUE_UP, LV_TEXT_ALIGN_LEFT, STYLE_SHORT, STYLE_TEXT, "");
        te.target[i] = printer_words(c, at.x + at.w - LEFT, at.y + at.h - VALUE_UP, LV_TEXT_ALIGN_RIGHT, STYLE_LABEL, STYLE_QUIET, "");
        te.arrow[i] = add_arrow(c, at.x + at.w - LEFT - STYLE_ICON_24, at.y + ICON_Y);
    }
}

void printer_ready_build(printer_canvas_t *c, bool chamber, const printer_progress_t *p)
{
    const layout_rect_t at = layout_grid(c->bar)->printer_ready;
    begin(c);
    printer_block(c, at, BLOCK_NORMAL, GRID_BLOCK_RADIUS);
    (void)printer_words(c, at.x + LEFT, at.y + OVER_Y, LV_TEXT_ALIGN_LEFT, STYLE_BODY, STYLE_QUIET, p->over);
    (void)printer_words(c, at.x + LEFT, at.y + WORD_Y, LV_TEXT_ALIGN_LEFT, STYLE_VALUE, STYLE_TEXT, p->word);
    int n = chamber ? COUNT : COUNT - 1;
    for (int i = 0; i < n; i++) {
        int y = at.y + at.h - LAST_UP - (n - 1 - i) * LINE_STEP;
        te.icon[i] = printer_icon(c, at.x + LEFT, y - 20, PARTS[i].icon, STYLE_ICON_24, STYLE_QUIET);
        (void)printer_words(c, at.x + LINE_NAME_X, y, LV_TEXT_ALIGN_LEFT, STYLE_BODY, STYLE_QUIET, PARTS[i].name);
        te.value[i] = printer_words(c, at.x + at.w - LEFT, y, LV_TEXT_ALIGN_RIGHT, STYLE_TITLE, STYLE_TEXT, "");
        te.arrow[i] = add_arrow(c, at.x + at.w - LINE_ARROW_X - STYLE_ICON_24, y - 22);
    }
}

static int degrees(int celsius, bool fahrenheit)
{
    return celsius == PRINTER_NONE ? PRINTER_NONE : weather_degrees((int16_t)(celsius * 10), fahrenheit);
}

/* Red with an arrow up while it heats, blue with an arrow down while it cools; hot at its target only the icon is red.
 * Old data has no colours: nobody knows. */
static void show_heat(int i, int now, int target)
{
    static const int COLD[COUNT] = {[NOZZLE] = PRINTER_NOZZLE_COLD, [BED] = PRINTER_BED_COLD};
    printer_heat_t heat = te.old ? PRINTER_HEAT_COLD : printer_heat(now, target, COLD[i], te.heat[i]);
    if (heat == te.heat[i]) {
        return;
    }
    te.heat[i] = heat;
    text_set_color(te.value[i], te.ink[heat]);
    icon_set_color(te.icon[i], te.icon_ink[heat]);
    bool moving = heat == PRINTER_HEAT_HEATING || heat == PRINTER_HEAT_COOLING;
    if (moving) {
        icon_set(te.arrow[i], heat == PRINTER_HEAT_HEATING ? ICON_UPL : ICON_DOWN, STYLE_ICON_24);
        icon_set_color(te.arrow[i], te.ink[heat]);
    }
    lv_obj_set_hidden(te.arrow[i], !moving);
}

void printer_temperatures_refresh(const printer_rec_t *r, bool fahrenheit)
{
    const int now[COUNT] = {r->nozzle, r->bed, r->chamber}, wanted[COUNT] = {r->nozzle_target, r->bed_target, PRINTER_NONE};
    for (int i = 0; i < COUNT; i++) {
        char text[16] = "--";
        if (te.value[i] != nullptr) {
            if (now[i] != PRINTER_NONE) {
                snprintf(text, sizeof text, "%d\xC2\xB0", degrees(now[i], fahrenheit));
            }
            text_set(te.value[i], text);
            show_heat(i, now[i], wanted[i]);
        }
        if (te.target[i] != nullptr) {
            /* 0 is "off" in either unit */
            printer_target_words(text, sizeof text, wanted[i] == 0 ? 0 : degrees(wanted[i], fahrenheit));
            text_set(te.target[i], text);
        }
    }
}

void printer_temperatures_shapes(printer_canvas_t *c)
{
    for (int i = 0; i < COUNT; i++) {
        layout_rect_t at = tile_place(i, COUNT, c->bar);
        printer_shape(c, at.x + LEFT, at.y + at.h - VALUE_UP - 40, 100, 42);
    }
}
