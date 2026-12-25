/* Settings: one table-driven struct, the source of truth for touch, web page and PC agent.
 * Every change goes through settings_set(), which validates, notifies and schedules a debounced
 * write. Pure C; storage goes through hal_kv_t. */
#ifndef SETTINGS_H
#define SETTINGS_H

#include <stdbool.h>
#include <stdint.h>

#include "hal.h"
#include "place/place.h"
#include "place/tz.h"
#include "stocks/stocks.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { TIME_FMT_AUTO = 0, TIME_FMT_24H, TIME_FMT_12H } time_fmt_t;
typedef enum { TEMP_AUTO = 0, TEMP_C, TEMP_F } temp_unit_t;
typedef enum { WIND_AUTO = 0, WIND_KMH, WIND_MPH } wind_unit_t;

/* The pages whose order and visibility the user sets. Home is always first and is not one of them. The numbers are
 * stored: add at the end only. */
typedef enum : uint8_t {
    SETTINGS_PAGE_SYSTEM,
    SETTINGS_PAGE_WEATHER,
    SETTINGS_PAGE_STOCKS,
    SETTINGS_PAGE_PRINTER,
    SETTINGS_PAGE_FLIGHTS,
    SETTINGS_PAGE_USAGE,
    SETTINGS_PAGE_COUNT
} settings_page_t;

/* All fields are int32_t so the key table can address them by offset. */
typedef struct {
    int32_t brightness;   /* percent, 5..100 */
    int32_t sleep_s;      /* idle seconds before sleep, 0 = never */
    int32_t time_fmt;     /* time_fmt_t */
    int32_t temp_unit;    /* temp_unit_t */
    int32_t wind_unit;    /* wind_unit_t */
    int32_t focus_mins;   /* the Focus timer's chosen length in minutes (focus.h) */
    int32_t auto_off;     /* 0/1: screen off between off_from and off_to every day */
    int32_t off_from, off_to;       /* minutes after midnight, 0..1439 */
    int32_t bed_on;       /* 0/1: bedside screen between bed_from and bed_to */
    int32_t bed_from, bed_to;       /* minutes after midnight, 0..1439 */
    int32_t loc_auto;     /* 1: the place comes from the network address (ipgeo.h), 0: set by hand */
    int32_t clock_manual; /* 0: the time comes from the network, 1: set by hand (manual_clock.h; the time itself is not stored) */
    int32_t st_refresh;   /* stock quotes refresh interval in minutes (the Settings screen offers 1, 5, 15) */
    int32_t st_ext;       /* 0/1: pre-market, after hours and overnight prices */
    int32_t fl_units;     /* Flights page: 0 aviation (ft, kt, nm), 1 metric (m, km/h, km) */
    int32_t fl_radius;    /* Flights page: the circle around home, step 0..2 (25, 50, 100 nm; 50, 100, 200 km), flights.h */
    int32_t home_pc_on, home_stocks_on, home_printer_on, home_plane_on;   /* 0/1: shown on Home (home_rows.h) */
    int32_t home_usage_on;   /* 0/1: the AI usage block on Home */
    int32_t pc_hot;       /* the PC heat warning, step 0..2: 80, 85 or 90 degrees C, settings_pc_hot_degrees() */
    int32_t page_order;   /* one hex digit per position, the first page in the lowest: a settings_page_t, each once */
    int32_t page_hidden;  /* bit n set: page n (settings_page_t) is left out of the swipes */
    int32_t top_bar;      /* 0/1: the title bar over every page but Home (top_bar.h) */
    int32_t log_save;     /* 0/1: the log is saved to the memory card (logsave.h) */
    int32_t log_mb;       /* what the saved log may take in all: 1, 5, 20 or 100 MB */
    int32_t log_all;      /* 0/1: no old log file is removed; saving stops when the card is nearly full */
    int32_t log_detail;   /* 0/1: debug lines in the log too */
} settings_values_t;

typedef enum {
    SET_OK = 0,
    SET_UNKNOWN_KEY,
    SET_BAD_VALUE,   /* outside the allowed range; the stored value is unchanged */
} set_result_t;

