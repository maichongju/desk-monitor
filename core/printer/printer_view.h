/* What the Printer page shows of a printer_rec_t: which screen, the words of the progress block, which filament unit, how a
 * value reads (docs/v2-guide.md, section 7). Pure C, no LVGL, no platform headers. */
#ifndef PRINTER_VIEW_H
#define PRINTER_VIEW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "base/rec.h"
#include "printer/hms.h"
#include "printer/printer.h"
#include "printer/printer_link.h"
#include "printer/printer_setup.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr uint32_t PRINTER_VIEW_WAIT_MS = 20'000;    /* grey shapes this long, then the page says that nothing came */
constexpr uint32_t PRINTER_VIEW_SAVED_MS = 10'000;   /* a new sign-in: the link answers within this */
constexpr int PRINTER_LOW_PERCENT = 10;              /* a spool with this much left, or less, is low */

/* ---- which screen ---- */

typedef enum : uint8_t {
    PRINTER_VIEW_LOADING,     /* waiting for the first report */
    PRINTER_VIEW_LIVE,
    PRINTER_VIEW_OFFLINE,     /* nothing heard for a while: the last report, dimmed */
    PRINTER_VIEW_NO_REPORT,   /* set up, but no report ever came */
    PRINTER_VIEW_NO_WIFI,     /* the same, because there is no Wi-Fi */
    PRINTER_VIEW_NOT_SET_UP,
    PRINTER_VIEW_FINDING,
    PRINTER_VIEW_CHOOSE,      /* several printers on the account */
    PRINTER_VIEW_NONE,        /* no printer on the account */
    PRINTER_VIEW_NO_ANSWER,   /* Bambu cannot be reached */
    PRINTER_VIEW_SIGN_IN,     /* the sign-in has run out */
} printer_view_state_t;

typedef struct {
    bool                 have_link;   /* the link has said something */
    printer_link_state_t link;
    bool                 heard;       /* there is a report */
    rec_freshness_t      freshness;   /* of that report */
    bool                 wifi_lost;
    uint32_t             waited_ms;   /* for a report: since printer_view_waits() became true */
    bool                 just_saved;  /* a new sign-in was saved and the link has not said anything since */
} printer_view_input_t;

[[nodiscard]] printer_view_state_t printer_view_state(const printer_view_input_t *in);

/* A report can come: the printer is known, or the link has said nothing yet. */
[[nodiscard]] bool printer_view_waits(const printer_view_input_t *in);

/* The blocks of a print are on screen: live or dimmed. */
[[nodiscard]] static inline bool printer_view_has_report(printer_view_state_t s)
{
    return s == PRINTER_VIEW_LIVE || s == PRINTER_VIEW_OFFLINE;
}

/* The full-width message of a state without blocks; `button` is nullptr when there is nothing to tap. False for a state
 * that has no message. */
typedef struct {
    const char *sentence, *hint, *button;
} printer_message_t;

[[nodiscard]] bool printer_view_message(printer_view_state_t s, printer_message_t *out);

/* The same for a setup window that has closed while the owner looked at it. */
void printer_setup_message(printer_setup_ended_t ended, printer_message_t *out);

/* "Valid for 9:41". */
void printer_valid_note(char *buf, size_t cap, uint32_t seconds);

/* "Last heard 2 h ago", or "No Wi-Fi, 35 min". */
void printer_heard_note(char *buf, size_t cap, uint32_t age_ms, bool wifi_lost);

/* ---- the progress block ---- */

typedef enum : uint8_t {
    PRINTER_LOOK_NORMAL,
    PRINTER_LOOK_DONE,      /* lit, with a tick in the ring */
    PRINTER_LOOK_PAUSED,    /* a warning, the word in orange */
    PRINTER_LOOK_FAILED,    /* the same, the word in red */
} printer_look_t;

typedef struct {
    printer_look_t look;
    bool           ring;
    int8_t         percent;       /* -1 unknown */
    char           over[32];      /* "Time left" */
    char           word[16];      /* "1h 23m", "Paused" */
    char           under[48];     /* "Done at 19:11", "Changing filament" */
} printer_progress_t;

/* `done` is when the print is ready ("Done at 19:11", from home_done_line()), empty when that is not known. */
void printer_progress(const printer_rec_t *r, printer_view_state_t s, const char *done, printer_progress_t *out);

/* What the printer does while it lays no plastic ("Heating the bed"), from its stage number; "" for none or unknown. */
[[nodiscard]] const char *printer_stage_words(int stage);

/* Under the picture: "Layer 112 of 300", "New print", "Last print". */
void printer_layer_line(char *buf, size_t cap, const printer_rec_t *r);

/* The picture is of what is being made or was just finished; otherwise it is dimmed. */
[[nodiscard]] bool printer_picture_dim(const printer_rec_t *r, printer_view_state_t s);

