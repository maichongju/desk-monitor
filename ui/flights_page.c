#include "flights_page.h"

#include <stdio.h>
#include <string.h>

#include "block.h"
#include "flights/flights_view.h"
#include "flights_blocks.h"
#include "pages.h"
#include "shell.h"
#include "state_view.h"
#include "text.h"

/* The block of the chosen plane, measured from its top left corner. */
constexpr int LEFT = 23;
constexpr int LEFT_W = 364;
constexpr int ABOUT_Y = 36;
constexpr int MAIN_Y = 90;
constexpr int ROUTE_Y = 128;
constexpr int ROUTE_GAP = 16;
constexpr int ROUTE_ICON_UP = 28;      /* the plane between the airports, above their baseline */
constexpr int VALUE_Y = 85;
constexpr int DISTANCE_X = 411;
constexpr int ALTITUDE_X = 553;
constexpr int SPEED_X = 719;
constexpr int SPEED_WIDE_X = 697;     /* "1204 km/h" */

/* The whole right side, when there is no plane. */
constexpr layout_rect_t EMPTY = {GRID_FLIGHTS_PLANE.x, GRID_FLIGHTS_PLANE.y, GRID_FLIGHTS_PLANE.w, GRID_H};

/* A layout is built once and stays until one of these changes. */
typedef struct {
    flights_view_state_t state;
    bool                 empty;
    uint8_t              radius_nm, units;
} layout_key_t;

typedef struct {
    lv_obj_t *value, *line;
} column_t;

static struct {
    settings_t      *settings;
    lv_obj_t        *page;
    block_t          blocks[BLOCK_MAX];
    int              count;
    bool             built;
    layout_key_t     key;
    flights_choice_t choice;
    uint32_t         since, now_ms;    /* when the page came on screen; the last refresh */
    bool             have, attention;
    uint16_t         version, filled_version;
    int              filled_chosen;    /* what the page was last filled from, -2 for nothing */
    lv_obj_t        *about, *from, *icon, *to, *route;
    column_t         distance, altitude, speed;
    flights_rec_t    rec;              /* too large for the ui task's stack */
} fp;

static bool old(void)
{
    return fp.key.state == FLIGHTS_VIEW_OLD;
}

static bool has_planes(void)
{
    return (fp.key.state == FLIGHTS_VIEW_READY || fp.key.state == FLIGHTS_VIEW_OLD) && !fp.key.empty;
}

/* ---- building a layout ---- */

static void block(layout_rect_t at)
{
    fp.blocks[fp.count++] = (block_t){.at = at, .look = BLOCK_NORMAL, .radius = GRID_BLOCK_RADIUS, .dim = old()};
}

static void shape(layout_rect_t in, int x, int y, int w, int h)
{
    fp.blocks[fp.count++] = state_view_shape(in.x + x, in.y + y, w, h, false);
}

static lv_obj_t *words(int x, int baseline, style_text_t style, lv_color_t color)
{
    return text_at(fp.page, GRID_FLIGHTS_PLANE.x + x, GRID_FLIGHTS_PLANE.y + baseline, LV_TEXT_ALIGN_LEFT, style,
                   flights_ink(color, old()));
}

static column_t build_column(int x, const char *name)
{
    text_set(words(x, ABOUT_Y, STYLE_LABEL, STYLE_QUIET), name);
    return (column_t){.value = words(x, VALUE_Y, STYLE_TITLE, STYLE_TEXT), .line = words(x, ROUTE_Y, STYLE_LABEL, STYLE_QUIET)};
}

static void build_plane(void)
{
    fp.about = words(LEFT, ABOUT_Y, STYLE_LABEL, STYLE_QUIET);
    text_limit(fp.about, LEFT_W);
    fp.from = words(LEFT, MAIN_Y, STYLE_LARGE, STYLE_TEXT);
    fp.to = words(LEFT, MAIN_Y, STYLE_LARGE, STYLE_TEXT);
    fp.icon = icon_create(fp.page, ICON_PLANE, STYLE_ICON_24, flights_ink(STYLE_TEXT, old()));
    lv_image_set_rotation(fp.icon, 900);
    lv_obj_set_y(fp.icon, GRID_FLIGHTS_PLANE.y + MAIN_Y - ROUTE_ICON_UP);
    fp.route = words(LEFT, ROUTE_Y, STYLE_LABEL, STYLE_QUIET);
    text_limit(fp.route, LEFT_W);
    fp.distance = build_column(DISTANCE_X, "Distance");
    fp.altitude = build_column(ALTITUDE_X, "Altitude");
    fp.speed = build_column(fp.key.units == FLIGHT_UNITS_METRIC ? SPEED_WIDE_X : SPEED_X, "Speed");
}

