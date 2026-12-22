/* Simulator implementation of the platform layer. */
#ifndef HAL_SIM_H
#define HAL_SIM_H

#include "hal.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Holds everything the app stores together (settings, place, watchlist, pairing, Wi-Fi and the printer's sign-in in
 * chunks), with room to spare. */
#define HAL_SIM_KV_MAX 128

typedef struct {
    char    key[HAL_KV_KEY_MAX + 1];
    int32_t value;
    bool    is_str;
    char    str[HAL_KV_STR_MAX];
} hal_sim_entry_t;

typedef struct {
    hal_sim_entry_t entries[HAL_SIM_KV_MAX];
    int             count;
    char            path[260];   /* empty = memory only */
    bool            dirty;
    const hal_lock_t *lock;      /* set after hal_sim_kv_open() when a worker reads it too (printer sign-in); nullptr = one thread */
    hal_kv_t        kv;          /* hand this to the app */
} hal_sim_kv_t;

/* Opens a key-value store. `path` is a text file of `key=value` lines (text values as `key=s:text`)
 * read now and written on commit; NULL keeps everything in memory (used by tests). A missing or damaged file starts empty. */
void hal_sim_kv_open(hal_sim_kv_t *s, const char *path);

#ifdef __cplusplus
}
#endif
#endif