#define SETTINGS_MAX_LISTENERS 8
#define SETTINGS_SAVE_DELAY_MS 2000u

/* Called after a value changed. `key` is the changed key's name. */
typedef void (*settings_listener_t)(const char *key, void *user);

typedef struct {
    settings_values_t v;
    place_info_t      place;        /* the last place found or picked; valid when have_place */
    bool              have_place;
    char              zone[TZ_NAME_MAX];   /* the place's time zone (IANA), "" while unknown */
    char              watch[STOCKS_MAX][STOCK_SYMBOL_MAX];   /* the stocks watchlist, in order */
    int               watch_count;
    const hal_kv_t   *kv;
    struct { settings_listener_t fn; void *user; } listeners[SETTINGS_MAX_LISTENERS];
    int      listener_count;
    bool     dirty;
    uint32_t dirty_since_ms;
} settings_t;

/* Defaults, then values from storage. Out-of-range stored values fall back to the default for
 * that key only. `kv` may be NULL (nothing is stored). */
void settings_init(settings_t *s, const hal_kv_t *kv);

/* Validate and apply one value by key name (e.g. "disp.bright"). */
set_result_t settings_set(settings_t *s, const char *key, int32_t value, uint32_t now_ms);

/* Read one value by key name; false for an unknown key. */
bool settings_get(const settings_t *s, const char *key, int32_t *out);

/* Whether settings_set() would take this value: a known key, inside its range and, for the page order, every page
 * exactly once. */
[[nodiscard]] bool settings_value_ok(const char *key, int32_t value);

/* The temperature the PC heat warning starts at, in degrees C. */
int settings_pc_hot_degrees(const settings_t *s);

/* The pages in the user's order, hidden ones included. */
void settings_page_list(const settings_t *s, settings_page_t out[SETTINGS_PAGE_COUNT]);

/* The "pg.order" value for a list of every page. */
int32_t settings_pack_pages(const settings_page_t order[SETTINGS_PAGE_COUNT]);

[[nodiscard]] bool settings_page_hidden(const settings_t *s, settings_page_t page);

/* The place the weather is for, kept apart from the integer keys because it has text. It is the last place
 * found from the network address or picked in the city search, and it survives a restart, so the device
 * shows weather at once and an offline start keeps it. False when none was saved. */
bool settings_get_place(const settings_t *s, place_info_t *out);

/* Saves a place (name not empty, coordinates on the globe; anything else is ignored) and notifies
 * listeners with the key "loc.place" when it differs from the saved one. */
void settings_set_place(settings_t *s, const place_info_t *place, uint32_t now_ms);

/* The time zone of the place (IANA name, place/tz.h), as the weather service reports it. It is kept apart from the
 * place because it comes later. "" while unknown. Saved; a name tz.h does not know is ignored. */
const char *settings_zone(const settings_t *s);
void        settings_set_zone(settings_t *s, const char *zone, uint32_t now_ms);

/* The stocks watchlist, up to STOCKS_MAX symbols in page order, kept apart from the integer keys because
 * it has text. Defaults to a short starter list until the user edits it. */
int         settings_watch_count(const settings_t *s);
const char *settings_watch_symbol(const settings_t *s, int index);

/* Replaces the list. Symbols are normalized (upper case) and the invalid ones, duplicates and anything
 * past STOCKS_MAX are dropped. Notifies listeners with the key "st.list" when the result differs. */
void settings_set_watchlist(settings_t *s, const char *const *symbols, size_t count, uint32_t now_ms);

bool settings_subscribe(settings_t *s, settings_listener_t fn, void *user);

/* Writes changed values once SETTINGS_SAVE_DELAY_MS has passed since the first unsaved change.
 * Call from the main loop. */
void settings_tick(settings_t *s, uint32_t now_ms);

/* Write now (shutdown, reboot). */
bool settings_flush(settings_t *s);

/* Key table access, for the web page and agent to list what exists. */
int         settings_key_count(void);
const char *settings_key_name(int index);
bool        settings_key_range(const char *key, int32_t *min, int32_t *max, int32_t *def);

#ifdef __cplusplus
}
#endif
#endif