static void build_shapes(void)
{
    constexpr int DIAL = 2 * FLIGHTS_RING;
    shape(GRID_FLIGHTS_RADAR, FLIGHTS_MIDDLE_X - FLIGHTS_RING, FLIGHTS_MIDDLE_Y - FLIGHTS_RING, DIAL, DIAL);
    fp.blocks[fp.count - 1].radius = FLIGHTS_RING;
    shape(GRID_FLIGHTS_PLANE, LEFT, 19, 220, 20);
    shape(GRID_FLIGHTS_PLANE, LEFT, 54, 240, 42);
    shape(GRID_FLIGHTS_PLANE, LEFT, 111, 180, 20);
    const int columns[] = {DISTANCE_X, ALTITUDE_X, SPEED_X};
    for (int i = 0; i < 3; i++) {
        shape(GRID_FLIGHTS_PLANE, columns[i], 19, 76, 20);
        shape(GRID_FLIGHTS_PLANE, columns[i], 60, 100, 30);
        shape(GRID_FLIGHTS_PLANE, columns[i], 111, 90, 20);
    }
    for (int i = 0; i < 4; i++) {
        int y = 20 + i * GRID_FLIGHTS_ROW_H;
        shape(GRID_FLIGHTS_LIST, LEFT, y, 110, 24);
        shape(GRID_FLIGHTS_LIST, 163, y, 170, 24);
        shape(GRID_FLIGHTS_LIST, 591, y, GRID_FLIGHTS_LIST.w - LEFT - 591, 24);
    }
}

static void build_nothing(void)
{
    char radius[16], hint[48];
    flights_fmt_radius(radius, sizeof radius, fp.key.radius_nm, fp.key.units);
    snprintf(hint, sizeof hint, "Nothing in the air within %s", radius);
    lv_obj_t *view = state_view_nothing(fp.page, EMPTY, "No planes nearby", hint);
    text_set_color(lv_obj_get_child(view, 0), flights_ink(STYLE_TEXT, old()));
    text_set_color(lv_obj_get_child(view, 1), flights_ink(STYLE_QUIET, old()));
}

static void build_message(void)
{
    static const struct {
        const char *sentence, *hint;
        icon_t      icon;
    } MESSAGES[] = {
        [FLIGHTS_VIEW_NO_WIFI] = {"No Wi-Fi", "The planes come by themselves once the Wi-Fi is back.", ICON_WIFI},
        [FLIGHTS_VIEW_NO_PLACE] = {"No location yet", "Pull down the menu, open Settings and choose your city.", ICON_PIN},
        [FLIGHTS_VIEW_NO_ANSWER] = {"No planes yet", "The flight service does not answer. It is asked again by itself.", ICON_CLOCK},
    };
    block(GRID_PAGE);
    (void)state_view_message(fp.page, &(state_view_message_t){.at = GRID_PAGE, .sentence = MESSAGES[fp.key.state].sentence,
                                                              .hint = MESSAGES[fp.key.state].hint,
                                                              .icon = MESSAGES[fp.key.state].icon});
}

static void row_tapped(int index);

static void build(void)
{
    lv_obj_clean(fp.page);
    fp.count = 0;
    fp.filled_chosen = -2;
    flights_view_state_t state = fp.key.state;
    bool radar = state == FLIGHTS_VIEW_READY || state == FLIGHTS_VIEW_OLD;
    if (!radar && state != FLIGHTS_VIEW_LOADING) {
        build_message();
    } else {
        block(GRID_FLIGHTS_RADAR);
        if (radar) {
            flights_radar_build(fp.page, fp.key.radius_nm, fp.key.units, old());
        }
        if (radar && fp.key.empty) {
            block(EMPTY);
            build_nothing();
        } else {
            block(GRID_FLIGHTS_PLANE);
            block(GRID_FLIGHTS_LIST);
        }
        if (has_planes()) {
            build_plane();
            flights_list_build(fp.page, old(), row_tapped);
        }
        if (state == FLIGHTS_VIEW_LOADING) {
            build_shapes();
        }
    }
    block_page_set(fp.page, fp.blocks, (size_t)fp.count);
    if (radar) {
        flights_radar_draw();
    }
}

/* ---- filling it ---- */

/* From where to where, with a plane between; or, without a route, what the plane is called. */
static void fill_route(const flight_t *f)
{
    char line[64];
    bool route = flight_has_route(f);
    text_set(fp.from, route ? f->from : flights_name(f));
    text_set(fp.to, route ? f->to : "");
    if (lv_obj_is_hidden(fp.icon) == route) {
        lv_obj_set_hidden(fp.icon, !route);
    }
    int x = GRID_FLIGHTS_PLANE.x + LEFT + text_width(STYLE_LARGE, f->from) - STYLE_LARGE.spacing + ROUTE_GAP;
    if (route && lv_obj_get_x_aligned(fp.icon) != x) {
        lv_obj_set_x(fp.icon, x);
        lv_obj_set_x(fp.to, x + STYLE_ICON_24 + ROUTE_GAP);
    }
    flights_route_line(line, sizeof line, f);
    text_set(fp.route, line);
    text_set_color(fp.route, flights_ink(flight_emergency(f) ? STYLE_FAILED : STYLE_QUIET, old()));
}

