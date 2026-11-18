#include "flights_presets.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* callsign, airline, from, to, from city, to city, type, registration, distance (tenths of nm), bearing, heading, altitude,
 * speed, climb rate. The rows of the mockup's P array; CGLVK is the private aircraft without a route or a heading. */
typedef struct {
    const char *call, *airline, *from, *to, *from_city, *to_city, *type, *reg;
    int         dist_dnm, bearing, heading, alt_ft, speed_kt, vrate;
} demo_t;

static const demo_t DEMO[] = {
    {"ACA854", "Air Canada", "YYZ", "LHR", "Toronto", "London", "Boeing 777-300ER", "C-FIVQ", 92, 300, 55, 14200, 372, 2100},
    {"FLE652", "Flair Airlines", "YYZ", "YHZ", "Toronto", "Halifax", "Boeing 737 MAX 8", "C-FLKM", 140, 280, 95, 5200, 230, 2400},
    {"BAW5CA", "British Airways", "YYZ", "LHR", "Toronto", "London", "Airbus A350-1000", "G-XWBK", 190, 305, 40, 21000, 410, 1800},
    {"ACA028", "Air Canada", "ICN", "YYZ", "Seoul", "Toronto", "Boeing 787-9", "C-FRTG", 249, 290, 180, 7900, 254, -1728},
    {"WJA2253", "WestJet", "YYZ", "YVR", "Toronto", "Vancouver", "Boeing 737-800", "C-GWSX", 310, 20, 270, 36000, 460, 0},
    {"ACA112", "Air Canada", "YVR", "YYZ", "Vancouver", "Toronto", "Airbus A321", "C-GJWI", 380, 230, 75, 11000, 320, -1500},
    {"DAL2412", "Delta", "ATL", "YYZ", "Atlanta", "Toronto", "Airbus A321", "N354DX", 440, 120, 300, 33000, 440, 0},
    {"JBU1180", "JetBlue", "BOS", "YYZ", "Boston", "Toronto", "Airbus A320", "N658JB", 280, 160, 340, 38000, 445, 0},
    {"AAL1630", "American", "YYZ", "ORD", "Toronto", "Chicago", "Airbus A319", "N838AW", 460, 330, 200, 24000, 415, 0},
    {"CGLVK", "Private", "", "", "", "", "Cessna 172", "C-GLVK", 120, 215, -1, 3200, 98, 0},
    {"UAL915", "United", "EWR", "YYZ", "Newark", "Toronto", "Boeing 737-900", "N66848", 360, 95, 285, 26000, 400, 0},
};

static const char *const NAMES[FLIGHTS_PRESET_COUNT] = {"eleven planes", "none in range", "stale", "selected plane leaves", "emergency squawk"};

const char *flights_preset_name(int index)
{
    return index >= 0 && index < FLIGHTS_PRESET_COUNT ? NAMES[index] : "?";
}

static int by_distance(const void *a, const void *b)
{
    return ((const flight_t *)a)->dist_dnm - ((const flight_t *)b)->dist_dnm;
}

bool flights_preset_fill(int index, flights_rec_t *rec)
{
    if (index < 0 || index >= FLIGHTS_PRESET_COUNT) {
        return false;
    }
    memset(rec, 0, sizeof *rec);
    rec->radius_nm = FLIGHT_RADIUS_NM;
    if (index == 1) {
        return true;
    }
    for (size_t i = 0; i < sizeof DEMO / sizeof DEMO[0]; i++) {
        flight_t *f = &rec->f[i];
        const demo_t *d = &DEMO[i];
        snprintf(f->callsign, sizeof f->callsign, "%s", d->call);
        snprintf(f->airline, sizeof f->airline, "%s", d->airline);
        snprintf(f->from, sizeof f->from, "%s", d->from);
        snprintf(f->to, sizeof f->to, "%s", d->to);
        snprintf(f->from_city, sizeof f->from_city, "%s", d->from_city);
        snprintf(f->to_city, sizeof f->to_city, "%s", d->to_city);
        snprintf(f->type, sizeof f->type, "%s", d->type);
        snprintf(f->reg, sizeof f->reg, "%s", d->reg);
        f->dist_dnm = (int16_t)d->dist_dnm;
        f->bearing = (int16_t)d->bearing;
        f->heading = (int16_t)d->heading;
        f->alt_ft = d->alt_ft;
        f->speed_kt = (int16_t)d->speed_kt;
        f->vrate_fpm = (int16_t)d->vrate;
        rec->count++;
    }
    if (index == 4) {
        for (int i = 0; i < rec->count; i++) {
            if (strcmp(rec->f[i].callsign, "BAW5CA") == 0) {
                rec->f[i].squawk = 7700;
            }
        }
    }
    qsort(rec->f, rec->count, sizeof rec->f[0], by_distance);
    return true;
}

void flights_preset_drop(flights_rec_t *rec, const char *callsign)
{
    for (int i = 0; i < rec->count; i++) {
        if (strcmp(rec->f[i].callsign, callsign) == 0) {
            memmove(&rec->f[i], &rec->f[i + 1], (size_t)(rec->count - i - 1) * sizeof rec->f[0]);
            rec->count--;
            memset(&rec->f[rec->count], 0, sizeof rec->f[0]);
            return;
        }
    }
}
