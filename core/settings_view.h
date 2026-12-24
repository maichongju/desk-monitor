/* What the Settings screens say and how their controls count (docs/v2-guide.md, section 7). Pure C, no LVGL. */
#ifndef SETTINGS_VIEW_H
#define SETTINGS_VIEW_H

#include <stddef.h>
#include <stdint.h>

#include "manual_clock.h"
#include "place/place.h"
#include "printer/printer_link.h"
#include "printer/printer_view.h"
#include "settings.h"
#include "system/pairing.h"
#include "wifi.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- times of day, in minutes after midnight ---- */

/* The minutes drum of the two hour ranges has this step. */
constexpr int SETTINGS_VIEW_MINUTE_STEP = 5;

/* "22:30" or "10:30 PM". */
void settings_view_time(char *buf, size_t cap, int minutes, bool use24);

/* "22:30 to 07:00". */
void settings_view_range(char *buf, size_t cap, int from, int to, bool use24);

/* How long a range is: "Off for 6 hours", "On for 8 h 30 min"; `word` is "On" or "Off". It may cross midnight. The same
 * time twice is no time at all, as bedside_hours() has it: "Never off". */
void settings_view_total(char *buf, size_t cap, const char *word, int from, int to);

/* The hour drum has 24 rows from 0, or 12 rows from 1 with AM and PM beside it. */
[[nodiscard]] int settings_view_hour_row(int hour, bool use24);
[[nodiscard]] int settings_view_hour_of(int row, bool pm, bool use24);

/* ---- the manual clock ---- */

/* "22 Dec 2026, 17:48". */
void settings_view_date(char *buf, size_t cap, const wall_time_t *t, bool use24);

/* The day itself, or the month's last one when it has fewer. */
[[nodiscard]] int settings_view_day(int year, int month, int day);

/* ---- places ---- */

/* "Toronto, Canada": short enough for a button. */
void settings_view_place(char *buf, size_t cap, const place_info_t *p);

/* What tells one "London" from the next: "Ontario, Canada". */
void settings_view_place_rest(char *buf, size_t cap, const place_info_t *p);

/* ---- the heat limit ---- */

/* The limit of `step` (0 to 2) as it reads in the chosen unit: "85°" or "185°". */
void settings_view_heat(char *buf, size_t cap, int step, bool fahrenheit);

/* ---- the order of the pages ---- */

/* Moves the page at `place` one up (-1) or down (+1). False, and nothing changes, at the ends. */
[[nodiscard]] bool settings_view_move_page(settings_page_t order[SETTINGS_PAGE_COUNT], int place, int by);

/* ---- Wi-Fi ---- */

constexpr size_t SETTINGS_VIEW_PASS_MIN = 8;   /* a Wi-Fi password has 8 to 63 characters */

typedef struct {
    char name[HAL_WIFI_SSID_MAX + 1];   /* the network, or "Not connected" */
    char note[48];                      /* "" for none */
    bool warn;                          /* the note says that something went wrong */
    bool connected;                     /* the row has Disconnect and Forget */
    bool scan_here;                     /* nothing is listed: Scan and "Type a name" stand in this row */
} settings_wifi_row_t;

/* The first row of the Wi-Fi settings. */
void settings_view_wifi(const wifi_t *w, settings_wifi_row_t *out);

/* The network at `i` is listed under the first row: it is not the one that row is about. */
[[nodiscard]] bool settings_view_wifi_listed(const wifi_t *w, size_t i);

/* What a tap on a listed network does. */
typedef enum : uint8_t { SETTINGS_WIFI_JOIN_SAVED, SETTINGS_WIFI_JOIN_OPEN, SETTINGS_WIFI_ASK } settings_wifi_tap_t;
[[nodiscard]] settings_wifi_tap_t settings_view_wifi_tap(const wifi_t *w, size_t i);

/* The message beside a typed password while `ssid` is being joined; "" while there is nothing to say. `over`: the attempt
 * is, so the keys work again. */
typedef struct {
    const char *text;
    bool        warn, over, connected;
} settings_wifi_join_t;
[[nodiscard]] settings_wifi_join_t settings_view_wifi_join(const hal_wifi_status_t *st, const char *ssid);

/* ---- the saved log and the memory card ---- */

/* "3.2 MB, 6 days"; "Nothing yet". `days` 0, when no file has a date, is left out. */
void settings_view_log_saved(char *buf, size_t cap, uint64_t bytes, uint32_t days);

/* "32 GB, 31 GB free"; "None" without a card; "--" while it has not been looked for. */
void settings_view_card(char *buf, size_t cap, bool looked, bool card, uint64_t size, uint64_t free_bytes);

/* ---- the PC and the printer ---- */

/* What the pairing screen says once its window has closed by itself. */
void settings_view_pairing_over(pairing_ended_t ended, printer_message_t *out);

/* What the printer's first row offers. */
typedef enum : uint8_t { SETTINGS_PRINTER_NOTHING, SETTINGS_PRINTER_CHOOSE, SETTINGS_PRINTER_RETRY } settings_printer_offer_t;

typedef struct {
    const char              *name;     /* the printer's, or what is going on; it lives as long as `creds` */
    const char              *note;     /* nullptr for none */
    const char              *status;   /* at the right: "Connected"; nullptr for none */
    settings_printer_offer_t offer;
} settings_printer_row_t;

/* The first row of the printer settings while a sign-in is saved. `link` is nullptr until the link has said anything. */
void settings_view_printer(const printer_creds_t *creds, const printer_link_rec_t *link, settings_printer_row_t *out);

#ifdef __cplusplus
}
#endif
#endif
