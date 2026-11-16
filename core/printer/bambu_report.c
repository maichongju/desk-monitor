#include "printer/bambu_report.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/json.h"

/* The door bit of the `stat` flags of the P2S and the H2 series. */
constexpr uint64_t STAT_DOOR_OPEN = 0x00800000;

/* A number the printer sent either as a JSON number or as a string. */
[[nodiscard]] static bool num_any(json_t v, double *out)
{
    if (json_num(v, out)) {
        return true;
    }
    char s[32];
    if (!json_str(v, s, sizeof s) || s[0] == '\0') {
        return false;
    }
    char *end = nullptr;
    double d = strtod(s, &end);
    if (end == s || *end != '\0' || !isfinite(d)) {
        return false;
    }
    *out = d;
    return true;
}

static int clamp_int(double d, int lo, int hi)
{
    if (d < lo) {
        return lo;
    }
    if (d > hi) {
        return hi;
    }
    return (int)lround(d);
}

/* Whole degrees into `out`, when the field is there. */
static void read_temp(json_t obj, const char *key, int16_t *out)
{
    double d;
    if (num_any(json_get(obj, key), &d)) {
        *out = (int16_t)clamp_int(d, -100, 1000);
    }
}

static void read_int(json_t obj, const char *key, int lo, int hi, int32_t *out)
{
    double d;
    if (num_any(json_get(obj, key), &d)) {
        *out = clamp_int(d, lo, hi);
    }
}

static printer_state_t state_of(const char *s)
{
    if (strcmp(s, "IDLE") == 0) {
        return PRINTER_IDLE;
    }
    if (strcmp(s, "PREPARE") == 0 || strcmp(s, "SLICING") == 0 || strcmp(s, "INIT") == 0) {
        return PRINTER_PREPARE;
    }
    if (strcmp(s, "RUNNING") == 0) {
        return PRINTER_RUNNING;
    }
    if (strcmp(s, "PAUSE") == 0) {
        return PRINTER_PAUSED;
    }
    if (strcmp(s, "FINISH") == 0) {
        return PRINTER_FINISHED;
    }
    if (strcmp(s, "FAILED") == 0) {
        return PRINTER_FAILED;
    }
    return PRINTER_STATE_UNKNOWN;
}

/* A hex string such as "00800000" or "C00000F0"; false when it is not one. */
static bool hex64(json_t v, uint64_t *out)
{
    char s[24];
    if (!json_str(v, s, sizeof s) || s[0] == '\0') {
        return false;
    }
    char *end = nullptr;
    unsigned long long x = strtoull(s, &end, 16);
    if (end == s || *end != '\0') {
        return false;
    }
    *out = x;
    return true;
}

/* The chamber: `chamber_temper`, or on the H2 series `ctc.info.temp` (also under `device`), which can carry flags above
 * the low 16 bits. A printer with no chamber sensor sends none of them and the record keeps PRINTER_NONE. */
static void read_chamber(json_t print, printer_rec_t *rec)
{
    double d;
    if (num_any(json_get(print, "chamber_temper"), &d)) {
        rec->chamber = (int16_t)clamp_int(d, -100, 1000);
        return;
    }
    json_t t = json_get(json_get(json_get(print, "ctc"), "info"), "temp");
    if (!json_present(t)) {
        t = json_get(json_get(json_get(json_get(print, "device"), "ctc"), "info"), "temp");
    }
    if (num_any(t, &d)) {
        rec->chamber = (int16_t)clamp_int((double)((int64_t)d & 0xFFFF), -100, 1000);
    }
}

/* "RRGGBBAA" (or "RRGGBB") into 0xRRGGBB; false for an empty or short string. */
static bool color_of(json_t v, uint32_t *rgb, bool *transparent)
{
    char s[16];
    if (!json_str(v, s, sizeof s) || strlen(s) < 6) {
        return false;
    }
    char head[7] = {s[0], s[1], s[2], s[3], s[4], s[5], 0};
    char *end = nullptr;
    unsigned long x = strtoul(head, &end, 16);
    if (*end != '\0') {
        return false;
    }
    *rgb = (uint32_t)x;
    *transparent = strlen(s) >= 8 && strcmp(s + 6, "00") == 0;   /* an empty slot reports 00000000 */
    return true;
}