static void fill_plane(const flight_t *f, bool closest)
{
    char text[64];
    int units = fp.key.units;
    flights_about_line(text, sizeof text, f);
    text_set(fp.about, text);
    fill_route(f);
    flights_distance_text(text, sizeof text, f, units);
    text_set(fp.distance.value, text);
    flights_where_line(text, sizeof text, f, closest);
    text_set(fp.distance.line, text);
    flights_altitude_text(text, sizeof text, f, units);
    text_set(fp.altitude.value, text);
    text_set(fp.altitude.line, flights_climb(f));
    flights_speed_text(text, sizeof text, f, units);
    text_set(fp.speed.value, text);
    flights_heading_line(text, sizeof text, f);
    text_set(fp.speed.line, text);
}

static void fill(void)
{
    int chosen = flights_chosen(&fp.choice, &fp.rec, fp.now_ms);
    if (!has_planes() || (chosen == fp.filled_chosen && fp.version == fp.filled_version)) {
        return;
    }
    fp.filled_chosen = chosen;
    fp.filled_version = fp.version;
    flights_radar_refresh(&fp.rec, chosen);
    flights_list_refresh(&fp.rec, chosen, fp.key.units);
    fill_plane(&fp.rec.f[chosen], chosen == 0);
}

/* ---- touches ---- */

static void choose(int index)
{
    flights_choose(&fp.choice, &fp.rec.f[index], fp.now_ms);
    fill();   /* at once, not at the next refresh */
}

static void row_tapped(int index)
{
    if (has_planes() && index < fp.rec.count) {
        choose(index);
    }
}

/* The rows take their own touches; the rest of the page is the radar. */
static void clicked(lv_event_t *e)
{
    (void)e;
    const layout_rect_t at = GRID_FLIGHTS_RADAR;
    lv_point_t p;
    lv_indev_get_point(lv_indev_active(), &p);
    if (!has_planes() || p.x < at.x || p.x >= at.x + at.w || p.y < at.y || p.y >= at.y + at.h) {
        return;
    }
    int index = flights_radar_pick(&fp.rec, FLIGHTS_RING, p.x - at.x - FLIGHTS_MIDDLE_X, p.y - at.y - FLIGHTS_MIDDLE_Y,
                                   fp.filled_chosen);
    if (index >= 0) {
        choose(index);
        flights_list_show(index);
    }
}

/* ---- the page ---- */

void flights_page_build(lv_obj_t *tile, settings_t *settings)
{
    fp.settings = settings;
    fp.page = block_page_create(tile);
    LV_ASSERT_MSG(fp.page != nullptr, "no memory for the Flights page");
    lv_obj_set_clickable(fp.page, true);
    lv_obj_add_event_cb(fp.page, clicked, LV_EVENT_CLICKED, nullptr);
}

static void refresh_note(uint32_t age_ms, bool no_wifi)
{
    char note[40] = "";
    bool warn = fp.key.state == FLIGHTS_VIEW_OLD || (fp.key.state == FLIGHTS_VIEW_READY && no_wifi);
    if (warn) {
        flights_old_note(note, sizeof note, age_ms, no_wifi);
    } else if (has_planes()) {
        snprintf(note, sizeof note, "%d in range", fp.rec.count);
    }
    shell_bar_note(PAGE_FLIGHTS, note, warn);
}

void flights_page_refresh(const store_t *store, uint32_t now_ms)
{
    if (fp.page == nullptr) {
        return;
    }
    fp.now_ms = now_ms;
    bool visible = lv_obj_is_visible(fp.page);
    if (!visible || !fp.built) {
        fp.since = now_ms;
    }
    store_info_t info = {};
    bool received = store_info(store, STORE_FLIGHTS, now_ms, &info) && info.src != SRC_NONE, no_wifi = shell_wifi_lost();
    rec_freshness_t freshness = info.src == SRC_LIVE ? info.freshness : REC_STALE;   /* kept from before is old */
    layout_key_t key = {.units = (uint8_t)fp.settings->v.fl_units};
    key.state = flights_view_state(received, freshness, no_wifi, fp.settings->have_place, fp.settings->v.loc_auto != 0,
                                   now_ms - fp.since);
    fp.attention = key.state != FLIGHTS_VIEW_READY && key.state != FLIGHTS_VIEW_LOADING;
    if (fp.built && !visible) {
        return;   /* it is brought up to date when it comes on screen */
    }
    if (received && (!fp.have || fp.version != info.version)) {
        fp.have = store_read(store, STORE_FLIGHTS, &fp.rec, sizeof fp.rec, now_ms, &info);
        fp.version = info.version;
    }
    key.empty = received && fp.rec.count == 0;
    key.radius_nm = fp.rec.radius_nm != 0 ? fp.rec.radius_nm : FLIGHT_RADIUS_NM;
    bool same = key.state == fp.key.state && key.empty == fp.key.empty && key.radius_nm == fp.key.radius_nm && key.units == fp.key.units;
    if (!fp.built || !same) {
        fp.key = key;
        fp.built = true;
        build();
    }
    fill();
    refresh_note(info.age_ms, no_wifi);
}

bool flights_page_attention(void)
{
    return fp.attention;
}

void flights_page_select(const char *callsign)
{
    flights_choose_callsign(&fp.choice, callsign != nullptr ? callsign : "", fp.now_ms);
}
