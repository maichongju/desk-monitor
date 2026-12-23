/* The contract of hal_kv_t (hal.h) as a check that runs on any implementation: the in-memory store of the tests on the
 * PC, and the board's NVS in the measuring build. It uses keys that start with "zz." and leaves them behind. */
#ifndef KV_CONTRACT_H
#define KV_CONTRACT_H

#include <stdio.h>
#include <string.h>

#include "hal.h"

#define KV_EXPECT(c)                                                \
    do {                                                            \
        if (!(c)) {                                                 \
            printf("kv contract: line %d: %s\n", __LINE__, #c);     \
            failures++;                                             \
        }                                                           \
    } while (0)

/* The number of expectations that did not hold. */
static inline int kv_contract_check(const hal_kv_t *kv)
{
    int     failures = 0;
    int32_t n = 0;
    char    text[HAL_KV_STR_MAX], small[4], longest[HAL_KV_STR_MAX + 1];

    KV_EXPECT(!kv->get_i32(kv->ctx, "zz.none", &n));
    KV_EXPECT(!kv->get_str(kv->ctx, "zz.none", text, sizeof text));

    KV_EXPECT(kv->set_i32(kv->ctx, "zz.number", INT32_MIN));
    KV_EXPECT(kv->commit(kv->ctx));
    KV_EXPECT(kv->get_i32(kv->ctx, "zz.number", &n) && n == INT32_MIN);
    KV_EXPECT(!kv->get_str(kv->ctx, "zz.number", text, sizeof text));

    KV_EXPECT(kv->set_i32(kv->ctx, "zz.123456789012", 7));   /* HAL_KV_KEY_MAX characters */
    KV_EXPECT(kv->get_i32(kv->ctx, "zz.123456789012", &n) && n == 7);

    memset(longest, 'x', sizeof longest);
    longest[HAL_KV_STR_MAX - 1] = '\0';
    KV_EXPECT(kv->set_str(kv->ctx, "zz.text", longest));
    KV_EXPECT(kv->get_str(kv->ctx, "zz.text", text, sizeof text) && strcmp(text, longest) == 0);
    KV_EXPECT(kv->get_str(kv->ctx, "zz.text", small, sizeof small) && strcmp(small, "xxx") == 0);
    longest[HAL_KV_STR_MAX - 1] = 'x';
    longest[HAL_KV_STR_MAX] = '\0';
    KV_EXPECT(!kv->set_str(kv->ctx, "zz.text", longest));   /* one too long */
    KV_EXPECT(!kv->set_str(kv->ctx, "zz.text", "two\nlines"));
    KV_EXPECT(kv->get_str(kv->ctx, "zz.text", text, sizeof text) && strlen(text) == HAL_KV_STR_MAX - 1);
    KV_EXPECT(!kv->get_i32(kv->ctx, "zz.text", &n));

    KV_EXPECT(kv->set_str(kv->ctx, "zz.text", ""));
    KV_EXPECT(kv->get_str(kv->ctx, "zz.text", text, sizeof text) && text[0] == '\0');

    /* A key holds a number or text, never both. */
    KV_EXPECT(kv->set_i32(kv->ctx, "zz.text", 3));
    KV_EXPECT(kv->get_i32(kv->ctx, "zz.text", &n) && n == 3);
    KV_EXPECT(!kv->get_str(kv->ctx, "zz.text", text, sizeof text));
    KV_EXPECT(kv->set_str(kv->ctx, "zz.text", "back"));
    KV_EXPECT(!kv->get_i32(kv->ctx, "zz.text", &n));
    KV_EXPECT(kv->get_str(kv->ctx, "zz.text", text, sizeof text) && strcmp(text, "back") == 0);
    KV_EXPECT(kv->commit(kv->ctx));
    return failures;
}

#undef KV_EXPECT
#endif
