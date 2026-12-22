/* What version 2's Home shows in its two rows and what is lit (docs/v2-guide.md section 7). The left block (clock,
 * date, temperature, picture) is always there and is not listed; only its "until" time is decided here. home.h is
 * the old Home page's. Pure C, no LVGL, no platform headers. */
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
#include "weather/weather.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr int HOME_STOCKS_MAX = 4;       /* the first ones of the watchlist */
constexpr int HOME_PRINT_NEAR_MIN = 5;   /* "nearly done": this many minutes left or fewer */

typedef enum : uint8_t {
    HOME_BLOCK_NONE = 0,
    HOME_BLOCK_PC,       /* CPU and GPU; with the temperature too while lit */
    HOME_BLOCK_DAYS,     /* the next four days */
    HOME_BLOCK_STOCKS,   /* rows in the top row, tiles in the bottom row */
    HOME_BLOCK_PRINT,
    HOME_BLOCK_PLANE,    /* the closest one */
    HOME_BLOCK_FOCUS     /* running, paused or time is up */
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

typedef struct {
    home_row_t  top, bottom;
    int         stock_count;    /* how many stocks the stocks block shows, 0 without one */
    bool        hot_gpu;        /* with HOME_LIT_PC_HOT: the hotter part is the GPU, else the CPU */
    int         hot_temp;       /* its temperature, whole degrees C */
    int         hot_limit;      /* the setting */
    home_data_t weather;        /* the left block */
    opt_i16_t   precip_until;   /* "Snow until 22:00": minutes after midnight; missing = show the condition */
} home_rows_t;

/* A record that was never received is nullptr; its freshness is then not read. The freshness of a record is what
 * the store says of it (store_read). `focus` and `time` may be nullptr. */
typedef struct {
    const settings_t    *settings;
    const focus_t       *focus;
    const time_rec_t    *time;
    const weather_rec_t *weather;
    const sys_rec_t     *sys;
    const stocks_rec_t  *stocks;
    const printer_rec_t *printer;
    const flights_rec_t *flights;
    rec_freshness_t      weather_age, sys_age, stocks_age, printer_age, flights_age;
} home_input_t;

/* The rules, in short: a PC that is off (or hidden) gives its place to the next days. A hot PC takes the top row.
 * The bottom row is, in this order: time is up, print failed, print paused, print nearly done (each alone and lit);
 * otherwise the print and the running Focus timer, or what there is of the print or Focus and the closest plane.
 * With nothing for the bottom row the stocks move down to it, and without stocks the next days do, unless they are
 * already on top. A switch turned off in the settings hides the block and its warning. */
void home_rows_decide(const home_input_t *in, home_rows_t *out);

#ifdef __cplusplus
}
#endif
#endif
