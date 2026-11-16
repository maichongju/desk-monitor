#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "printer/bambu_report.h"

/* Reports written by hand from the field names of the printer's cloud messages, not captured from a real P2S yet. The
 * serial, user and file names are invented. */

static bambu_report_result_t apply(printer_rec_t *r, const char *json)
{
    return bambu_report_apply(r, json, strlen(json));
}

/* The full report after a pushall: a print under way with a four-slot AMS, one slot empty. */
static const char FULL[] =
    "{\"print\":{\"command\":\"push_status\",\"msg\":1,\"gcode_state\":\"RUNNING\",\"mc_percent\":42,"
    "\"mc_remaining_time\":83,\"layer_num\":112,\"total_layer_num\":300,\"nozzle_temper\":219.6,"
    "\"nozzle_target_temper\":220,\"bed_temper\":59.8,\"bed_target_temper\":60,\"chamber_temper\":31,"
    "\"subtask_name\":\"benchy_demo\",\"print_error\":0,\"hms\":[],\"stat\":\"1000100\","
    "\"ams\":{\"ams\":[{\"id\":\"0\",\"tray\":["
    "{\"id\":\"0\",\"tray_type\":\"PLA\",\"tray_color\":\"FF6A13FF\",\"remain\":85},"
    "{\"id\":\"1\",\"tray_type\":\"PETG\",\"tray_color\":\"1E88E5FF\",\"remain\":\"40\"},"
    "{\"id\":\"2\",\"tray_type\":\"\",\"tray_color\":\"00000000\",\"remain\":-1},"
    "{\"id\":\"3\",\"tray_type\":\"PLA\",\"tray_color\":\"FFFFFFFF\",\"remain\":100}]}]}}}";

static void test_full_report(void)
{
    printer_rec_t r;
    printer_rec_init(&r);
    assert(apply(&r, FULL) == BAMBU_REPORT_APPLIED);
    assert(r.state == PRINTER_RUNNING && printer_active(&r));
    assert(r.percent == 42 && r.remaining_min == 83);
    assert(r.layer == 112 && r.total_layers == 300);
    assert(r.nozzle == 220 && r.nozzle_target == 220);   /* 219.6 rounds to a whole degree */
    assert(r.bed == 60 && r.bed_target == 60);           /* 59.8 */
    assert(r.chamber == 31);
    assert(strcmp(r.file, "benchy_demo") == 0);
    assert(r.error == 0 && r.hms_count == 0 && !printer_attention(&r));
    assert(r.door == 0);                                  /* stat 0x1000100: the door bit is clear */
    assert(printer_tray_count(&r) == 3);
    assert(r.tray[0].present && r.tray[0].has_color && r.tray[0].rgb == 0xFF6A13 && r.tray[0].remain == 85);
    assert(strcmp(r.tray[0].type, "PLA") == 0);
    assert(r.tray[1].present && r.tray[1].rgb == 0x1E88E5 && r.tray[1].remain == 40);   /* remain sent as a string */
    assert(!r.tray[2].present && !r.tray[2].has_color && r.tray[2].remain == -1);          /* an empty slot */
    assert(r.tray[3].present && r.tray[3].rgb == 0xFFFFFF && r.tray[3].remain == 100);
}

static void test_delta_keeps_the_rest(void)
{
    printer_rec_t r;
    printer_rec_init(&r);
    assert(apply(&r, FULL) == BAMBU_REPORT_APPLIED);
    /* Later reports carry only what changed. */
    assert(apply(&r, "{\"print\":{\"mc_percent\":43,\"nozzle_temper\":220.2}}") == BAMBU_REPORT_APPLIED);
    assert(r.percent == 43 && r.nozzle == 220);
    assert(r.state == PRINTER_RUNNING && r.layer == 112 && r.total_layers == 300);
    assert(r.bed == 60 && r.chamber == 31 && strcmp(r.file, "benchy_demo") == 0);
    assert(printer_tray_count(&r) == 3);
    /* One tray changes: the others stay. */
    assert(apply(&r, "{\"print\":{\"ams\":{\"ams\":[{\"id\":\"0\",\"tray\":[{\"id\":\"1\",\"remain\":39}]}]}}}") ==
           BAMBU_REPORT_APPLIED);
    assert(r.tray[1].remain == 39 && strcmp(r.tray[1].type, "PETG") == 0 && r.tray[1].rgb == 0x1E88E5);
    assert(r.tray[0].remain == 85 && printer_tray_count(&r) == 3);
}

