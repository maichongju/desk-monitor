/* The categories of Settings whose rows mostly turn settings: Display, Time and place, Units, Home, Stocks, Flights and
 * Developer. A
 * control is bound to its key, so a change made elsewhere moves the control in place; what changes words or rows builds the
 * pane again. */
#include "settings_blocks.h"

#include <string.h>

#include "flights/flights.h"
#include "settings_view.h"
#include "text.h"
#include "weather/weather.h"

#define DEG "\xC2\xB0"

constexpr int SLIDER_W = 360;
constexpr int SLIDER_H = 44;
constexpr int PERCENT_W = 72;
constexpr int BRIGHTNESS_MIN = 5;
constexpr int BOUND_MAX = 6;
constexpr uint32_t DELETE_ASK_MS = 5000;
constexpr int OPTIONS_MAX = 4;

/* ---- bound controls ---- */

typedef struct {
    const char *key;
    lv_obj_t   *control;                /* a switch, or a choice bar with */
    int         count;                  /* this many */
    int32_t     values[OPTIONS_MAX];
} bound_t;

static struct {
    bound_t         bound[BOUND_MAX];
    int             count;
    lv_obj_t       *slider, *percent;   /* Display */
    lv_obj_t       *off_hours, *bed_hours;
    lv_obj_t       *clock_button;       /* Time and place, with the manual clock */
    city_search_t  *search;
    manual_clock_t *clock;
} st;

static void set(const char *key, int32_t value)
{
    settings_set(settings_shown(), key, value, lv_tick_get());
}

static int32_t value_of(const char *key)
{
    int32_t value = 0;
    (void)settings_get(settings_shown(), key, &value);
    return value;
}

static int option_of(const bound_t *b)
{
    int32_t value = value_of(b->key);
    for (int i = 0; i < b->count; i++) {
        if (b->values[i] == value) {
            return i;
        }
    }
    return -1;   /* set to something else from the web page or the PC: none is lit */
}

static void control_changed(lv_event_t *e)
{
    const bound_t *b = &st.bound[(intptr_t)lv_event_get_user_data(e)];
    set(b->key, b->count == 0 ? controls_switch_on(b->control) : b->values[controls_choice_get(b->control)]);
}

static bound_t *bind(const char *key)
{
    LV_ASSERT_MSG(st.count < BOUND_MAX, "too many controls in a pane");
    bound_t *b = &st.bound[st.count++];
    *b = (bound_t){.key = key};
    return b;
}

static void listen(bound_t *b)
{
    lv_obj_add_event_cb(b->control, control_changed, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)(b - st.bound));
}

static void add_switch(lv_obj_t *row, const char *key)
{
    bound_t *b = bind(key);
    b->control = controls_switch(controls_row_slot(row), value_of(key) != 0);
    listen(b);
}

static void add_choice(lv_obj_t *row, const char *key, int count, const char *const *names, const int32_t *values)
{
    bound_t *b = bind(key);
    b->count = count;
    memcpy(b->values, values, (size_t)count * sizeof values[0]);
    b->control = controls_choice(controls_row_slot(row), names, count, option_of(b));
    listen(b);
}

static void follow(const char *key)
{
    for (int i = 0; i < st.count; i++) {
        const bound_t *b = &st.bound[i];
        if (strcmp(b->key, key) == 0) {
            if (b->count == 0) {
                controls_switch_set(b->control, value_of(key) != 0);
            } else {
                controls_choice_set(b->control, option_of(b));
            }
        }
    }
}

static bool one_of(const char *key, const char *const *keys, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        if (strcmp(key, keys[i]) == 0) {
            return true;
        }
    }
    return false;
}

#define ONE_OF(key, ...) one_of(key, (const char *const[]){__VA_ARGS__}, sizeof((const char *const[]){__VA_ARGS__}) / sizeof(char *))

