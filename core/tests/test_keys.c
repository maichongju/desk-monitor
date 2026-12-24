#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "keys.h"

static bool typed_by(keys_layer_t layer, char c)
{
    for (int i = 0; i < KEYS_PLACES; i++) {
        if (keys_char(layer, i) == c) {
            return true;
        }
    }
    return false;
}

int main(void)
{
    assert(KEYS_ROWS[0] + KEYS_ROWS[1] + KEYS_ROWS[2] == KEYS_PLACES);

    /* A Wi-Fi password may hold any printable ASCII character, so every one of them needs a key. */
    for (int c = ' '; c <= '~'; c++) {
        bool found = c == ' ' || c == KEYS_BEFORE_SPACE || c == KEYS_AFTER_SPACE || typed_by(KEYS_LETTERS, (char)c) ||
                     typed_by(KEYS_CAPITALS, (char)c) || typed_by(KEYS_SIGNS, (char)c) || typed_by(KEYS_MORE_SIGNS, (char)c);
        if (!found) {
            printf("no key types '%c'\n", c);
        }
        assert(found);
    }

    /* No layer has a gap before its last key, or the same key twice. */
    for (int layer = 0; layer < KEYS_LAYER_COUNT; layer++) {
        bool ended = false;
        for (int i = 0; i < KEYS_PLACES; i++) {
            char c = keys_char((keys_layer_t)layer, i);
            assert(c == '\0' || !ended);
            ended = c == '\0';
            for (int j = 0; j < i; j++) {
                assert(c == '\0' || keys_char((keys_layer_t)layer, j) != c);
            }
        }
    }

    /* The stock symbol keyboard: digits, then the signs it always had. */
    char stock[KEYS_PLACES + 1] = {};
    for (int i = 0; i < KEYS_PLACES; i++) {
        stock[i] = keys_char(KEYS_STOCK_SIGNS, i);
    }
    assert(strcmp(stock, "1234567890-'()&/:;+#@!?\"*=") == 0);

    assert(keys_char(KEYS_LETTERS, -1) == '\0' && keys_char(KEYS_LETTERS, KEYS_PLACES) == '\0');
    assert(keys_char(KEYS_LAYER_COUNT, 0) == '\0');
    printf("test_keys: ok\n");
    return 0;
}
