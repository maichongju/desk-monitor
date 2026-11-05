/* What a paired PC agent may read and change: every setting except secrets, as JSON, with one function to write the
 * state and one to apply a patch. It knows nothing about sockets or the protocol's envelope (pclink.c adds those), so
 * it is tested on the PC. Pure C.
 *
 * The settings are the flat dotted keys of settings.c (every integer key), plus
 *   "st.list"   the stocks watchlist, an array of symbols
 *   "loc.place" the place the weather is for: {"name","region","country","country_code","lat","lon"}
 * Secrets (the Wi-Fi password, API keys) are not here, and there is no way to ask for them. */
#ifndef SETTINGS_API_H
#define SETTINGS_API_H

#include <stddef.h>
#include <stdint.h>

#include "base/json.h"
#include "settings.h"
#include "stocks/stocks.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The state never needs more than this, even with the longest place names. */
constexpr size_t SETTINGS_API_STATE_MAX = 3584;

/* Writes the whole state:
 *   {"t":"<type>","proto":1,"version":"..","settings":{"disp.bright":80,...,"st.list":[..],"loc.place":{..}},
 *    "limits":{"disp.bright":{"min":5,"max":100,"def":80},...,"st.list":{"max":8}}}
 * `type` is the message type to put first, or nullptr for none. "loc.place" is absent while no place is saved: a
 * missing value is absent, never made up. Returns the length, or 0 when `cap` is too small (use
 * SETTINGS_API_STATE_MAX). */
size_t settings_api_state(const settings_t *s, const char *type, char *out, size_t cap);

typedef enum : uint8_t {
    SETTINGS_PATCH_OK,
    SETTINGS_PATCH_BAD_JSON,    /* not a JSON object */
    SETTINGS_PATCH_EMPTY,       /* an object with nothing in it */
    SETTINGS_PATCH_BAD_VALUE    /* a key is unknown, repeated, or its value is not allowed; see `bad` */
} settings_patch_result_t;

/* Applies `body`, an object of settings. All or nothing: every member is checked first, and if any is unknown,
 * repeated or has a value outside what the touch screen could set, nothing changes. Integer keys must be whole
 * numbers inside their range (no true or false, no strings). On SETTINGS_PATCH_BAD_VALUE, `bad` (when not
 * nullptr) receives the offending names as the inside of a JSON array, for example `"disp.bright","u.foo"`. */
settings_patch_result_t settings_api_patch(settings_t *s, const char *body, size_t len, uint32_t now_ms, char *bad,
                                           size_t bad_cap);

/* A watchlist: an array of valid, distinct symbols, at most STOCKS_MAX. Strict on purpose: the caller is told about a
 * mistake instead of having symbols dropped without a word. Shared with the web API. */
bool settings_api_read_list(json_t v, char syms[STOCKS_MAX][STOCK_SYMBOL_MAX], size_t *count);

#ifdef __cplusplus
}
#endif
#endif