static void test_states(void)
{
    static const struct {
        const char *name;
        printer_state_t want;
    } T[] = {
        {"IDLE", PRINTER_IDLE},       {"PREPARE", PRINTER_PREPARE}, {"SLICING", PRINTER_PREPARE},
        {"INIT", PRINTER_PREPARE},    {"RUNNING", PRINTER_RUNNING}, {"PAUSE", PRINTER_PAUSED},
        {"FINISH", PRINTER_FINISHED}, {"FAILED", PRINTER_FAILED},   {"SOMETHING_NEW", PRINTER_STATE_UNKNOWN},
    };
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++) {
        printer_rec_t r;
        printer_rec_init(&r);
        char json[96];
        snprintf(json, sizeof json, "{\"print\":{\"gcode_state\":\"%s\"}}", T[i].name);
        assert(apply(&r, json) == BAMBU_REPORT_APPLIED);
        if (r.state != T[i].want) {
            fprintf(stderr, "state %s: got %d, want %d\n", T[i].name, r.state, T[i].want);
        }
        assert(r.state == T[i].want);
    }
}

static void test_missing_stays_missing(void)
{
    printer_rec_t r;
    printer_rec_init(&r);
    /* A printer without a chamber sensor never sends one; the record keeps "no value" instead of 0. */
    assert(apply(&r, "{\"print\":{\"gcode_state\":\"IDLE\",\"nozzle_temper\":25,\"bed_temper\":24}}") == BAMBU_REPORT_APPLIED);
    assert(r.chamber == PRINTER_NONE && r.percent == -1 && r.remaining_min == -1 && r.door == -1);
    assert(r.nozzle == 25 && r.bed == 24);
}

static void test_chamber_paths(void)
{
    printer_rec_t r;
    printer_rec_init(&r);
    assert(apply(&r, "{\"print\":{\"ctc\":{\"info\":{\"temp\":35}}}}") == BAMBU_REPORT_APPLIED);
    assert(r.chamber == 35);
    printer_rec_init(&r);
    assert(apply(&r, "{\"print\":{\"device\":{\"ctc\":{\"info\":{\"temp\":\"41\"}}}}}") == BAMBU_REPORT_APPLIED);
    assert(r.chamber == 41);
    printer_rec_init(&r);
    assert(apply(&r, "{\"print\":{\"ctc\":{\"info\":{\"temp\":65572}}}}") == BAMBU_REPORT_APPLIED);   /* 0x10024: flags above 16 bits */
    assert(r.chamber == 36);
    printer_rec_init(&r);
    assert(apply(&r, "{\"print\":{\"chamber_temper\":28,\"ctc\":{\"info\":{\"temp\":35}}}}") == BAMBU_REPORT_APPLIED);
    assert(r.chamber == 28);   /* the plain field wins */
}

static void test_door_and_errors(void)
{
    printer_rec_t r;
    printer_rec_init(&r);
    assert(apply(&r, "{\"print\":{\"stat\":\"C08000F0\"}}") == BAMBU_REPORT_APPLIED);   /* bit 23 set: open */
    assert(r.door == 1);
    assert(apply(&r, "{\"print\":{\"stat\":\"0\"}}") == BAMBU_REPORT_APPLIED);
    assert(r.door == 0);
    assert(apply(&r, "{\"print\":{\"stat\":\"not hex\"}}") == BAMBU_REPORT_APPLIED);
    assert(r.door == 0);   /* garbage leaves it alone */

    assert(apply(&r, "{\"print\":{\"print_error\":83902467,\"hms\":[{\"attr\":1,\"code\":2},{\"attr\":3,\"code\":4}]}}") ==
           BAMBU_REPORT_APPLIED);
    assert(r.error == 83902467u && r.hms_count == 2 && printer_attention(&r));
    assert(r.hms[0].attr == 1 && r.hms[0].code == 2 && r.hms[1].attr == 3 && r.hms[1].code == 4);
    assert(apply(&r, "{\"print\":{\"print_error\":0,\"hms\":[]}}") == BAMBU_REPORT_APPLIED);
    assert(r.error == 0 && r.hms_count == 0 && !printer_attention(&r));

    /* the message the printer really sent: a notice, so not a warning */
    assert(apply(&r, "{\"print\":{\"print_error\":0,\"hms\":[{\"attr\":83886592,\"code\":196618,\"ts_boot\":104312}]}}") ==
           BAMBU_REPORT_APPLIED);
    assert(r.hms_count == 1 && r.hms[0].attr == 83886592u && r.hms[0].code == 196618u && !printer_attention(&r));
    /* more messages than the record keeps: the count is capped */
    char big[1200] = "{\"print\":{\"hms\":[";
    for (int i = 0; i < 20; i++) {
        strcat(big, i ? ",{\"attr\":5,\"code\":65538}" : "{\"attr\":5,\"code\":65538}");
    }
    strcat(big, "]}}");
    assert(apply(&r, big) == BAMBU_REPORT_APPLIED);
    assert(r.hms_count == PRINTER_HMS_MAX && printer_attention(&r));
}