static void start(void)
{
    st.count = 0;
    st.slider = st.off_hours = st.clock_button = nullptr;
}

/* ---- Display ---- */

static void show_percent(void)
{
    char text[8];
    lv_snprintf(text, sizeof text, "%d%%", (int)settings_shown()->v.brightness);
    text_set(st.percent, text);
}

static void slider_moved(lv_event_t *e)
{
    (void)e;
    set("disp.bright", controls_slider_get(st.slider));
}

static void show_hours(lv_obj_t *button, int from, int to)
{
    char text[40];
    settings_view_range(text, sizeof text, from, to, settings_use24());
    controls_button_set_text(button, text);
}

static void show_all_hours(void)
{
    const settings_values_t *v = &settings_shown()->v;
    show_hours(st.off_hours, (int)v->off_from, (int)v->off_to);
    show_hours(st.bed_hours, (int)v->bed_from, (int)v->bed_to);
}

static void off_hours_clicked(lv_event_t *e)
{
    (void)e;
    settings_page_open_hours("disp.off_from");
}

static void bed_hours_clicked(lv_event_t *e)
{
    (void)e;
    settings_page_open_hours("home.bed_from");
}

void settings_page_open_hours(const char *key)
{
    if (strcmp(key, "disp.off_from") == 0) {
        settings_range_open("disp.off_from", "disp.off_to", "Turn off every night", "Off");
    } else if (strcmp(key, "home.bed_from") == 0) {
        settings_range_open("home.bed_from", "home.bed_to", "Bedside clock", "On");
    }
}

static void build_display(lv_obj_t *pane)
{
    start();
    lv_obj_t *slot = controls_row_slot(settings_row(pane, "Brightness", nullptr));
    st.slider = controls_slider(slot, SLIDER_W, SLIDER_H, BRIGHTNESS_MIN, (int)settings_shown()->v.brightness);
    lv_obj_add_event_cb(st.slider, slider_moved, LV_EVENT_VALUE_CHANGED, nullptr);
    st.percent = text_create(slot, STYLE_BODY, STYLE_TEXT, "");
    lv_obj_set_width(st.percent, PERCENT_W);
    lv_obj_set_style_text_align(st.percent, LV_TEXT_ALIGN_RIGHT, 0);
    show_percent();
    add_choice(settings_row(pane, "Sleep when not touched", nullptr), "disp.sleep", 4,
               (const char *const[]){"Never", "1 min", "5 min", "15 min"}, (const int32_t[]){0, 60, 300, 900});
    lv_obj_t *row = settings_row(pane, "Turn off every night", nullptr);
    st.off_hours = settings_button(row, CONTROLS_NORMAL, CONTROLS_NO_ICON, "", off_hours_clicked);
    add_switch(row, "disp.autooff");
    row = settings_row(pane, "Bedside clock", nullptr);
    st.bed_hours = settings_button(row, CONTROLS_NORMAL, CONTROLS_NO_ICON, "", bed_hours_clicked);
    add_switch(row, "home.bed");
    show_all_hours();
}

static void display_changed(const char *key)
{
    if (strcmp(key, "disp.bright") == 0) {
        controls_slider_set(st.slider, (int)settings_shown()->v.brightness);
        show_percent();
    } else if (ONE_OF(key, "disp.off_from", "disp.off_to", "home.bed_from", "home.bed_to", "time.fmt")) {
        show_all_hours();
    } else {
        follow(key);
    }
}

const settings_pane_t SETTINGS_PANE_DISPLAY = {.build = build_display, .changed = display_changed};

/* ---- Time and place ---- */

void settings_page_set_search(city_search_t *search)
{
    st.search = search;
}

void settings_page_set_manual_clock(manual_clock_t *clock)
{
    st.clock = clock;
}

void settings_page_open_city(const char *typed)
{
    if (st.search != nullptr) {
        settings_city_open(st.search, typed);
    }
}

