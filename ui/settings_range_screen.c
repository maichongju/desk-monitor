/* Two times of day on one screen, a smaller screen of Settings: when the display turns off and when the bedside clock comes.
 * Each is saved as it is turned; the bar says how long the hours are. */
#include "settings_blocks.h"

#include "drum.h"
#include "settings_view.h"
#include "text.h"

constexpr layout_rect_t BLOCK[] = {{16, 60, 617, 376}, {647, 60, 617, 376}};
constexpr int NAME_X = 25;
constexpr int NAME_Y = 43;

/* From the left of a block, with and without AM and PM. */
constexpr int WIDE_W = 150;
constexpr int WIDE_HOUR_X = 139;
constexpr int WIDE_MINUTE_X = 329;
constexpr int NARROW_W = 140;
constexpr int NARROW_HOUR_X = 99;
constexpr int NARROW_MINUTE_X = 279;
constexpr int NARROW_HALF_X = 435;

typedef struct {
    const char *key;
    int32_t     minutes;                  /* on the drums */
    lv_obj_t   *hour, *minute, *half;     /* `half` is nullptr with 24 hours */
} time_drums_t;

static struct {
    time_drums_t time[2];
    const char  *word;
    char         total[32];
    bool         use24;
    lv_obj_t    *page;
} ra;

static int32_t stored(const time_drums_t *t)
{
    int32_t value = 0;
    (void)settings_get(settings_shown(), t->key, &value);
    return value;
}

static void show_total(void)
{
    settings_view_total(ra.total, sizeof ra.total, ra.word, (int)ra.time[0].minutes, (int)ra.time[1].minutes);
    settings_screen_note(ra.total);
}

/* Minutes set from the web page or the PC may lie between two steps; the drum shows the one before and leaves them. */
static void show_time(time_drums_t *t)
{
    int hour = (int)t->minutes / 60;
    drum_set(t->hour, settings_view_hour_row(hour, ra.use24));
    drum_set(t->minute, (int)t->minutes % 60 / SETTINGS_VIEW_MINUTE_STEP);
    if (t->half != nullptr) {
        drum_half_set(t->half, hour >= 12);
    }
}

static void turned(lv_event_t *e)
{
    time_drums_t *t = lv_event_get_user_data(e);
    const lv_obj_t *part = lv_event_get_current_target_obj(e);
    int minute = part == t->minute ? drum_get(t->minute) * SETTINGS_VIEW_MINUTE_STEP : (int)t->minutes % 60;
    int hour = settings_view_hour_of(drum_get(t->hour), t->half != nullptr && drum_half_pm(t->half), ra.use24);
    t->minutes = hour * 60 + minute;
    settings_set(settings_shown(), t->key, t->minutes, lv_tick_get());
    show_total();
}

static void build_time(int i)
{
    time_drums_t *t = &ra.time[i];
    int x = BLOCK[i].x, y = BLOCK[i].y, w = ra.use24 ? WIDE_W : NARROW_W;
    int hour_x = x + (ra.use24 ? WIDE_HOUR_X : NARROW_HOUR_X), minute_x = x + (ra.use24 ? WIDE_MINUTE_X : NARROW_MINUTE_X);
    char options[24 * 3 + 1];
    text_place(text_create(ra.page, STYLE_BODY, STYLE_TEXT, i == 0 ? "From" : "Until"), x + NAME_X, y + NAME_Y, LV_TEXT_ALIGN_LEFT);
    drum_numbers(options, sizeof options, ra.use24 ? 0 : 1, ra.use24 ? 23 : 12, 1, ra.use24);
    t->hour = drum_create(ra.page, hour_x, y, w, "Hour", options, true);
    drum_dots(ra.page, (hour_x + w + minute_x) / 2, y);
    drum_numbers(options, sizeof options, 0, 59, SETTINGS_VIEW_MINUTE_STEP, true);
    t->minute = drum_create(ra.page, minute_x, y, w, "Minute", options, true);
    t->half = ra.use24 ? nullptr : drum_half_create(ra.page, x + NARROW_HALF_X, y, false);
    lv_obj_add_event_cb(t->hour, turned, LV_EVENT_VALUE_CHANGED, t);
    lv_obj_add_event_cb(t->minute, turned, LV_EVENT_VALUE_CHANGED, t);
    if (t->half != nullptr) {
        lv_obj_add_event_cb(t->half, turned, LV_EVENT_VALUE_CHANGED, t);
    }
    t->minutes = stored(t);
    show_time(t);
}

static void build(void)
{
    ra.use24 = settings_use24();
    lv_obj_clean(ra.page);
    settings_blocks_start();
    for (int i = 0; i < 2; i++) {
        settings_blocks_add(BLOCK[i], GRID_BLOCK_RADIUS);
        build_time(i);
    }
    settings_blocks_show();
    show_total();
}

/* Changed elsewhere meanwhile. */
static void refresh(void)
{
    if (ra.use24 != settings_use24()) {
        build();
        return;
    }
    for (int i = 0; i < 2; i++) {
        time_drums_t *t = &ra.time[i];
        if (t->minutes != stored(t)) {
            t->minutes = stored(t);
            show_time(t);
            show_total();
        }
    }
}

void settings_range_open(const char *from_key, const char *to_key, const char *title, const char *word)
{
    static const settings_screen_t SCREEN = {.refresh = refresh};
    ra.time[0].key = from_key;
    ra.time[1].key = to_key;
    ra.word = word;
    ra.page = settings_screen_open(title, &SCREEN);
    build();
}