static void test_not_a_print_report(void)
{
    printer_rec_t r;
    printer_rec_init(&r);
    assert(apply(&r, FULL) == BAMBU_REPORT_APPLIED);
    printer_rec_t before = r;
    assert(apply(&r, "{\"info\":{\"command\":\"get_version\",\"module\":[]}}") == BAMBU_REPORT_NOT_PRINT);
    assert(apply(&r, "{\"system\":{\"command\":\"ledctrl\"}}") == BAMBU_REPORT_NOT_PRINT);
    assert(apply(&r, "{\"print\":null}") == BAMBU_REPORT_NOT_PRINT);
    assert(apply(&r, "{}") == BAMBU_REPORT_NOT_PRINT);
    assert(apply(&r, "") == BAMBU_REPORT_MALFORMED);
    assert(apply(&r, "   ") == BAMBU_REPORT_MALFORMED);
    assert(apply(&r, "[1,2,3]") == BAMBU_REPORT_MALFORMED);
    assert(apply(&r, "not json") == BAMBU_REPORT_MALFORMED);
    assert(memcmp(&r, &before, sizeof r) == 0);   /* none of them changed the record */
}

static void test_odd_values(void)
{
    printer_rec_t r;
    printer_rec_init(&r);
    /* Values out of range are cut to a sane range, text where a number should be is ignored. */
    assert(apply(&r, "{\"print\":{\"mc_percent\":250,\"layer_num\":\"x\",\"nozzle_temper\":\"hot\",\"bed_temper\":-5.2}}") ==
           BAMBU_REPORT_APPLIED);
    assert(r.percent == 100);
    assert(r.layer == -1 && r.nozzle == PRINTER_NONE);
    assert(r.bed == -5);
    /* A file name longer than the record is cut and stays terminated. */
    char json[200];
    snprintf(json, sizeof json, "{\"print\":{\"subtask_name\":\"%s\"}}",
             "a_very_long_file_name_that_goes_on_and_on_and_on_for_much_longer_than_the_record_holds");
    assert(apply(&r, json) == BAMBU_REPORT_APPLIED);
    assert(strlen(r.file) == PRINTER_FILE_MAX - 1);
    /* A unit or slot out of range is skipped, not written past the array. */
    assert(apply(&r, "{\"print\":{\"ams\":{\"ams\":[{\"id\":\"9\",\"tray\":[{\"id\":\"0\",\"tray_type\":\"PLA\"}]},"
                     "{\"id\":\"0\",\"tray\":[{\"id\":\"7\",\"tray_type\":\"PLA\"}]},"
                     "{\"id\":\"132\",\"tray\":[{\"id\":\"0\",\"tray_type\":\"PLA\"}]}]}}}") == BAMBU_REPORT_APPLIED);
    assert(printer_tray_count(&r) == 0);
    /* The second unit lands on trays 4..7. */
    assert(apply(&r, "{\"print\":{\"ams\":{\"ams\":[{\"id\":\"1\",\"tray\":[{\"id\":\"2\",\"tray_type\":\"ABS\"}]}]}}}") ==
           BAMBU_REPORT_APPLIED);
    assert(r.tray[6].present && strcmp(r.tray[6].type, "ABS") == 0 && printer_tray_count(&r) == 1);
}

