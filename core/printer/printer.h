/* A 3D printer as the Printer page shows it: the record kept in the store and the number formatting. Pure C, no
 * LVGL, no platform headers. docs/printer-design.md.
 *
 * Every value may be missing and a missing value is never 0: whole numbers use -1 (or PRINTER_NONE for a temperature,
 * which can be below zero), text is empty. A report from the printer only carries what changed, so a record is
 * updated in place by bambu_report_apply() and never replaced. */
#ifndef PRINTER_H
#define PRINTER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

constexpr int PRINTER_FILE_MAX = 40;         /* the file name shown, cut to fit, with the terminator */
constexpr int PRINTER_TRAY_TYPE_MAX = 8;     /* "PLA", "PETG-CF" and the terminator */
constexpr int PRINTER_TASK_MAX = 24;         /* Bambu Cloud's job id (a number as text) and the terminator */
constexpr int PRINTER_TRAY_NAME_MAX = 16;    /* "PLA Basic", "PETG HF" and the terminator */
constexpr int PRINTER_TRAYS_MAX = 16;        /* four AMS units of four slots; the tray of unit u, slot s is u * 4 + s */
constexpr int PRINTER_HT_MAX = 4;            /* AMS HT units, one slot each; the printer numbers them 128 to 131 */
constexpr int PRINTER_HMS_MAX = 16;          /* health messages kept; the printer rarely reports more than a few */
constexpr int PRINTER_UNITS_MAX = 8;         /* humidity and presence slots: AMS 0..3, then AMS HT 4..7 */
constexpr int16_t PRINTER_TRAY_EXTERNAL = 254;   /* tray_now while the spool on the back of the printer feeds it */
constexpr int16_t PRINTER_NONE = INT16_MIN;  /* a temperature the printer did not send */
constexpr uint32_t PRINTER_MAX_AGE_MS = 90'000;   /* stale after this, offline after three times it */

typedef enum : uint8_t {
    PRINTER_STATE_UNKNOWN = 0,   /* nothing heard yet, or a state this software does not know */
    PRINTER_IDLE,
    PRINTER_PREPARE,             /* slicing, heating, levelling: a print is about to start */
    PRINTER_RUNNING,
    PRINTER_PAUSED,
    PRINTER_FINISHED,
    PRINTER_FAILED
} printer_state_t;

typedef struct {
    bool     present;                          /* a spool is loaded */
    bool     has_color;
    uint32_t rgb;                              /* 0xRRGGBB, valid when has_color */
    int8_t   remain;                           /* percent left, -1 = unknown */
    char     type[PRINTER_TRAY_TYPE_MAX];      /* "PLA"; empty when unknown */
    char     name[PRINTER_TRAY_NAME_MAX];      /* "PLA Basic"; empty when unknown */
    bool     bambu;                            /* a Bambu Lab spool: its RFID tag was read */
} printer_tray_t;

/* One health message (HMS) as the printer reports it: `attr` and `code` are its two 32-bit numbers. The part of the
 * printer is the top byte of `attr`; the severity (1 fatal .. 4 info) is the upper half of `code`. See hms.h. */
typedef struct {
    uint32_t attr, code;
} printer_hms_t;

/* STORE_PRINTER. Temperatures are whole degrees C. */
typedef struct {
    printer_state_t state;
    int8_t          percent;                   /* 0..100, -1 = unknown */
    int32_t         remaining_min;             /* minutes to go, -1 = unknown */
    int16_t         layer, total_layers;       /* -1 = unknown */
    int16_t         nozzle, nozzle_target;
    int16_t         bed, bed_target;
    int16_t         chamber;                   /* PRINTER_NONE on a printer without a chamber sensor */
    int8_t          door;                      /* -1 unknown, 0 closed, 1 open */
    uint32_t        error;                     /* the printer's print_error code, 0 = none */
    uint8_t         hms_count;                 /* how many health messages are active (at most PRINTER_HMS_MAX) */
    printer_hms_t   hms[PRINTER_HMS_MAX];      /* the first hms_count of them */
    char            file[PRINTER_FILE_MAX];    /* what is printing or was printed last; empty when unknown */
    char            task_id[PRINTER_TASK_MAX]; /* the cloud job being printed; empty for a print started from the SD card */
    int16_t         plate;                     /* the plate of the job (1 and up); 0 = not known yet */
    int16_t         stage;                     /* stg_cur: what the printer is doing in a print, -1 unknown */
    int8_t          speed;                     /* spd_lvl: 1 silent, 2 standard, 3 sport, 4 ludicrous; -1 unknown */
    int8_t          fan;                       /* part cooling fan, percent; -1 unknown */
    int16_t         nozzle_mm100;              /* nozzle diameter in hundredths of a millimetre (40 = 0.4); -1 unknown */
    int16_t         tray_now;                  /* the tray feeding the printer: unit * 4 + slot, 128 + n for an AMS HT,
                                                * PRINTER_TRAY_EXTERNAL for the back spool; -1 unknown or none. Taken from
                                                * the extruder's `snow` when the printer sends it (it follows the feeder
                                                * on multi-colour prints), else from `tray_now`. */
    bool            snow_seen;                 /* the printer reports the feeding tray as `snow`; `tray_now` is then ignored */
    bool            fan_gear_seen;             /* the printer sends `fan_gear`; the older 0..15 fan field is then ignored */
    uint8_t         units;                     /* bit u set when unit u was reported (0..3 AMS, 4..7 AMS HT) */
    int8_t          humidity[PRINTER_UNITS_MAX];   /* percent per unit; -1 unknown */
    printer_tray_t  tray[PRINTER_TRAYS_MAX];
    printer_tray_t  ht[PRINTER_HT_MAX];
    printer_tray_t  ext;                       /* the spool on the back of the printer */
} printer_rec_t;

/* Everything missing: the state of a printer that has not been heard from. */
void printer_rec_init(printer_rec_t *r);

/* A print is under way or about to be: prepare, running or paused. */
[[nodiscard]] bool printer_active(const printer_rec_t *r);

/* Something wants the owner's eye: the print failed, or there is a warning (hms.h: a print error, or a health message
 * that is fatal, serious or of a severity this software does not know). A notice or an info message does not count. */
[[nodiscard]] bool printer_attention(const printer_rec_t *r);

/* How many trays hold a spool: AMS, AMS HT and the back spool. */
[[nodiscard]] int printer_tray_count(const printer_rec_t *r);

/* Time left as it reads at a glance: "45m", "1h 05m", "12h 30m", "<1m" for under a minute. "--" when unknown (negative). */
size_t printer_fmt_remaining(char *buf, size_t cap, int32_t minutes);

#ifdef __cplusplus
}
#endif
#endif
