/* What the keys of the on-screen keyboard type. Its three upper rows have ten, nine and seven keys, 26 places in all, and
 * change with the layer; the keys beside the space bar stay. Pure C, no LVGL. */
#ifndef KEYS_H
#define KEYS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum : uint8_t {
    KEYS_LETTERS,
    KEYS_CAPITALS,
    KEYS_SIGNS,          /* behind "?123", */
    KEYS_MORE_SIGNS,     /* and its second page */
    KEYS_STOCK_SIGNS,    /* of the keyboard for stock symbols, which has one page */
    KEYS_LAYER_COUNT
} keys_layer_t;

constexpr int KEYS_PLACES = 26;
constexpr int KEYS_ROWS[] = {10, 9, 7};

/* The keys either side of the space bar, for names, places and passwords. */
constexpr char KEYS_BEFORE_SPACE = ',';
constexpr char KEYS_AFTER_SPACE = '.';

/* What the key at `place` (0 to 25, row by row) types; '\0' where the layer has no key. */
[[nodiscard]] char keys_char(keys_layer_t layer, int place);

#ifdef __cplusplus
}
#endif
#endif