static void read_tray(json_t t, printer_tray_t *tray)
{
    char type[PRINTER_TRAY_TYPE_MAX];
    json_t jt = json_get(t, "tray_type");
    if (json_str(jt, type, sizeof type)) {
        memcpy(tray->type, type, sizeof type);
    }
    char name[PRINTER_TRAY_NAME_MAX];
    if (json_str(json_get(t, "tray_sub_brands"), name, sizeof name)) {
        memcpy(tray->name, name, sizeof name);
    }
    char uuid[40];
    if (json_str(json_get(t, "tray_uuid"), uuid, sizeof uuid)) {
        tray->bambu = false;   /* a spool without a Bambu tag reports all zeros */
        for (const char *c = uuid; *c != '\0'; c++) {
            tray->bambu = tray->bambu || *c != '0';
        }
    }
    uint32_t rgb;
    bool clear;
    if (color_of(json_get(t, "tray_color"), &rgb, &clear)) {
        tray->has_color = !clear;
        tray->rgb = clear ? 0 : rgb;
    }
    double d;
    if (num_any(json_get(t, "remain"), &d)) {
        tray->remain = d < 0 ? (int8_t)-1 : (int8_t)clamp_int(d, 0, 100);
    }
    tray->present = tray->type[0] != '\0' || tray->has_color;
}

/* "128" to "131" are the AMS HT units; "0" to "3" the AMS units. Returns the unit's place in rec->humidity, or -1. */
static int unit_index(double id)
{
    if (id >= 0 && id < PRINTER_TRAYS_MAX / 4) {
        return (int)id;
    }
    if (id >= 128 && id < 128 + PRINTER_HT_MAX) {
        return PRINTER_TRAYS_MAX / 4 + (int)id - 128;
    }
    return -1;
}

/* The tray feeding the printer, from device.extruder.info[].snow: the unit id in the high byte, the slot in the low
 * bits; 254 is the back spool and 255 none. A dual-nozzle printer says which extruder is active in `state`. */
static void read_snow(json_t print, printer_rec_t *rec)
{
    json_t ext = json_get(json_get(print, "device"), "extruder");
    json_t info = json_get(ext, "info");
    size_t n = json_len(info);
    double st = 0;
    int active = 0;
    if (n >= 2 && num_any(json_get(ext, "state"), &st)) {
        active = ((int)st >> 4) & 0x0F;
        active = active > 1 ? 0 : active;
    }
    for (size_t i = 0; i < n; i++) {
        json_t e = json_at(info, i);
        double id, snow;
        if (!num_any(json_get(e, "id"), &id) || (int)id != active || !num_any(json_get(e, "snow"), &snow) || snow < 0) {
            continue;
        }
        int unit = (int)snow >> 8;
        int slot = (int)snow & 0x03;
        rec->snow_seen = true;
        if (unit == 254 || unit == 255) {
            rec->tray_now = unit == 254 ? PRINTER_TRAY_EXTERNAL : (int16_t)-1;
        } else if (unit >= 128 && unit < 128 + PRINTER_HT_MAX) {
            rec->tray_now = (int16_t)unit;
        } else if (unit >= 0 && unit < PRINTER_TRAYS_MAX / 4) {
            rec->tray_now = (int16_t)(unit * 4 + slot);
        }
    }
}

static void read_ams(json_t print, printer_rec_t *rec)
{
    json_t ams = json_get(print, "ams");
    double now;
    if (!rec->snow_seen && num_any(json_get(ams, "tray_now"), &now)) {
        rec->tray_now = now < 0 || now > 255 ? (int16_t)-1 : (int16_t)now;
    }
    json_t units = json_get(ams, "ams");
    size_t nu = json_len(units);
    for (size_t u = 0; u < nu; u++) {
        json_t unit = json_at(units, u);
        double id;
        int ui;
        if (!num_any(json_get(unit, "id"), &id) || (ui = unit_index(id)) < 0) {
            continue;   /* a unit past the fourth AMS or the fourth AMS HT */
        }
        rec->units |= (uint8_t)(1u << ui);
        double h;
        if (num_any(json_get(unit, "humidity_raw"), &h) && h > 0) {   /* 0 means not measured */
            rec->humidity[ui] = (int8_t)clamp_int(h, 0, 100);
        }
        json_t trays = json_get(unit, "tray");
        size_t nt = json_len(trays);
        for (size_t k = 0; k < nt; k++) {
            json_t t = json_at(trays, k);
            double slot;
            if (!num_any(json_get(t, "id"), &slot) || slot < 0 || slot >= 4) {
                continue;
            }
            if (id >= 128) {
                if (slot == 0) {
                    read_tray(t, &rec->ht[(int)id - 128]);
                }
            } else {
                read_tray(t, &rec->tray[(int)id * 4 + (int)slot]);
            }
        }
    }
    json_t vt = json_get(print, "vt_tray");
    if (json_present(vt) && vt.p[0] == '{') {
        read_tray(vt, &rec->ext);
        rec->ext.remain = -1;   /* the printer has no sensor for what is left on it */
    }
}

