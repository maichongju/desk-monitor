#include "flights/adsbfi.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/json.h"

size_t adsbfi_url(char *buf, size_t cap, double lat, double lon, int radius_nm)
{
    int n = snprintf(buf, cap, "https://opendata.adsb.fi/api/v3/lat/%.4f/lon/%.4f/dist/%d", lat, lon, radius_nm);
    return n > 0 && (size_t)n < cap ? (size_t)n : 0;
}

const char *const *adsbfi_headers(void)
{
    static const char *const headers[] = {"User-Agent: SmartDashboard/0.1", "Accept: application/json", nullptr};
    return headers;
}

static bool num(json_t obj, const char *key, double *out)
{
    return json_num(json_get(obj, key), out);
}

static void upper(char *s)
{
    for (; *s; s++) {
        *s = (char)toupper((unsigned char)*s);
    }
}

static void trim_end(char *s)
{
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t')) {
        s[--n] = '\0';
    }
}

/* One aircraft; false when it is left out (on the ground, no position, no altitude). */
static bool read_plane(json_t a, adsb_plane_t *p)
{
    memset(p, 0, sizeof *p);
    char tmp[16];
    double v;

    /* Barometric altitude is a number in feet, or the word "ground". */
    json_t alt = json_get(a, "alt_baro");
    if (json_num(alt, &v)) {
        p->f.alt_ft = (int32_t)lround(v);
    } else if (json_str(alt, tmp, sizeof tmp) && strcmp(tmp, "ground") == 0) {
        return false;
    } else if (num(a, "alt_geom", &v)) {
        p->f.alt_ft = (int32_t)lround(v);
    } else {
        return false;
    }

    /* The point query adds its distance and bearing from the query point. */
    double dst, dir;
    if (!num(a, "dst", &dst) || !num(a, "dir", &dir)) {
        return false;
    }
    p->f.dist_dnm = (int16_t)lround(dst * 10.0);
    p->f.bearing = (int16_t)(((long)lround(dir) % 360 + 360) % 360);

    if (json_str(json_get(a, "hex"), p->hex, sizeof p->hex)) {
        upper(p->hex);
        p->f.id = (uint32_t)strtoul(p->hex, nullptr, 16);   /* 0 for one that is not an ICAO address ("~...") */
    }
    (void)json_str(json_get(a, "t"), p->type_code, sizeof p->type_code);
    (void)json_str(json_get(a, "r"), p->f.reg, sizeof p->f.reg);
    if (json_str(json_get(a, "flight"), p->f.callsign, sizeof p->f.callsign)) {
        trim_end(p->f.callsign);
    }
    if (p->f.callsign[0] == '\0') {   /* shown as something rather than nothing */
        snprintf(p->f.callsign, sizeof p->f.callsign, "%s", p->f.reg[0] ? p->f.reg : p->hex);
    }
    upper(p->f.callsign);

    p->f.no_speed = !num(a, "gs", &v);
    p->f.speed_kt = p->f.no_speed ? 0 : (int16_t)lround(v);
    p->f.heading = -1;
    static const char *const HEADINGS[] = {"track", "true_heading", "mag_heading"};
    for (size_t i = 0; i < sizeof HEADINGS / sizeof HEADINGS[0]; i++) {
        if (num(a, HEADINGS[i], &v)) {
            p->f.heading = (int16_t)(((long)lround(v) % 360 + 360) % 360);
            break;
        }
    }
    p->f.no_vrate = !num(a, "baro_rate", &v) && !num(a, "geom_rate", &v);
    if (!p->f.no_vrate) {
        p->f.vrate_fpm = (int16_t)lround(v);
    }
    /* The squawk is text of four digits, each 0 to 7; anything else is ignored. */
    if (json_str(json_get(a, "squawk"), tmp, sizeof tmp) && strlen(tmp) == 4) {
        unsigned code = 0;
        bool ok = true;
        for (int i = 0; i < 4; i++) {
            ok = ok && tmp[i] >= '0' && tmp[i] <= '7';
            code = code * 10 + (unsigned)(tmp[i] - '0');
        }
        if (ok) {
            p->f.squawk = (uint16_t)code;
        }
    }
    return true;
}

adsb_status_t adsbfi_parse(const char *text, size_t len, adsb_plane_t *out, size_t max, size_t *count)
{
    *count = 0;
    while (len > 0 && isspace((unsigned char)text[len - 1])) {
        len--;
    }
    if (len == 0 || text[len - 1] != '}') {   /* a reply cut off by a full buffer ends mid-way */
        return ADSB_BAD_JSON;
    }
    json_t root = json_parse(text, len);
    if (!json_present(root) || root.p[0] != '{') {
        return ADSB_BAD_JSON;
    }
    json_t ac = json_get(root, "ac");
    if (!json_present(ac)) {
        return ADSB_API_ERROR;
    }
    size_t n = json_len(ac);
    for (size_t i = 0; i < n; i++) {
        adsb_plane_t p;
        if (!read_plane(json_at(ac, i), &p)) {
            continue;
        }
        /* keep the nearest `max`, in order: insert, then drop the farthest */
        size_t at = *count;
        while (at > 0 && out[at - 1].f.dist_dnm > p.f.dist_dnm) {
            at--;
        }
        if (at >= max) {
            continue;
        }
        size_t last = *count < max ? *count : max - 1;
        for (size_t k = last; k > at; k--) {
            out[k] = out[k - 1];
        }
        out[at] = p;
        if (*count < max) {
            (*count)++;
        }
    }
    return ADSB_OK;
}
