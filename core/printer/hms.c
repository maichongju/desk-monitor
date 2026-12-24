#include "printer/hms.h"

#include "printer/hms_table.h"

#include <stdio.h>
#include <string.h>

/* Our own words for the codes people meet most. Each is a few words that fit the chip on the Printer page. A code that
 * is not here still shows its part and severity, and the QR code leads to Bambu's page for it. The numbers are those of
 * Bambu's public list of codes (e.bambulab.com/query.php), where the AMS codes repeat for every unit and slot: the unit
 * is the second byte of `attr` and the slot the low two bits of its third byte, so both are ignored when looking up. */
typedef struct {
    uint32_t    attr, code;
    const char *text;
} hms_text_t;

static const hms_text_t HMS_TEXTS[] = {
    /* motion and heaters (module 03) */
    {0x03000200, 0x00010002, "Nozzle heater fault"},
    {0x03000100, 0x00010002, "Heatbed fault"},
    {0x03000100, 0x00010006, "Heatbed fault"},
    {0x03000100, 0x00010008, "Heatbed fault"},
    {0x03001A00, 0x00020001, "Nozzle covered"},
    {0x03001A00, 0x00020002, "Nozzle clogged"},
    {0x03000300, 0x00020002, "Hotend fan slow"},
    {0x03001700, 0x00020002, "Hotend fan slow"},
    {0x03000D00, 0x00010007, "Build plate not seated"},
    {0x03000D00, 0x00010008, "Build plate not seated"},
    {0x03000D00, 0x0001000A, "Build plate not seated"},
    {0x03000D00, 0x00020004, "Build plate not seated"},
    {0x03000D00, 0x00020008, "Build plate not seated"},
    {0x03000D00, 0x0002000A, "Build plate not seated"},
    {0x03001200, 0x00020001, "Toolhead cover off"},
    {0x03009400, 0x00020003, "Chamber not heating"},
    {0x03009300, 0x00010001, "Chamber sensor fault"},
    {0x03009300, 0x00010002, "Chamber sensor fault"},
    {0x03009300, 0x00010003, "Chamber sensor fault"},
    {0x03009300, 0x00010007, "Chamber sensor fault"},
    {0x03009600, 0x00010003, "Door sensor fault"},
    {0x03002000, 0x00010004, "Y belt may be loose"},
    /* main board (module 05) */
    {0x05000400, 0x00030008, "Door is open"},
    {0x05000400, 0x00020007, "Bed too hot, may clog"},
    {0x05000300, 0x00010009, "Restarted after a hang"},
    {0x05000300, 0x00010004, "Filament buffer fault"},
    /* camera (module 0C) */
    {0x0C000300, 0x00030008, "Possible spaghetti"},
    {0x0C000100, 0x00020008, "Camera image failed"},
    {0x0C000300, 0x00020019, "Vision plate misplaced"},
    /* AMS (module 07), unit and slot ignored */
    {0x07002000, 0x00020001, "Filament ran out"},
    {0x07002000, 0x00030001, "Filament ran out"},
    {0x07002000, 0x00030002, "Switched to next spool"},
    {0x07002000, 0x00020005, "Ran out, purge failed"},
    {0x07002000, 0x00020004, "Filament broke in head"},
    {0x07001000, 0x00020002, "Spool motor overloaded"},
    {0x07002000, 0x00020020, "Assist motor stalled"},
    {0x07002000, 0x00020021, "Assist motor stalled"},
    {0x07002000, 0x00020022, "Assist motor stalled"},
    {0x07002000, 0x00020025, "Feed resistance high"},
    {0x07002000, 0x00020012, "Feeder motor stalled"},
    {0x07002000, 0x00020016, "Assist motor slipped"},
    {0x07002000, 0x00020024, "Spool will not turn"},
    {0x07004400, 0x00020001, "Cutter sensor fault"},
    {0x07004000, 0x00020004, "Buffer signal abnormal"},
    {0x07009000, 0x00020003, "AMS heater fan off"},
    {0x07009000, 0x00010001, "AMS heater fan stuck"},
    {0x07009800, 0x00020001, "AMS power too low"},
    {0x07009800, 0x00020002, "AMS power too high"},
};

