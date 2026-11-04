/* A place the weather is shown for. Manual only for now; the Auto lookup arrives with the location
 * provider. Pure C. */
#ifndef PLACE_H
#define PLACE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

constexpr int PLACE_NAME_MAX = 48;

typedef struct {
    char   name[PLACE_NAME_MAX];
    double latitude;    /* degrees north, -90..90 */
    double longitude;   /* degrees east, -180..180 */
} place_t;

/* A place with what the Settings page shows next to it ("Toronto, Ontario, Canada") and the country code
 * the Auto units and time format follow. Found from the network address, picked from a city search or
 * loaded from storage. Region and country may be empty. */
typedef struct {
    place_t place;
    char    region[PLACE_NAME_MAX];
    char    country[PLACE_NAME_MAX];
    char    country_code[3];   /* ISO 3166 alpha-2, "" when unknown */
} place_info_t;

/* Rewrites `s` in place with accented Latin letters as plain ones ("Sao Paulo", "Zurich", "Lodz") and
 * drops everything else outside ASCII, because the built-in fonts are Latin ASCII only. The text only
 * gets shorter or stays the same length. */
void place_fold_ascii(char *s);

/* "Toronto, Ontario, Canada": the name, then the region and country when present and not repeating the
 * part before. Writes whole parts only, so a long label is cut at a comma instead of mid-word. Returns the
 * length (0 for an empty place). */
size_t place_label(const place_info_t *p, char *buf, size_t cap);

/* The default place until the user picks another one. */
constexpr place_t PLACE_DEFAULT = {.name = "Toronto", .latitude = 43.7001, .longitude = -79.4163};

#ifdef __cplusplus
}
#endif
#endif
