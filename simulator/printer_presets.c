#include "printer_presets.h"

#include <stdio.h>
#include <string.h>

#include "printer/bambu_report.h"

/* A tray of the AMS: a Bambu spool (with its tag) or a third-party one (all-zero tag). */
#define BAMBU "A1B2C3D4E5F60718293A4B5C6D7E8F90"
#define PLAIN "00000000000000000000000000000000"
#define TRAY(id, type, brand, color, uuid, remain)     "{\"id\":\"" id "\",\"tray_type\":\"" type "\",\"tray_sub_brands\":\"" brand "\",\"tray_color\":\"" color     "FF\",\"tray_uuid\":\"" uuid "\",\"remain\":" remain "}"
#define EMPTY(id) "{\"id\":\"" id "\",\"tray_type\":\"\",\"tray_color\":\"00000000\",\"remain\":-1}"
#define UNIT_A     "{\"id\":\"0\",\"humidity_raw\":\"22\",\"tray\":[" TRAY("0", "PLA", "PLA Basic", "FF6A13", BAMBU, "85") ","     TRAY("1", "PETG", "PETG HF", "1E88E5", BAMBU, "40") "," EMPTY("2") "," TRAY("3", "PLA", "PLA", "F5F5F5", PLAIN, "7") "]}"
#define UNIT_B     "{\"id\":\"1\",\"humidity_raw\":\"25\",\"tray\":[" TRAY("0", "ABS", "ABS", "2E2E2E", BAMBU, "100") ","     TRAY("1", "PLA", "PLA", "43A047", PLAIN, "62") "," TRAY("2", "PLA", "PLA Basic", "FDD835", BAMBU, "90") "," EMPTY("3") "]}"
#define UNIT_C     "{\"id\":\"2\",\"humidity_raw\":\"31\",\"tray\":[" TRAY("0", "PLA", "PLA Silk", "8E24AA", BAMBU, "30") ","     TRAY("1", "PLA", "PLA Basic", "E53935", BAMBU, "100") "," TRAY("2", "PETG", "PETG", "90A4AE", PLAIN, "55") ","     TRAY("3", "PLA", "PLA Wood", "6D4C41", BAMBU, "12") "]}"
#define UNIT_D     "{\"id\":\"3\",\"humidity_raw\":\"19\",\"tray\":[" TRAY("0", "PLA", "PLA Basic", "3949AB", BAMBU, "70") "," EMPTY("1") ","     TRAY("2", "PETG", "PETG", "00897B", PLAIN, "100") "," TRAY("3", "PLA", "PLA Basic", "F4511E", BAMBU, "5") "]}"
#define HT_A "{\"id\":\"128\",\"humidity_raw\":\"12\",\"tray\":[" TRAY("0", "PA-CF", "PA-CF", "111111", BAMBU, "80") "]}"
#define HT_B "{\"id\":\"129\",\"humidity_raw\":\"14\",\"tray\":[" TRAY("0", "TPU", "TPU", "E0E0E0", PLAIN, "45") "]}"
#define HT_C "{\"id\":\"130\",\"humidity_raw\":\"15\",\"tray\":[" TRAY("0", "PETG", "PETG", "3C8CF0", PLAIN, "40") "]}"
#define HT_D "{\"id\":\"131\",\"humidity_raw\":\"11\",\"tray\":[" TRAY("0", "PLA", "PLA", "F08A3C", PLAIN, "83") "]}"
#define UNIT_UNKNOWN "{\"id\":\"1\",\"humidity_raw\":\"24\",\"tray\":[" TRAY("0", "PETG-CF", "PETG-CF", "161616", PLAIN, "-1") "," \
    TRAY("1", "ABS-GF", "ABS-GF", "D9D9D9", PLAIN, "-1") "," EMPTY("2") "," TRAY("3", "PLA", "PLA", "1FA05A", BAMBU, "100") "]}"