typedef struct {
    uint32_t    error;
    hms_sev_t   sev;
    const char *text;
} error_text_t;

static const error_text_t ERROR_TEXTS[] = {
    {0x05004003, HMS_FATAL, "File could not be read"},
    {0x05004002, HMS_FATAL, "Bad file name"},
    {0x0500400E, HMS_COMMON, "Job was cancelled"},
    {0x0300400C, HMS_COMMON, "Job was cancelled"},
    {0x03004000, HMS_FATAL, "Z homing failed"},
    {0x03004002, HMS_FATAL, "Bed leveling failed"},
    {0x0500403F, HMS_FATAL, "Job download failed"},
    {0x05004006, HMS_FATAL, "Storage is full"},
    {0x0501401E, HMS_FATAL, "Bad cloud reply"},
    {0x05014021, HMS_FATAL, "Cloud access failed"},
    {0x0500401D, HMS_FATAL, "Cloud access failed"},
    {0x05014034, HMS_FATAL, "Print progress stalled"},
    {0x05004040, HMS_FATAL, "Power limit reached"},
    {0x07FF8001, HMS_FATAL, "Filament cut failed"},
    {0x07FF8003, HMS_FATAL, "Pull filament off holder"},
    {0x0300800B, HMS_FATAL, "Cutter is stuck"},
    {0x03008018, HMS_FATAL, "Chamber temp fault"},
};

/* AMS (07) and AMS HT (18) codes repeat per unit and slot: drop the unit byte and the slot bits. */
static uint32_t normal_attr(uint32_t attr)
{
    uint32_t module = attr >> 24;
    return module == 0x07 || module == 0x18 ? attr & 0xFF00FCFFu : attr;
}

static const char *find_hms(uint32_t attr, uint32_t code)
{
    size_t lo = 0, hi = HMS_ROW_COUNT;
    attr = normal_attr(attr);
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        const hms_row_t *r = &HMS_ROWS[mid];
        if (r->attr == attr && r->code == code) {
            return r->text;
        }
        if (r->attr < attr || (r->attr == attr && r->code < code)) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return nullptr;
}

static const char *find_error(uint32_t error)
{
    size_t lo = 0, hi = ERR_ROW_COUNT;
    uint32_t key = (error >> 24) == 0x07 || (error >> 24) == 0x18 ? error & 0xFF00FFFFu : error;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (ERR_ROWS[mid].error == key) {
            return ERR_ROWS[mid].text;
        }
        if (ERR_ROWS[mid].error < key) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return nullptr;
}

hms_sev_t hms_severity(uint32_t code)
{
    uint32_t s = (code >> 16) & 0xFFFF;
    return s >= HMS_FATAL && s <= HMS_INFO ? (hms_sev_t)s : HMS_SEV_UNKNOWN;
}

const char *hms_sev_name(hms_sev_t sev)
{
    switch (sev) {
    case HMS_FATAL:
        return "Fatal";
    case HMS_SERIOUS:
        return "Serious";
    case HMS_COMMON:
        return "Notice";
    case HMS_INFO:
        return "Info";
    default:
        return "Warning";
    }
}

/* The part of the printer from the top byte of a code, and for the AMS the unit letter from the next byte. */
static void part_name(uint32_t top, uint32_t unit, char *out)
{
    char letter = unit < 8 ? (char)('A' + unit) : '\0';
    switch (top) {
    case 0x05:
        snprintf(out, HMS_PART_MAX, "Main board");
        break;
    case 0x07:
        if (letter != '\0') {
            snprintf(out, HMS_PART_MAX, "AMS %c", letter);
        } else {
            snprintf(out, HMS_PART_MAX, "AMS");
        }
        break;
    case 0x18:
        if (letter != '\0') {
            snprintf(out, HMS_PART_MAX, "AMS-HT %c", letter);
        } else {
            snprintf(out, HMS_PART_MAX, "AMS-HT");
        }
        break;
    case 0x0C:
        snprintf(out, HMS_PART_MAX, "Camera");
        break;
    case 0x08:
        snprintf(out, HMS_PART_MAX, "Toolhead");
        break;
    default:
        snprintf(out, HMS_PART_MAX, "Printer");
        break;
    }
}

