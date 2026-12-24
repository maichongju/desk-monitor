#include "flights_presets.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *call, *airline, *type, *from, *to, *from_city, *to_city;
    int         dist_dnm, bearing, heading, alt_ft, speed_kt, vrate, squawk;
    const char *reg;
} demo_t;

/* The eleven planes of the mockup. */
static const demo_t MANY[] = {
    {"ACA854", "Air Canada", "Boeing 777-300ER", "YYZ", "LHR", "Toronto", "London", 92, 52, 58, 14200, 372, 2100},
    {"CGLVK", "Private owner", "Cessna 172", "", "", "", "", 120, 215, -1, 3200, 98, 0},
    {"FLE652", "Flair Airlines", "Boeing 737 MAX 8", "YYZ", "YHZ", "Toronto", "Halifax", 143, 318, 80, 5200, 230, 1800},
    {"BAW5CA", "British Airways", "Airbus A350-1041", "YYZ", "LHR", "Toronto", "London", 191, 95, 64, 21000, 410, 1500},
    {"ACA028", "Air Canada", "Boeing 787-9", "ICN", "YYZ", "Seoul", "Toronto", 249, 345, 160, 7900, 254, -1400},
    {"JBU1180", "JetBlue", "Airbus A220-300", "BOS", "YYZ", "Boston", "Toronto", 280, 122, 300, 11000, 300, -900},
    {"WJA2741", "WestJet", "Boeing 737-800", "YVR", "YYZ", "Vancouver", "Toronto", 316, 285, 110, 12400, 330, -1100},
    {"POE321", "Porter Airlines", "Embraer E195-E2", "YTZ", "YOW", "Toronto", "Ottawa", 340, 25, 50, 24000, 420, 600},
    {"DAL1432", "Delta Air Lines", "Airbus A321-211", "DTW", "BOS", "Detroit", "Boston", 380, 190, 85, 33000, 452, 0},
    {"N512QS", "NetJets", "Cessna 680A Citation", "", "", "", "", 415, 238, 35, 41000, 438, 0},
    {"AAL90", "American Airlines", "Boeing 787-9", "ORD", "LHR", "Chicago", "London", 470, 155, 72, 37000, 480, 0},
};

/* Speed -1 and climb rate INT16_MIN: not sent. */
static const demo_t POOR[] = {
    {"", "", "", "", "", "", "", 48, 300, -1, 2300, -1, INT16_MIN, 0, "C-GLVK"},
    {"WJA2741", "WestJet", "", "YVR", "YYZ", "Vancouver", "Toronto", 143, 75, 250, 11400, 310, -1500, 7700},
    {"N512QS", "NetJets Aviation Incorp", "Cessna 680A Citation Lat", "", "", "", "", 260, 200, 20, 41000, 438, 0},
    {"", "", "", "", "", "", "", 337, 130, 90, 950, 71, 0, 0, ""},
};

/* Three at one place, two more beside each other, and one at the very edge. */
static const demo_t STACKED[] = {
    {"ACA101", "Air Canada", "Airbus A320", "YYZ", "YUL", "Toronto", "Montreal", 200, 60, 70, 12000, 340, 1200},
    {"ACA202", "Air Canada", "Airbus A321", "YYZ", "YOW", "Toronto", "Ottawa", 201, 60, 95, 13000, 350, 1100},
    {"WJA303", "WestJet", "Boeing 737-800", "YYC", "YYZ", "Calgary", "Toronto", 204, 61, 250, 9000, 300, -900},
    {"POE404", "Porter Airlines", "Embraer E195-E2", "YTZ", "YHZ", "Toronto", "Halifax", 300, 200, 130, 21000, 410, 0},
    {"JZA505", "Jazz", "De Havilland Dash 8-400", "YXU", "YYZ", "London", "Toronto", 312, 206, 40, 8000, 250, -700},
    {"UAL606", "United Airlines", "Boeing 757-200", "EWR", "ORD", "Newark", "Chicago", 500, 90, 270, 35000, 445, 0},
};

/* As long and as wide as the record can hold. */
static const demo_t LONG[] = {
    {"WMW8888W", "Compagnie Mauritanienne", "Lockheed Martin C-130JW", "WWW", "MMM", "Wiener Neustadt Mmm", "Palma de Mallorca W", 488, 242, 222, 48800,
     650, -4000},
    {"MMWW8888", "Compagnie Mauritanienne", "Lockheed Martin C-130JW", "", "", "", "", 489, 330, 135, 44800, 648, 3000, 7600},
};