void settings_page_open_set_time(void)
{
    if (st.clock != nullptr) {
        settings_time_open(st.clock);
    }
}

static void city_clicked(lv_event_t *e)
{
    (void)e;
    settings_page_open_city(nullptr);
}

static void set_time_clicked(lv_event_t *e)
{
    (void)e;
    settings_page_open_set_time();
}

static void show_clock(void)
{
    char text[40] = "Not set";
    wall_time_t now;
    if (manual_clock_get(st.clock, &now)) {
        settings_view_date(text, sizeof text, &now, settings_use24());
    }
    controls_button_set_text(st.clock_button, text);
}

static void build_time(lv_obj_t *pane)
{
    start();
    const settings_values_t *v = &settings_shown()->v;
    bool by_hand = v->loc_auto == 0;
    place_info_t place;
    char name[PLACE_NAME_MAX * 2] = "";
    if (settings_get_place(settings_shown(), &place)) {
        settings_view_place(name, sizeof name, &place);
    }
    const char *found = name[0] != '\0' ? name : "Looking for it...";
    add_choice(settings_row(pane, "Location", by_hand ? nullptr : found), "loc.auto", 2,
               (const char *const[]){"Auto", "Manual"}, (const int32_t[]){1, 0});
    if (by_hand && st.search != nullptr) {
        (void)settings_button(settings_row(pane, "City", "The time zone follows the city"), CONTROLS_NORMAL, CONTROLS_NO_ICON,
                              name[0] != '\0' ? name : "Choose a city", city_clicked);
    }
    add_choice(settings_row(pane, "Clock", v->clock_manual == 0 && !by_hand ? "The time zone follows the location" : nullptr),
               "clk.manual", 2, (const char *const[]){"From the internet", "Manual"}, (const int32_t[]){0, 1});
    if (v->clock_manual != 0 && st.clock != nullptr) {
        st.clock_button = settings_button(settings_row(pane, "Set time", "Can drift, and is lost when the power goes"),
                                          CONTROLS_NORMAL, CONTROLS_NO_ICON, "", set_time_clicked);
        show_clock();
    }
    add_choice(settings_row(pane, "Time format", nullptr), "time.fmt", 3, (const char *const[]){"Auto", "24 h", "12 h"},
               (const int32_t[]){TIME_FMT_AUTO, TIME_FMT_24H, TIME_FMT_12H});
}

static void time_refresh(void)
{
    if (st.clock_button != nullptr) {
        show_clock();
    }
}

static void time_changed(const char *key)
{
    follow(key);
    if (ONE_OF(key, "loc.auto", "loc.place", "clk.manual")) {
        settings_pane_redraw();
    }
}

const settings_pane_t SETTINGS_PANE_TIME = {.build = build_time, .refresh = time_refresh, .changed = time_changed};

/* ---- Units ---- */

static void build_units(lv_obj_t *pane)
{
    start();
    const settings_t *s = settings_shown();
    const char *temperature = weather_use_fahrenheit(s) ? "Now " DEG "F, from your location" : "Now " DEG "C, from your location";
    const char *wind = weather_use_mph(s) ? "Now mph, from your location" : "Now km/h, from your location";
    add_choice(settings_row(pane, "Temperature", s->v.temp_unit == TEMP_AUTO ? temperature : nullptr), "u.temp", 3,
               (const char *const[]){"Auto", DEG "C", DEG "F"}, (const int32_t[]){TEMP_AUTO, TEMP_C, TEMP_F});
    add_choice(settings_row(pane, "Wind speed", s->v.wind_unit == WIND_AUTO ? wind : nullptr), "u.wind", 3,
               (const char *const[]){"Auto", "km/h", "mph"}, (const int32_t[]){WIND_AUTO, WIND_KMH, WIND_MPH});
}

static void units_changed(const char *key)
{
    follow(key);
    if (ONE_OF(key, "u.temp", "u.wind")) {
        settings_pane_redraw();   /* the lines under the names */
    }
}