static void test_machine_and_units(void)
{
    printer_rec_t r;
    printer_rec_init(&r);
    assert(r.stage == -1 && r.speed == -1 && r.fan == -1 && r.nozzle_mm100 == -1 && r.tray_now == -1 && r.units == 0);
    assert(apply(&r, "{\"print\":{\"stg_cur\":4,\"spd_lvl\":2,\"cooling_fan_speed\":\"15\",\"nozzle_diameter\":\"0.4\","
                     "\"vt_tray\":{\"id\":\"254\",\"tray_type\":\"PETG\",\"tray_color\":\"9E9E9EFF\",\"remain\":0},"
                     "\"ams\":{\"tray_now\":\"5\",\"ams\":[{\"id\":\"0\",\"humidity_raw\":\"22\",\"tray\":["
                     "{\"id\":\"1\",\"tray_type\":\"PETG\",\"tray_sub_brands\":\"PETG HF\",\"tray_color\":\"1E88E5FF\","
                     "\"tray_uuid\":\"A1B2C3D4E5F60718293A4B5C6D7E8F90\",\"remain\":40}]},"
                     "{\"id\":\"128\",\"humidity_raw\":\"12\",\"tray\":[{\"id\":\"0\",\"tray_type\":\"PA-CF\","
                     "\"tray_uuid\":\"00000000000000000000000000000000\",\"remain\":80}]}]}}}") == BAMBU_REPORT_APPLIED);
    assert(r.stage == 4 && r.speed == 2 && r.fan == 100 && r.nozzle_mm100 == 40 && r.tray_now == 5);
    assert(r.units == ((1u << 0) | (1u << 4)) && r.humidity[0] == 22 && r.humidity[4] == 12 && r.humidity[1] == -1);
    assert(r.tray[1].present && r.tray[1].bambu && strcmp(r.tray[1].name, "PETG HF") == 0);
    assert(r.ht[0].present && !r.ht[0].bambu && r.ht[0].remain == 80 && strcmp(r.ht[0].type, "PA-CF") == 0);
    assert(r.ext.present && r.ext.has_color && r.ext.remain == -1 && strcmp(r.ext.type, "PETG") == 0);
    assert(printer_tray_count(&r) == 3);
    /* A delta without these fields leaves them alone; an unknown stage code and a bad speed are kept out. */
    assert(apply(&r, "{\"print\":{\"mc_percent\":50}}") == BAMBU_REPORT_APPLIED);
    assert(r.stage == 4 && r.fan == 100 && r.tray[1].bambu);
    assert(apply(&r, "{\"print\":{\"cooling_fan_speed\":\"0\",\"ams\":{\"tray_now\":\"254\"}}}") == BAMBU_REPORT_APPLIED);
    assert(r.fan == 0 && r.tray_now == PRINTER_TRAY_EXTERNAL);
    /* The feeding tray from the extruder's snow wins over tray_now, which is then ignored. */
    assert(apply(&r, "{\"print\":{\"device\":{\"extruder\":{\"info\":[{\"id\":0,\"snow\":258}]}}}}") == BAMBU_REPORT_APPLIED);
    assert(r.snow_seen && r.tray_now == 6);   /* unit 1, slot 2 */
    assert(apply(&r, "{\"print\":{\"ams\":{\"tray_now\":\"0\"}}}") == BAMBU_REPORT_APPLIED && r.tray_now == 6);
    assert(apply(&r, "{\"print\":{\"device\":{\"extruder\":{\"info\":[{\"id\":0,\"snow\":32768}]}}}}") == BAMBU_REPORT_APPLIED);
    assert(r.tray_now == 128);                /* the first AMS HT */
    assert(apply(&r, "{\"print\":{\"device\":{\"extruder\":{\"info\":[{\"id\":0,\"snow\":65024}]}}}}") == BAMBU_REPORT_APPLIED);
    assert(r.tray_now == PRINTER_TRAY_EXTERNAL);
    /* fan_gear: the part fan is the lowest byte of a PWM triple; once seen, the 0..15 field is ignored. */
    assert(apply(&r, "{\"print\":{\"fan_gear\":65793}}") == BAMBU_REPORT_APPLIED && r.fan == 0);
    assert(apply(&r, "{\"print\":{\"fan_gear\":128}}") == BAMBU_REPORT_APPLIED && r.fan == 50);
    assert(apply(&r, "{\"print\":{\"cooling_fan_speed\":\"15\"}}") == BAMBU_REPORT_APPLIED && r.fan == 50);
    /* humidity 0 means not measured. */
    assert(apply(&r, "{\"print\":{\"ams\":{\"ams\":[{\"id\":\"1\",\"humidity_raw\":\"0\",\"tray\":[]}]}}}") == BAMBU_REPORT_APPLIED);
    assert(r.humidity[1] == -1);
}

static void test_pushall(void)
{
    char b[160];
    size_t n = bambu_report_pushall(b, sizeof b, 7);
    assert(n == strlen(b) && n > 0);
    assert(strcmp(b, "{\"pushing\":{\"sequence_id\":\"7\",\"command\":\"pushall\",\"version\":1,\"push_target\":1}}") == 0);
    char small[20];
    assert(bambu_report_pushall(small, sizeof small, 7) == 0);
}

int main(void)
{
    test_full_report();
    test_delta_keeps_the_rest();
    test_states();
    test_missing_stays_missing();
    test_chamber_paths();
    test_door_and_errors();
    test_not_a_print_report();
    test_odd_values();
    test_machine_and_units();
    test_pushall();
    printf("test_bambu_report OK\n");
    return 0;
}
