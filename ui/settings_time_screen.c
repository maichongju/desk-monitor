/* "Set time", a smaller screen of Settings: the date and time as they read on the wall. The clock is set with the button and
 * not before; the arrow leaves it as it was. */
#include "settings_blocks.h"

#include <stdio.h>

#include "clockfmt.h"
#include "drum.h"
#include "settings_view.h"
#include "text.h"

/* With 24 hours, and with AM and PM: the blocks, and the drums from the left of the screen. */
typedef struct {
    layout_rect_t date, time;
    struct {
        int16_t x, w;
    } day, month, year, hour, minute;
    int16_t half_x;
} places_t;

constexpr places_t PLACES_24 = {.date = {16, 60, 607, 376}, .time = {637, 60, 463, 376}, .day = {84, 120}, .month = {220, 150},
                                .year = {386, 170}, .hour = {719, 130}, .minute = {889, 130}};
constexpr places_t PLACES_12 = {.date = {16, 60, 558, 376}, .time = {588, 60, 512, 376}, .day = {77, 112}, .month = {205, 134},
                                .year = {355, 158}, .hour = {670, 104}, .minute = {814, 104}, .half_x = 934};
constexpr layout_rect_t SET = {1114, 60, 150, 376};
constexpr int NAME_X = 25;
constexpr int NAME_Y = 43;
constexpr int CIRCLE = 84;
constexpr int CIRCLE_Y = 125;
constexpr int SET_Y = 245;

static struct {
    manual_clock_t *clock;
    bool            use24;
    int             days;      /* on the drum: as many as the month has */
    lv_obj_t       *page, *day, *month, *year, *hour, *minute, *half;
} sc;

static int year_now(void)
{
    return MANUAL_CLOCK_YEAR_MIN + drum_get(sc.year);
}

/* As many days as the month and year have; a day past the end becomes the last. */
static void fit_days(int day)
{
    int month = drum_get(sc.month) + 1, days = manual_clock_days_in_month(year_now(), month);
    if (days != sc.days) {
        char options[31 * 3 + 1];
        sc.days = days;
        drum_numbers(options, sizeof options, 1, days, 1, false);
        drum_set_options(sc.day, options);
    }
    drum_set(sc.day, settings_view_day(year_now(), month, day) - 1);
}

static void month_turned(lv_event_t *e)
{
    (void)e;
    fit_days(drum_get(sc.day) + 1);
}

static wall_time_t read_drums(void)
{
    bool pm = sc.half != nullptr && drum_half_pm(sc.half);
    return (wall_time_t){.year = year_now(), .month = drum_get(sc.month) + 1, .day = drum_get(sc.day) + 1,
                         .hour = settings_view_hour_of(drum_get(sc.hour), pm, sc.use24), .minute = drum_get(sc.minute)};
}

static void set_clicked(lv_event_t *e)
{
    (void)e;
    wall_time_t t = read_drums();
    if (manual_clock_set(sc.clock, &t)) {
        settings_screen_close();
    }
}