const settings_pane_t SETTINGS_PANE_UNITS = {.build = build_units, .changed = units_changed};

/* ---- Home ---- */

static void build_home(lv_obj_t *pane)
{
    start();
    add_switch(settings_row(pane, "PC", "Hidden while the PC is off"), "home.pc");
    add_switch(settings_row(pane, "Stocks", "The first four on your list"), "home.stocks");
    add_switch(settings_row(pane, "Printer", "Only while something is printing"), "home.printer");
    add_switch(settings_row(pane, "Closest plane", "Hidden when nothing is in range"), "home.plane");
    add_switch(settings_row(pane, "AI usage", "Claude and ChatGPT limits"), "home.ai");
    constexpr int STEPS = 3;
    char limits[STEPS][8];
    for (int i = 0; i < STEPS; i++) {
        settings_view_heat(limits[i], sizeof limits[i], i, weather_use_fahrenheit(settings_shown()));
    }
    add_choice(settings_row(pane, "Warn when the PC is hotter than", nullptr), "home.hot", STEPS,
               (const char *const[]){limits[0], limits[1], limits[2]}, (const int32_t[]){0, 1, 2});
}

static void home_changed(const char *key)
{
    follow(key);
    if (strcmp(key, "u.temp") == 0) {
        settings_pane_redraw();
    }
}

const settings_pane_t SETTINGS_PANE_HOME = {.build = build_home, .changed = home_changed};

/* ---- Stocks ---- */

static void build_stocks(lv_obj_t *pane)
{
    start();
    add_switch(settings_row(pane, "Prices before and after hours", "US stocks only"), "st.ext");
    add_choice(settings_row(pane, "Refresh", nullptr), "st.refresh", 3, (const char *const[]){"1 min", "5 min", "15 min"},
               (const int32_t[]){1, 5, 15});
}

const settings_pane_t SETTINGS_PANE_STOCKS = {.build = build_stocks, .changed = follow};

/* ---- Flights ---- */

/* The distance is stored as a step, so with other units the step stays and its words follow. */
static void build_flights(lv_obj_t *pane)
{
    start();
    int units = (int)settings_shown()->v.fl_units;
    add_choice(settings_row(pane, "Units", nullptr), "fl.units", 2, (const char *const[]){"ft, kt, nm", "m, km/h, km"},
               (const int32_t[]){FLIGHT_UNITS_AVIATION, FLIGHT_UNITS_METRIC});
    constexpr int STEPS = 3;
    char distances[STEPS][16];
    for (int i = 0; i < STEPS; i++) {
        flights_fmt_radius(distances[i], sizeof distances[i], flights_radius_nm(i, units), units);
    }
    add_choice(settings_row(pane, "Show planes within", nullptr), "fl.radius", STEPS,
               (const char *const[]){distances[0], distances[1], distances[2]}, (const int32_t[]){0, 1, 2});
}

static void flights_changed(const char *key)
{
    follow(key);
    if (strcmp(key, "fl.units") == 0) {
        settings_pane_redraw();
    }
}

const settings_pane_t SETTINGS_PANE_FLIGHTS = {.build = build_flights, .changed = flights_changed};

/* ---- Developer ---- */

/* What the rows say about the saved log, so that they are built again only when it changes. */
typedef struct {
    const char *trouble;      /* under "Save log"; nullptr for nothing */
    bool        no_card;
    char        saved[40];    /* under "Saved"; "" for none */
    bool        can_delete;
} log_words_t;

static struct {
    logsave_t  *log;
    log_words_t shown;
    bool        asking;
    uint32_t    asked_at;
} dev;

void settings_page_set_log(logsave_t *log)
{
    dev.log = log;
}

static logsave_info_t log_info(void)
{
    logsave_info_t info = {};
    if (dev.log != nullptr) {
        logsave_info(dev.log, &info);
    }
    return info;
}

