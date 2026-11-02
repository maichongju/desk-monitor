/* A place the weather is shown for. Manual only for now; the Auto lookup arrives with the location
 * provider. Pure C. */
#ifndef PLACE_H
#define PLACE_H

#ifdef __cplusplus
extern "C" {
#endif

constexpr int PLACE_NAME_MAX = 48;

typedef struct {
    char   name[PLACE_NAME_MAX];
    double latitude;    /* degrees north, -90..90 */
    double longitude;   /* degrees east, -180..180 */
} place_t;

/* The default place until the user picks another one. */
constexpr place_t PLACE_DEFAULT = {.name = "Toronto", .latitude = 43.7001, .longitude = -79.4163};

#ifdef __cplusplus
}
#endif
#endif