#define UNIT_LONG "{\"id\":\"0\",\"humidity_raw\":\"22\",\"tray\":[" TRAY("0", "PETG-CF", "PETG-CF", "161616", BAMBU, "10") "," \
    TRAY("1", "PETG-CF", "PETG-CF", "D9D9D9", BAMBU, "8") "," TRAY("2", "PETG-CF", "PETG-CF", "8E24AA", BAMBU, "5") "," \
    TRAY("3", "PETG-CF", "PETG-CF", "1FA05A", BAMBU, "9") "]}"
#define EXT_SPOOL "\"vt_tray\":{\"id\":\"254\",\"tray_type\":\"PETG\",\"tray_sub_brands\":\"PETG\",\"tray_color\":\"9E9E9EFF\","                   "\"tray_uuid\":\"" PLAIN "\",\"remain\":0}"
#define AMS(now, units) "\"ams\":{\"tray_now\":\"" now "\",\"ams\":[" units "]}"
#define MACHINE "\"stg_cur\":0,\"spd_lvl\":2,\"cooling_fan_speed\":\"15\",\"nozzle_diameter\":\"0.4\""

/* The AMS of the sample printer: PLA, PETG, an empty slot and a nearly finished white spool; a second unit. */
#define AMS_FULL AMS("0", UNIT_A "," UNIT_B)

static void apply(printer_rec_t *r, const char *json)
{
    (void)bambu_report_apply(r, json, strlen(json));
}

static const char *const NAMES[PRINTER_PRESET_COUNT] = {
    "printing", "idle", "paused", "finished", "failed, door open", "printing, stale", "printing, progressing", "bare minimum",
    "changing filament", "three units", "back spool", "no AMS", "ready, six units",
    "one warning", "three warnings", "seven warnings", "one notice", "undescribed (skipped)",
    "getting ready", "paused, spool ran out, three units", "printing from an AMS HT", "ready, all nine units",
    "a long sentence", "nothing known but the state", "four long spools, all low", "seven warnings, going away",
};

const char *printer_preset_name(int index)
{
    return index >= 0 && index < PRINTER_PRESET_COUNT ? NAMES[index] : "?";
}