void settings_card_text(char *buf, size_t cap)
{
    logsave_info_t info = log_info();
    settings_view_card(buf, cap, info.looked, info.card, info.size, info.free);
}

static log_words_t log_words(void)
{
    logsave_info_t info = log_info();
    log_words_t words = {};
    words.no_card = info.looked && info.state == LOGSAVE_NO_CARD;
    words.trouble = words.no_card                  ? "No memory card"
                    : info.state == LOGSAVE_FULL   ? "The card is full"
                    : info.state == LOGSAVE_FAILED ? "The card cannot be written"
                                                   : nullptr;
    if (info.card) {
        settings_view_log_saved(words.saved, sizeof words.saved, info.used, info.days);
        words.can_delete = info.used > 0;
    }
    return words;
}

static void delete_clicked(lv_event_t *e)
{
    (void)e;
    dev.asking = true;
    dev.asked_at = lv_tick_get();
    settings_pane_redraw();
}

static void keep_clicked(lv_event_t *e)
{
    (void)e;
    dev.asking = false;
    settings_pane_redraw();
}

static void delete_sure_clicked(lv_event_t *e)
{
    logsave_delete(dev.log);   /* the log's own task removes the files */
    keep_clicked(e);
}

static void build_developer(lv_obj_t *pane)
{
    start();
    dev.shown = log_words();
    const log_words_t *w = &dev.shown;
    add_switch(settings_row(pane, "Save log", w->trouble), "log.save");
    add_choice(settings_row(pane, "Size limit", nullptr), "log.size", 4, (const char *const[]){"1 MB", "5 MB", "20 MB", "100 MB"},
               (const int32_t[]){1, 5, 20, 100});
    bool keep_all = value_of("log.all") != 0;
    add_switch(settings_row(pane, "Keep everything", keep_all ? "Old logs are not deleted" : nullptr), "log.all");
    add_switch(settings_row(pane, "Detailed log", nullptr), "log.detail");
    lv_obj_t *row = settings_row(pane, "Saved", w->saved[0] != '\0' ? w->saved : nullptr);
    if (w->saved[0] == '\0') {
        (void)settings_value(row, "--");
    } else if (w->can_delete && dev.asking) {
        (void)settings_button(row, CONTROLS_NORMAL, CONTROLS_NO_ICON, "Keep", keep_clicked);
        (void)settings_button(row, CONTROLS_DANGER, CONTROLS_NO_ICON, "Delete all?", delete_sure_clicked);
    } else if (w->can_delete) {
        (void)settings_button(row, CONTROLS_DANGER, CONTROLS_NO_ICON, "Delete", delete_clicked);
    }
    if (w->no_card) {
        controls_switch_set(st.bound[0].control, false);   /* the setting stays as it is */
        for (int i = 0; i < st.count; i++) {
            controls_disable(st.bound[i].control);
        }
    } else if (keep_all) {
        controls_disable(st.bound[1].control);
    }
}

static void developer_refresh(void)
{
    if (dev.asking && lv_tick_elaps(dev.asked_at) >= DELETE_ASK_MS) {
        dev.asking = false;
        settings_pane_redraw();
    }
    log_words_t now = log_words();
    if (now.trouble != dev.shown.trouble || now.can_delete != dev.shown.can_delete || strcmp(now.saved, dev.shown.saved) != 0) {
        settings_pane_redraw();
    }
}

static void developer_changed(const char *key)
{
    if (strcmp(key, "log.all") == 0 || dev.shown.no_card) {
        settings_pane_redraw();
    } else {
        follow(key);
    }
}

static void developer_leave(void)
{
    dev.asking = false;
}

const settings_pane_t SETTINGS_PANE_DEVELOPER = {.build = build_developer, .leave = developer_leave,
                                                 .refresh = developer_refresh, .changed = developer_changed};