/* Module 03 drives the motors and the heaters; the second half of a health message says which part it is about. */
static const char *heater_part(uint32_t attr)
{
    switch ((attr >> 8) & 0xFF) {
    case 0x02:   /* nozzle heater */
    case 0x03:   /* hotend fan */
    case 0x12:   /* front cover */
    case 0x17:   /* hotend fan */
    case 0x1A:   /* nozzle */
        return "Toolhead";
    case 0x01:
        return "Heatbed";
    default:
        return nullptr;
    }
}

printer_alert_t hms_describe(uint32_t attr, uint32_t code)
{
    printer_alert_t a = {};
    a.sev = hms_severity(code);
    a.attr = attr;
    a.num = code;
    part_name(attr >> 24, (attr >> 16) & 0xFF, a.part);
    const char *heater = attr >> 24 == 0x03 ? heater_part(attr) : nullptr;
    if (heater != nullptr) {
        snprintf(a.part, sizeof a.part, "%s", heater);
    }
    snprintf(a.code, sizeof a.code, "%04X-%04X-%04X-%04X", (unsigned)(attr >> 16), (unsigned)(attr & 0xFFFF),
             (unsigned)(code >> 16), (unsigned)(code & 0xFFFF));
    uint32_t want = normal_attr(attr);
    for (size_t i = 0; i < sizeof HMS_TEXTS / sizeof HMS_TEXTS[0]; i++) {
        if (HMS_TEXTS[i].code == code && normal_attr(HMS_TEXTS[i].attr) == want) {
            a.text = HMS_TEXTS[i].text;
            break;
        }
    }
    a.detail = find_hms(attr, code);
    return a;
}

printer_alert_t print_error_describe(uint32_t error)
{
    printer_alert_t a = {};
    a.is_error = true;
    a.sev = HMS_FATAL;
    a.num = error;
    part_name(error >> 24, (error >> 16) & 0xFF, a.part);
    snprintf(a.code, sizeof a.code, "%04X-%04X", (unsigned)(error >> 16), (unsigned)(error & 0xFFFF));
    for (size_t i = 0; i < sizeof ERROR_TEXTS / sizeof ERROR_TEXTS[0]; i++) {
        if (ERROR_TEXTS[i].error == error) {
            a.text = ERROR_TEXTS[i].text;
            a.sev = ERROR_TEXTS[i].sev;
            break;
        }
    }
    a.detail = find_error(error);
    return a;
}

size_t hms_detail(const printer_alert_t *a, char *buf, size_t cap)
{
    if (cap == 0) {
        return 0;
    }
    size_t n = 0;
    uint32_t top = a->is_error ? a->num : a->attr;
    char unit = (char)('A' + ((top >> 16) & 7));
    int slot = a->is_error ? 0 : (int)((a->attr >> 8) & 3) + 1;
    for (const char *p = a->detail; p != nullptr && *p != '\0' && n + 1 < cap; p++) {
        if (p[0] == '{' && (p[1] == 'U' || p[1] == 'S') && p[2] == '}') {
            char c = p[1] == 'U' ? unit : (slot != 0 ? (char)('0' + slot) : '?');
            buf[n++] = c;
            p += 2;
        } else {
            buf[n++] = *p;
        }
    }
    buf[n] = '\0';
    return n;
}

