#include "keys.h"

/* The last row of the second page of signs has five keys. */
static const char LAYERS[KEYS_LAYER_COUNT][KEYS_PLACES + 1] = {
    [KEYS_LETTERS]     = "qwertyuiopasdfghjklzxcvbnm",
    [KEYS_CAPITALS]    = "QWERTYUIOPASDFGHJKLZXCVBNM",
    [KEYS_SIGNS]       = "1234567890@#$%&-_+/*\"':;!?",
    [KEYS_MORE_SIGNS]  = "1234567890()[]{}<>=\\|^~`",
    [KEYS_STOCK_SIGNS] = "1234567890-'()&/:;+#@!?\"*=",
};

char keys_char(keys_layer_t layer, int place)
{
    return layer < KEYS_LAYER_COUNT && place >= 0 && place < KEYS_PLACES ? LAYERS[layer][place] : '\0';
}
