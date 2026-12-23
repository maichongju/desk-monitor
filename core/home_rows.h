/* What version 2's Home shows in its two rows and what is lit (docs/v2-guide.md section 7). The left block (clock,
 * date, temperature, picture) is always there and is not listed; only its "until" time is decided here. Pure C, no
 * LVGL, no platform headers. */
#ifndef HOME_ROWS_H
#define HOME_ROWS_H

#include <stdbool.h>
#include <stdint.h>

#include "base/rec.h"
#include "flights/flights.h"
#include "focus.h"
#include "printer/printer.h"
#include "records.h"
#include "settings.h"
#include "stocks/stocks.h"
#include "system/usage.h"
#include "weather/weather.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr int HOME_STOCKS_MAX = 4;       /* the first ones of the watchlist */
constexpr int HOME_PRINT_NEAR_MIN = 5;   /* "nearly done": this many minutes left or fewer */
constexpr int HOME_HOT_MARGIN = 3;       /* the heat warning goes off this many degrees below its limit */

typedef enum : uint8_t {
    HOME_BLOCK_NONE = 0,
    HOME_BLOCK_PC,       /* CPU and GPU; with the temperature too while lit */
    HOME_BLOCK_DAYS,     /* the next four days */
    HOME_BLOCK_STOCKS,   /* rows in the top row, tiles in the bottom row */
    HOME_BLOCK_PRINT,
    HOME_BLOCK_PLANE,    /* the closest one */
    HOME_BLOCK_FOCUS,    /* running, paused or time is up */
    HOME_BLOCK_USAGE        /* the Claude and ChatGPT limits */
} home_block_t;

typedef enum : uint8_t {
    HOME_DATA_READY = 0,
    HOME_DATA_OLD,       /* dimmed, with its age */
    HOME_DATA_LOADING    /* nothing heard yet: grey shapes */
} home_data_t;

typedef enum : uint8_t {
    HOME_LIT_NONE = 0,
    HOME_LIT_PC_HOT,
    HOME_LIT_PRINT_NEAR,
    HOME_LIT_PRINT_PAUSED,
    HOME_LIT_PRINT_FAILED,
    HOME_LIT_FOCUS_UP
} home_lit_t;

/* The blocks of one row, left to right. One block alone takes the row. A lit row has one block. */
typedef struct {
    uint8_t      count;      /* 0..2; a bottom row of 0 leaves the whole height to the top row */
    home_block_t block[2];
    home_data_t  data[2];
    home_lit_t   lit;
} home_row_t;

/* What the decision has to remember from one time to the next. Zeroed at the start; the caller keeps it, passes it in
 * and takes the new one from the result. */
typedef struct {
    bool hot;                            /* the heat warning was on */
    bool failure_dismissed;              /* the owner tapped a failed print away: this one */
    char failed_task[PRINTER_TASK_MAX];
    char failed_file[PRINTER_FILE_MAX];
} home_memory_t;

/* The orange clock beside the date. */
typedef enum : uint8_t {
    HOME_NOTE_NONE = 0,
    HOME_NOTE_OLD,        /* "Updated 35 min ago" */
    HOME_NOTE_NO_WIFI     /* "No Wi-Fi, 35 min" */
} home_note_t;

typedef struct {
    home_row_t  top, bottom;
    int         stock_count;    /* how many stocks the stocks block shows, 0 without one */
    bool        hot_gpu;        /* with HOME_LIT_PC_HOT: the hotter part is the GPU, else the CPU */
    int         hot_temp;       /* its temperature, whole degrees C */
    int         hot_limit;      /* the setting */
    home_data_t weather;        /* the left block */
    opt_i16_t   precip_until;   /* "Snow until 22:00": minutes after midnight; missing = show the condition */
    home_note_t note;
    uint32_t    note_age_ms;    /* how old the oldest of the weather and the shown stocks is; 0 = nothing was heard */
    home_memory_t memory;       /* to pass in the next time */
} home_rows_t;

/* A record that was never received is nullptr; its freshness is then not read. The freshness of a record is what
 * the store says of it (store_read). `focus`, `time` and `memory` may be nullptr. */
typedef struct {
    const settings_t    *settings;
    const focus_t       *focus;
    const time_rec_t    *time;
    const weather_rec_t *weather;
    const sys_rec_t     *sys;
    const stocks_rec_t  *stocks;
    const printer_rec_t *printer;
    const flights_rec_t *flights;
    const usage_rec_t   *usage;
    const home_memory_t *memory;
    rec_freshness_t      weather_age, sys_age, stocks_age, printer_age, flights_age;
    uint32_t             weather_age_ms, stocks_age_ms, usage_age_ms;   /* how long ago they arrived */
    bool                 wifi_lost;
} home_input_t;

/* The rules, in short: a PC that is off (or hidden) gives its place to the next days. A hot PC takes the top row.
 * The bottom row is, in this order: time is up, print failed, print paused, print nearly done (each alone and lit);
 * otherwise what fits of, in this order, the print, the running Focus timer, the AI usage and the closest plane. AI usage
 * is there while some service has numbers, however old; old ones are dimmed, and do not count for the orange clock.
 * At the very first start, before the weather and any plane was heard, the plane's place is kept with grey shapes.
 * With nothing for the bottom row the stocks move down to it, and without stocks the next days do, unless they are
 * already on top. A switch turned off in the settings hides the block and its warning.
 * The heat warning comes on at the limit and goes off HOME_HOT_MARGIN below it, so it does not flicker. A failed print
 * that was dismissed leaves, until another print fails.
 * A lost Wi-Fi connection is told at once; what is shown is dimmed only when it is old by its own limit. */
void home_rows_decide(const home_input_t *in, home_rows_t *out);

/* The heat rule of one temperature, in whole degrees C: on at the limit, and then on until HOME_HOT_MARGIN below it.
 * Home asks it for the hotter of the two parts, the System page for each. */
[[nodiscard]] bool home_hot(bool was_hot, int degrees, int limit);

/* Whether this failed print is the one that was tapped away. */
[[nodiscard]] bool home_failure_dismissed(const home_memory_t *memory, const printer_rec_t *printer);

/* A tap on the failed print: it leaves Home until another print fails. `printer` is the record that is shown. */
void home_dismiss_failure(home_memory_t *memory, const printer_rec_t *printer);

#ifdef __cplusplus
}
#endif
#endif