size_t hms_title(const printer_alert_t *a, char *buf, size_t cap)
{
    if (cap == 0) {
        return 0;
    }
    int n;
    if (a->text != nullptr) {
        n = snprintf(buf, cap, "%s", a->text);
    } else if (a->is_error) {
        n = snprintf(buf, cap, "Print error");
    } else {
        n = snprintf(buf, cap, "%s %s", a->part, a->sev == HMS_COMMON ? "notice" : a->sev == HMS_INFO ? "info" : "warning");
    }
    return n < 0 ? 0 : (size_t)n < cap ? (size_t)n : cap - 1;
}

size_t hms_where(const printer_alert_t *a, char *buf, size_t cap)
{
    if (cap == 0) {
        return 0;
    }
    char sev[16];
    snprintf(sev, sizeof sev, "%s", a->is_error ? "Print error" : hms_sev_name(a->sev));
    sev[0] = (char)(sev[0] + ('a' - 'A'));   /* they all start with a capital */
    int n = snprintf(buf, cap, "%s, %s", a->part, sev);
    return n < 0 ? 0 : (size_t)n < cap ? (size_t)n : cap - 1;
}

size_t hms_url(const printer_alert_t *a, char *buf, size_t cap)
{
    if (cap == 0) {
        return 0;
    }
    int n = a->is_error ? snprintf(buf, cap, "https://e.bambulab.com/?e=%08X", (unsigned)a->num)
                        : snprintf(buf, cap, "https://e.bambulab.com/?e=%08X%08X", (unsigned)a->attr, (unsigned)a->num);
    return n < 0 ? 0 : (size_t)n < cap ? (size_t)n : cap - 1;
}

/* Worst first. An unknown severity is as loud as a serious one but comes after it; at equal rank the print error goes
 * before a health message. */
static int rank(const printer_alert_t *a)
{
    int s = a->sev == HMS_SEV_UNKNOWN ? 2 : (int)a->sev;
    return s * 4 + (a->sev == HMS_SEV_UNKNOWN ? 2 : 0) + (a->is_error ? 0 : 1);
}

/* Bambu publishes some codes with no description, and its own screens and app show nothing for them. Neither do we,
 * unless the code says it is fatal. The print error is always shown: the print stopped. Info is never shown. */
static bool shown(const printer_alert_t *a)
{
    if (a->sev == HMS_INFO) {
        return false;
    }
    return a->is_error || a->sev == HMS_FATAL || a->text != nullptr || a->detail != nullptr;
}

size_t printer_alerts(const printer_rec_t *r, printer_alert_t *out, size_t cap)
{
    size_t n = 0;
    if (r->error != 0 && n < cap) {
        printer_alert_t e = print_error_describe(r->error);
        if (shown(&e)) {
            out[n++] = e;
        }
    }
    for (int i = 0; i < r->hms_count && i < PRINTER_HMS_MAX && n < cap; i++) {
        printer_alert_t a = hms_describe(r->hms[i].attr, r->hms[i].code);
        if (shown(&a)) {
            out[n++] = a;
        }
    }
    for (size_t i = 1; i < n; i++) {   /* insertion sort: stable, and n is small */
        printer_alert_t v = out[i];
        size_t j = i;
        while (j > 0 && rank(&out[j - 1]) > rank(&v)) {
            out[j] = out[j - 1];
            j--;
        }
        out[j] = v;
    }
    return n;
}

bool printer_alerts_worst(const printer_rec_t *r, printer_alert_t *out)
{
    printer_alert_t all[PRINTER_HMS_MAX + 1];
    if (printer_alerts(r, all, PRINTER_HMS_MAX + 1) == 0) {
        return false;
    }
    *out = all[0];
    return true;
}

int printer_warning_count(const printer_rec_t *r)
{
    int n = 0;
    printer_alert_t all[PRINTER_HMS_MAX + 1];
    size_t count = printer_alerts(r, all, PRINTER_HMS_MAX + 1);
    for (size_t i = 0; i < count; i++) {
        hms_sev_t s = all[i].sev;
        n += s == HMS_FATAL || s == HMS_SERIOUS || s == HMS_SEV_UNKNOWN ? 1 : 0;
    }
    return n;
}