static const char *const NAMES[FLIGHTS_PRESET_COUNT] = {"eleven planes", "none in range", "old data", "a plane leaves and comes back",
                                                        "little known, one emergency", "one plane", "as many as fit, moving",
                                                        "on top of each other", "the longest texts"};

const char *flights_preset_name(int index)
{
    return index >= 0 && index < FLIGHTS_PRESET_COUNT ? NAMES[index] : "?";
}

uint32_t flights_preset_period_ms(int index)
{
    return index == 3 ? 500 : index == 6 ? 8'000 : 10'000;
}

static int by_distance(const void *a, const void *b)
{
    return ((const flight_t *)a)->dist_dnm - ((const flight_t *)b)->dist_dnm;
}

static void add(flights_rec_t *rec, const demo_t *d, uint32_t id)
{
    flight_t *f = &rec->f[rec->count];
    if (rec->count >= FLIGHTS_MAX || d->dist_dnm > rec->radius_nm * 10) {
        return;
    }
    rec->count++;
    f->id = id;
    snprintf(f->callsign, sizeof f->callsign, "%s", d->call);
    snprintf(f->airline, sizeof f->airline, "%s", d->airline);
    snprintf(f->from, sizeof f->from, "%s", d->from);
    snprintf(f->to, sizeof f->to, "%s", d->to);
    snprintf(f->from_city, sizeof f->from_city, "%s", d->from_city);
    snprintf(f->to_city, sizeof f->to_city, "%s", d->to_city);
    snprintf(f->type, sizeof f->type, "%s", d->type);
    snprintf(f->reg, sizeof f->reg, "%s", d->reg != nullptr ? d->reg : "");
    f->dist_dnm = (int16_t)d->dist_dnm;
    f->bearing = (int16_t)d->bearing;
    f->heading = (int16_t)d->heading;
    f->alt_ft = d->alt_ft;
    f->no_speed = d->speed_kt < 0;
    f->speed_kt = (int16_t)(f->no_speed ? 0 : d->speed_kt);
    f->no_vrate = d->vrate == INT16_MIN;
    f->vrate_fpm = (int16_t)(f->no_vrate ? 0 : d->vrate);
    f->squawk = (uint16_t)d->squawk;
}

/* Every plane flies on along its heading, back and forth, so that it stays in range. */
static void add_moving(flights_rec_t *rec, uint32_t now_ms)
{
    constexpr double RAD = 0.017453292519943;
    for (int i = 0; i < FLIGHTS_MAX; i++) {
        demo_t d = MANY[i % (int)(sizeof MANY / sizeof MANY[0])];
        char call[FLIGHT_CALL_MAX];
        snprintf(call, sizeof call, "%.3s%d", d.call, 100 + i);
        d.call = call;
        int heading = (i * 47) % 360, from = (i * 83) % 360, out = 60 + i * 16;
        double along = d.speed_kt * 10.0 * (now_ms % 600'000) / 3'600'000.0;
        double x = out * sin(from * RAD) + along * sin(heading * RAD), y = out * cos(from * RAD) + along * cos(heading * RAD);
        d.dist_dnm = (int)lround(hypot(x, y));
        d.bearing = ((int)lround(atan2(x, y) / RAD) + 360) % 360;
        d.heading = heading;
        add(rec, &d, 0xC00001 + (uint32_t)i);
    }
}

bool flights_preset_fill(int index, int radius_nm, uint32_t now_ms, flights_rec_t *rec)
{
    static const struct {
        const demo_t *demo;
        int           count;
    } SETS[FLIGHTS_PRESET_COUNT] = {
        [0] = {MANY, 11}, [2] = {MANY, 11}, [3] = {MANY, 11}, [4] = {POOR, 4}, [5] = {MANY, 1}, [7] = {STACKED, 6}, [8] = {LONG, 2},
    };
    if (index < 0 || index >= FLIGHTS_PRESET_COUNT) {
        return false;
    }
    memset(rec, 0, sizeof *rec);
    rec->radius_nm = (uint8_t)radius_nm;
    bool gone = index == 3 && now_ms >= 2500 && now_ms < 6000;
    for (int i = 0; i < SETS[index].count; i++) {
        if (!gone || strcmp(SETS[index].demo[i].call, "ACA028") != 0) {
            add(rec, &SETS[index].demo[i], 0xC00001 + (uint32_t)i);
        }
    }
    if (index == 6) {
        add_moving(rec, now_ms);
    }
    qsort(rec->f, rec->count, sizeof rec->f[0], by_distance);
    return true;
}