bool printer_preset_fill(int index, printer_rec_t *rec)
{
    if (index < 0 || index >= PRINTER_PRESET_COUNT) {
        return false;
    }
    printer_rec_init(rec);
    if (index == 7) {
        apply(rec, "{\"print\":{\"gcode_state\":\"IDLE\",\"nozzle_temper\":24.6,\"bed_temper\":23.9}}");
        return true;
    }
    if (index == 1) {
        apply(rec, "{\"print\":{\"gcode_state\":\"IDLE\",\"nozzle_temper\":26,\"nozzle_target_temper\":0,\"bed_temper\":25,"
                   "\"bed_target_temper\":0,\"chamber_temper\":27,\"stat\":\"0\",\"print_error\":0,\"hms\":[],"
                   "\"subtask_name\":\"benchy_demo\"," MACHINE "," AMS("255", UNIT_A) "}}");
        apply(rec, "{\"print\":{\"cooling_fan_speed\":\"0\"}}");   /* the fan is off when nothing prints */
        return true;
    }
    /* A print under way; the later presets change it with a small report, the way the printer does. */
    apply(rec, "{\"print\":{\"gcode_state\":\"RUNNING\",\"mc_percent\":42,\"mc_remaining_time\":83,\"layer_num\":112,"
               "\"total_layer_num\":300,\"nozzle_temper\":219.6,\"nozzle_target_temper\":220,\"bed_temper\":59.8,"
               "\"bed_target_temper\":60,\"chamber_temper\":31,\"subtask_name\":\"benchy_demo\",\"stat\":\"0\","
               "\"print_error\":0,\"hms\":[]," MACHINE "," AMS_FULL "}}");
    switch (index) {
    case 2:
        apply(rec, "{\"print\":{\"gcode_state\":\"PAUSE\",\"nozzle_temper\":205.2}}");
        break;
    case 3:
        apply(rec, "{\"print\":{\"gcode_state\":\"FINISH\",\"mc_percent\":100,\"mc_remaining_time\":0,\"layer_num\":300,"
                   "\"nozzle_temper\":96,\"nozzle_target_temper\":0,\"bed_temper\":41,\"bed_target_temper\":0,"
                   "\"chamber_temper\":33}}");
        break;
    case 4:
        apply(rec, "{\"print\":{\"gcode_state\":\"FAILED\",\"print_error\":83902467,\"stat\":\"00800000\","
                   "\"hms\":[{\"attr\":83902464,\"code\":65539}],\"nozzle_target_temper\":0,\"bed_target_temper\":0}}");
        break;
    case 13:  /* one warning: the nozzle is clogged (serious) */
        apply(rec, "{\"print\":{\"hms\":[{\"attr\":50338304,\"code\":131074}]}}");
        break;
    case 14:  /* three: a clogged nozzle, an AMS spool that ran out (serious), and a notice (the door is open) */
        apply(rec, "{\"print\":{\"hms\":[{\"attr\":83887104,\"code\":196616},{\"attr\":50338304,\"code\":131074},"
                   "{\"attr\":117449216,\"code\":131073}]}}");
        break;
    case 25:
    case 15:  /* seven: more than the list shows at once */
        apply(rec, "{\"print\":{\"hms\":[{\"attr\":50338304,\"code\":131074},{\"attr\":117449216,\"code\":131073},"
                   "{\"attr\":50334976,\"code\":65543},{\"attr\":50339840,\"code\":65540},"
                   "{\"attr\":50332416,\"code\":131074},{\"attr\":83887104,\"code\":196616},"
                   "{\"attr\":201327360,\"code\":196616}]}}");
        break;
    case 16:  /* only a notice Bambu describes (the door is open) */
        apply(rec, "{\"print\":{\"hms\":[{\"attr\":83887104,\"code\":196616}]}}");
        break;
    case 17:  /* what the real printer sent once: a notice Bambu has no description for, so nothing shows */
        apply(rec, "{\"print\":{\"hms\":[{\"attr\":83886592,\"code\":196618}]}}");
        break;
    case 8:   /* changing filament: the second spool, the nozzle still heating */
        apply(rec, "{\"print\":{\"stg_cur\":4,\"nozzle_temper\":188,\"ams\":{\"tray_now\":\"1\"}}}");
        break;
    case 9:   /* three units: the printer feeds from the second slot of AMS B; an AMS HT is the third */
        apply(rec, "{\"print\":{" AMS("5", UNIT_A "," UNIT_B "," HT_A) "}}");
        break;
    case 10:  /* the back spool feeds the printer, two AMS units */
        apply(rec, "{\"print\":{" EXT_SPOOL "," AMS("254", UNIT_A "," UNIT_B) "}}");
        break;
    case 11:  /* a P2S with no AMS: only the back spool */
        printer_rec_init(rec);
        apply(rec, "{\"print\":{\"gcode_state\":\"RUNNING\",\"mc_percent\":42,\"mc_remaining_time\":83,\"layer_num\":112,"
                   "\"total_layer_num\":300,\"nozzle_temper\":220,\"nozzle_target_temper\":220,\"bed_temper\":60,"
                   "\"bed_target_temper\":60,\"chamber_temper\":31,\"subtask_name\":\"benchy_demo\"," MACHINE ","
                   "\"vt_tray\":{\"id\":\"254\",\"tray_type\":\"PLA\",\"tray_color\":\"E53935FF\",\"tray_uuid\":\"" PLAIN "\"},"
                   "\"ams\":{\"tray_now\":\"254\",\"ams\":[]}}}");
        break;
    case 12:  /* ready and still warm, near the most a P2S takes: four AMS, two AMS HT and the back spool */
        printer_rec_init(rec);
        apply(rec, "{\"print\":{\"gcode_state\":\"IDLE\",\"nozzle_temper\":112,\"nozzle_target_temper\":0,\"bed_temper\":44,"
                   "\"bed_target_temper\":0,\"chamber_temper\":27,\"subtask_name\":\"benchy_demo\",\"cooling_fan_speed\":\"0\","
                   EXT_SPOOL "," AMS("255", UNIT_A "," UNIT_B "," UNIT_C "," UNIT_D "," HT_A "," HT_B) "}}");
        break;
    case 18:  /* getting ready: the bed heats up */
        apply(rec, "{\"print\":{\"gcode_state\":\"PREPARE\",\"stg_cur\":2,\"mc_percent\":0,\"layer_num\":0,\"nozzle_temper\":38,"
                   "\"bed_temper\":41,\"ams\":{\"tray_now\":\"255\"}}}");
        break;
    case 19:  /* paused by an empty spool: a long name, 12 hours to go, amounts nobody knows, no chamber sensor */
        printer_rec_init(rec);
        apply(rec, "{\"print\":{\"gcode_state\":\"PAUSE\",\"stg_cur\":6,\"mc_percent\":48,\"mc_remaining_time\":750,"
                   "\"layer_num\":1184,\"total_layer_num\":2450,\"nozzle_temper\":255,\"nozzle_target_temper\":255,"
                   "\"bed_temper\":100,\"bed_target_temper\":100,\"subtask_name\":\"bracket_v12_final_really_final_PETG\","
                   AMS("4", UNIT_A "," UNIT_UNKNOWN "," UNIT_C) "}}");
        break;
    case 20:
        apply(rec, "{\"print\":{" AMS("128", UNIT_A "," UNIT_B "," HT_A) "}}");
        break;
    case 21:  /* the most units there can be: four AMS, four AMS HT and the back spool */
        apply(rec, "{\"print\":{\"gcode_state\":\"IDLE\",\"nozzle_temper\":24,\"nozzle_target_temper\":0,\"bed_temper\":23,"
                   "\"bed_target_temper\":0,\"chamber_temper\":24," EXT_SPOOL ","
                   AMS("255", UNIT_A "," UNIT_B "," UNIT_C "," UNIT_D "," HT_A "," HT_B "," HT_C "," HT_D) "}}");
        break;
    case 22:  /* 0701-2200-0002-0005: a long sentence of Bambu's */
        apply(rec, "{\"print\":{\"hms\":[{\"attr\":117514752,\"code\":131077}]}}");
        break;
    case 23:
        printer_rec_init(rec);
        apply(rec, "{\"print\":{\"gcode_state\":\"RUNNING\"}}");
        break;
    case 24:  /* the widest four slots */
        apply(rec, "{\"print\":{\"mc_percent\":100,\"mc_remaining_time\":1439," AMS("0", UNIT_LONG) "}}");
        break;
    default:
        break;
    }
    return true;
}

void printer_preset_clear_one(printer_rec_t *rec)
{
    if (rec->hms_count > 0) {
        rec->hms_count--;
        memmove(rec->hms, rec->hms + 1, rec->hms_count * sizeof rec->hms[0]);
    }
}

void printer_preset_advance(printer_rec_t *rec)
{
    int pct = rec->percent < 0 || rec->percent >= 99 ? 1 : rec->percent + 1;
    int left = rec->remaining_min < 0 || pct == 1 ? 195 : rec->remaining_min - 2;
    if (left < 1) {
        left = 1;
    }
    char b[160];
    snprintf(b, sizeof b, "{\"print\":{\"mc_percent\":%d,\"mc_remaining_time\":%d,\"layer_num\":%d,\"nozzle_temper\":%d.%d}}",
             pct, left, pct * 3, 219 + pct % 3, pct % 10);
    apply(rec, b);
}