static void build_set(void)
{
    lv_obj_t *button = lv_obj_create(sc.page);   /* the whole block is the target */
    lv_obj_remove_style_all(button);
    lv_obj_set_scrollable(button, false);
    lv_obj_set_pos(button, SET.x, SET.y);
    lv_obj_set_size(button, SET.w, SET.h);
    lv_obj_add_event_cb(button, set_clicked, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *circle = lv_obj_create(button);
    lv_obj_remove_style_all(circle);
    lv_obj_set_clickable(circle, false);
    lv_obj_set_pos(circle, (SET.w - CIRCLE) / 2, CIRCLE_Y);
    lv_obj_set_size(circle, CIRCLE, CIRCLE);
    lv_obj_set_style_radius(circle, CIRCLE / 2, 0);
    lv_obj_set_style_bg_color(circle, STYLE_MAIN, 0);
    lv_obj_set_style_bg_opa(circle, LV_OPA_COVER, 0);
    lv_obj_center(icon_create(circle, ICON_CHECK, STYLE_ICON_36, STYLE_TEXT));
    text_place(text_create(button, STYLE_BODY, STYLE_TEXT, "Set"), SET.w / 2, SET_Y, LV_TEXT_ALIGN_CENTER);
}

static void month_names(char *buf, size_t cap)
{
    size_t at = 0;
    for (int m = 1; m <= 12 && at < cap; m++) {
        at += (size_t)snprintf(buf + at, cap - at, "%s%.3s", m > 1 ? "\n" : "", clockfmt_month(m));
    }
}

static void add_name(layout_rect_t block, const char *name)
{
    text_place(text_create(sc.page, STYLE_BODY, STYLE_TEXT, name), block.x + NAME_X, block.y + NAME_Y, LV_TEXT_ALIGN_LEFT);
}

static void build(const wall_time_t *t)
{
    static char options[(MANUAL_CLOCK_YEAR_MAX - MANUAL_CLOCK_YEAR_MIN + 1) * 5 + 1];   /* the years are the longest */
    sc.use24 = settings_use24();
    const places_t p = sc.use24 ? PLACES_24 : PLACES_12;
    int y = p.date.y;
    lv_obj_clean(sc.page);
    settings_blocks_start();
    settings_blocks_add(p.date, GRID_BLOCK_RADIUS);
    settings_blocks_add(p.time, GRID_BLOCK_RADIUS);
    settings_blocks_add(SET, GRID_BLOCK_RADIUS);
    settings_blocks_show();

    add_name(p.date, "Date");
    sc.days = 0;
    sc.day = drum_create(sc.page, p.day.x, y, p.day.w, "Day", "1", true);
    month_names(options, sizeof options);
    sc.month = drum_create(sc.page, p.month.x, y, p.month.w, "Month", options, true);
    drum_numbers(options, sizeof options, MANUAL_CLOCK_YEAR_MIN, MANUAL_CLOCK_YEAR_MAX, 1, false);
    sc.year = drum_create(sc.page, p.year.x, y, p.year.w, "Year", options, false);
    drum_set(sc.month, t->month - 1);
    drum_set(sc.year, t->year - MANUAL_CLOCK_YEAR_MIN);
    fit_days(t->day);
    lv_obj_add_event_cb(sc.month, month_turned, LV_EVENT_VALUE_CHANGED, nullptr);
    lv_obj_add_event_cb(sc.year, month_turned, LV_EVENT_VALUE_CHANGED, nullptr);

    add_name(p.time, "Time");
    drum_numbers(options, sizeof options, sc.use24 ? 0 : 1, sc.use24 ? 23 : 12, 1, sc.use24);
    sc.hour = drum_create(sc.page, p.hour.x, y, p.hour.w, "Hour", options, true);
    drum_dots(sc.page, (p.hour.x + p.hour.w + p.minute.x) / 2, y);
    drum_numbers(options, sizeof options, 0, 59, 1, true);
    sc.minute = drum_create(sc.page, p.minute.x, y, p.minute.w, "Minute", options, true);
    sc.half = sc.use24 ? nullptr : drum_half_create(sc.page, p.half_x, y, t->hour >= 12);
    drum_set(sc.hour, settings_view_hour_row(t->hour, sc.use24));
    drum_set(sc.minute, t->minute);
    build_set();
}

static void refresh(void)
{
    if (sc.use24 != settings_use24()) {   /* changed elsewhere meanwhile */
        wall_time_t t = read_drums();
        build(&t);
    }
}

void settings_time_open(manual_clock_t *clock)
{
    static const settings_screen_t SCREEN = {.refresh = refresh};
    wall_time_t t;
    if (!manual_clock_get(clock, &t)) {
        t = (wall_time_t){.year = 2026, .month = 1, .day = 1, .hour = 12};
    }
    sc.clock = clock;
    sc.page = settings_screen_open("Set time", &SCREEN);
    build(&t);
}