bambu_report_result_t bambu_report_apply(printer_rec_t *rec, const char *text, size_t len)
{
    json_t root = json_parse(text, len);
    if (!json_present(root) || root.p[0] != '{') {
        return BAMBU_REPORT_MALFORMED;
    }
    json_t print = json_get(root, "print");
    if (!json_present(print) || print.p[0] != '{') {
        return BAMBU_REPORT_NOT_PRINT;
    }

    char s[PRINTER_FILE_MAX];
    if (json_str(json_get(print, "gcode_state"), s, sizeof s)) {
        rec->state = state_of(s);
    }

    int32_t v;
    v = rec->percent;
    read_int(print, "mc_percent", 0, 100, &v);
    rec->percent = (int8_t)v;
    read_int(print, "mc_remaining_time", 0, 100'000, &rec->remaining_min);
    v = rec->layer;
    read_int(print, "layer_num", 0, 30'000, &v);
    rec->layer = (int16_t)v;
    v = rec->total_layers;
    read_int(print, "total_layer_num", 0, 30'000, &v);
    rec->total_layers = (int16_t)v;

    read_temp(print, "nozzle_temper", &rec->nozzle);
    read_temp(print, "nozzle_target_temper", &rec->nozzle_target);
    read_temp(print, "bed_temper", &rec->bed);
    read_temp(print, "bed_target_temper", &rec->bed_target);
    read_chamber(print, rec);

    json_t name = json_get(print, "subtask_name");
    if (json_str(name, s, sizeof s)) {
        memcpy(rec->file, s, sizeof s);
    }

    double d;
    if (num_any(json_get(print, "print_error"), &d)) {
        rec->error = d < 0 ? 0 : (uint32_t)d;
    }
    json_t hms = json_get(print, "hms");
    if (json_present(hms) && hms.p[0] == '[') {
        size_t n = json_len(hms);
        rec->hms_count = n > PRINTER_HMS_MAX ? PRINTER_HMS_MAX : (uint8_t)n;
        for (size_t i = 0; i < rec->hms_count; i++) {
            json_t it = json_at(hms, i);
            double a = 0, k = 0;
            (void)num_any(json_get(it, "attr"), &a);
            (void)num_any(json_get(it, "code"), &k);
            rec->hms[i].attr = a < 0 ? 0 : (uint32_t)a;
            rec->hms[i].code = k < 0 ? 0 : (uint32_t)k;
        }
    }

    uint64_t stat;
    if (hex64(json_get(print, "stat"), &stat)) {
        rec->door = (stat & STAT_DOOR_OPEN) != 0 ? 1 : 0;
    }

    /* the cloud job and its plate, for the picture of what is being printed */
    char tid[PRINTER_TASK_MAX];
    if (json_str(json_get(print, "task_id"), tid, sizeof tid) && strcmp(tid, "0") != 0 &&
        strcmp(tid, rec->task_id) != 0) {
        memcpy(rec->task_id, tid, sizeof tid);
        rec->plate = 0;   /* the plate of the old job does not belong to the new one */
    }
    int32_t x;
    x = rec->plate;
    read_int(print, "plate_idx", 0, 999, &x);
    rec->plate = (int16_t)x;
    char gf[PRINTER_FILE_MAX + 24];
    const char *pl;
    if (rec->plate == 0 && json_str(json_get(print, "gcode_file"), gf, sizeof gf) && (pl = strstr(gf, "plate_")) != nullptr) {
        rec->plate = (int16_t)clamp_int(atoi(pl + 6), 0, 999);   /* "/data/Metadata/plate_3.gcode" */
    }
    x = rec->stage;
    read_int(print, "stg_cur", -1, 1000, &x);
    rec->stage = (int16_t)x;
    x = rec->speed;
    read_int(print, "spd_lvl", 1, 4, &x);
    rec->speed = (int8_t)x;
    /* fan_gear packs the fans as PWM bytes (the part fan is the lowest); older firmware only has the 0..15 field */
    if (num_any(json_get(print, "fan_gear"), &d) && d >= 0) {
        rec->fan_gear_seen = true;
        rec->fan = (int8_t)clamp_int((double)((uint32_t)d & 0xFF) * 100.0 / 255.0, 0, 100);
    } else if (!rec->fan_gear_seen && num_any(json_get(print, "cooling_fan_speed"), &d)) {
        rec->fan = (int8_t)clamp_int(d * 100.0 / 15.0, 0, 100);   /* the printer counts 0 to 15 */
    }
    read_snow(print, rec);
    if (num_any(json_get(print, "nozzle_diameter"), &d) && d > 0) {
        rec->nozzle_mm100 = (int16_t)clamp_int(d * 100.0, 1, 500);
    }

    read_ams(print, rec);
    return BAMBU_REPORT_APPLIED;
}

size_t bambu_report_pushall(char *buf, size_t cap, unsigned seq)
{
    int n = snprintf(buf, cap, "{\"pushing\":{\"sequence_id\":\"%u\",\"command\":\"pushall\",\"version\":1,\"push_target\":1}}", seq);
    return n > 0 && (size_t)n < cap ? (size_t)n : 0;
}