/* ---- temperatures ---- */

/* `degrees` in the owner's unit: "to 220°", "off" for 0, "" when unknown (PRINTER_NONE). */
void printer_target_words(char *buf, size_t cap, int degrees);

typedef enum : uint8_t { PRINTER_HEAT_COLD, PRINTER_HEAT_HEATING, PRINTER_HEAT_HOT, PRINTER_HEAT_COOLING } printer_heat_t;

/* Up to here a part is cold (degrees C): safe to touch, and one that is off has finished cooling. */
constexpr int PRINTER_NOZZLE_COLD = 50;
constexpr int PRINTER_BED_COLD = 35;

/* Whether a part is on its way up or down, or hot at its target, in degrees C. `before` is what it was last time: near the target it needs a
 * few degrees to change, so that it does not go back and forth. Cold when a temperature is not known. */
[[nodiscard]] printer_heat_t printer_heat(int now, int target, int cold, printer_heat_t before);

/* ---- filament ---- */

typedef enum : uint8_t { PRINTER_UNIT_AMS, PRINTER_UNIT_HT, PRINTER_UNIT_BACK } printer_unit_kind_t;

/* An AMS (four slots), an AMS HT (one) or the spool on the back of the printer. */
typedef struct {
    printer_unit_kind_t   kind;
    uint8_t               index;      /* among those of its kind, as the printer numbers them */
    uint8_t               slots;
    int8_t                humidity;   /* percent, -1 unknown */
    const printer_tray_t *tray;       /* the first slot, in the record */
} printer_unit_t;

constexpr int PRINTER_UNIT_LIST_MAX = PRINTER_TRAYS_MAX / 4 + PRINTER_HT_MAX + 1;

/* The units the printer has: the AMS, the AMS HT, the back spool. Returns how many. */
int printer_units(const printer_rec_t *r, printer_unit_t out[PRINTER_UNIT_LIST_MAX]);

/* The unit that feeds the print under way, and its slot; -1 when nothing does or it is not known. */
int printer_unit_feeding(const printer_rec_t *r, const printer_unit_t *units, int n, int *slot);

/* The unit to show: the one that feeds. While a print has none for a moment (changing filament) the one shown before,
 * `previous`, stays; else the first. -1 without any unit. */
[[nodiscard]] int printer_unit_shown(const printer_rec_t *r, const printer_unit_t *units, int n, int previous);

/* "AMS 2 of 3" over the slots when the printer has several; "" for a single AMS and for the back spool. */
void printer_unit_name(char *buf, size_t cap, const printer_unit_t *units, int n, int shown);

/* All units at once, in place of the picture, when nothing prints and there is more than one AMS. The AMS HT share one
 * tile, so there are at most six. */
constexpr int PRINTER_TILES_MAX = PRINTER_TRAYS_MAX / 4 + 2;

typedef struct {
    char                  name[12];     /* "AMS A", "AMS HT", "Back spool" */
    int8_t                humidity;     /* -1 for none or unknown */
    uint8_t               slots;
    const printer_tray_t *tray[4];
} printer_tile_t;

/* 0 when the page keeps its usual blocks. */
int printer_overview(const printer_rec_t *r, printer_view_state_t s, printer_tile_t out[PRINTER_TILES_MAX]);

/* One slot: what is in it and how much. */
typedef struct {
    char name[PRINTER_TRAY_NAME_MAX + 5];   /* "PLA", "PLA, low", "Empty", "--" */
    char amount[12];                        /* "85%", "--", "Back spool" */
    bool low;
} printer_slot_t;

typedef enum : uint8_t {
    PRINTER_SLOT_SHORT,    /* one of four in a tile: "None" for an empty one, never "low" */
    PRINTER_SLOT_USUAL,    /* one of four in the filament block */
    PRINTER_SLOT_ALONE,    /* the only one: the whole name, "PETG HF" */
} printer_slot_room_t;

/* `back`: the spool on the back, which the printer cannot measure. */
void printer_slot_words(const printer_tray_t *t, printer_slot_room_t room, bool back, printer_slot_t *out);

/* ---- warnings ---- */

/* What the title bar says of the alerts: the name of the only warning, or "3 warnings"; without a warning the name or the
 * number of notices, and `notice` is set. Empty when there is nothing. */
typedef struct {
    char text[40];
    bool notice;
} printer_alert_note_t;

void printer_alert_note(const printer_alert_t *alerts, size_t n, printer_alert_note_t *out);

/* Where in `alerts` the same message is, or -1 when the printer no longer reports it. */
[[nodiscard]] int printer_alert_find(const printer_alert_t *alerts, size_t n, const printer_alert_t *wanted);

#ifdef __cplusplus
}
#endif
#endif
