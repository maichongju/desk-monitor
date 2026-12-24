#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "hal_sim.h"
#include "system/pairing.h"

/* ---- fakes ---- */

static uint32_t g_now;
static uint32_t now_cb(void *ctx) { (void)ctx; return g_now; }
static const hal_clock_t CLOCK = {.now_ms = now_cb};

/* A random source that plays back a script of bytes, then a counting pattern. */
static uint8_t g_script[128];
static size_t  g_script_len, g_script_pos;
static bool    g_rng_fails;
static uint8_t g_pattern;

static void script(const uint8_t *b, size_t n)
{
    memcpy(g_script + g_script_len, b, n);
    g_script_len += n;
}

static bool fill_cb(void *ctx, void *buf, size_t len)
{
    (void)ctx;
    if (g_rng_fails) {
        return false;
    }
    uint8_t *o = buf;
    for (size_t i = 0; i < len; i++) {
        o[i] = g_script_pos < g_script_len ? g_script[g_script_pos++] : (uint8_t)(g_pattern += 37);
    }
    return true;
}
static const hal_random_t RNG = {.fill = fill_cb};

static hal_sim_kv_t kv;

static void fresh(pairing_t *p)
{
    g_now = 1000;
    g_script_len = g_script_pos = 0;
    g_rng_fails = false;
    hal_sim_kv_open(&kv, nullptr);
    pairing_init(p, &(pairing_cfg_t){.kv = &kv.kv, .clock = &CLOCK, .random = &RNG});
}

/* Scripts the bytes that make the code 123456 (0x0001E240 little endian). */
static void script_code_123456(void)
{
    static const uint8_t c[] = {0x40, 0xE2, 0x01, 0x00};
    script(c, sizeof c);
}

static void open_123456(pairing_t *p)
{
    script_code_123456();
    assert(pairing_open(p));
    assert(strcmp(pairing_code(p), "123456") == 0);
}

int main(void)
{
    pairing_t p;
    char      token[PAIRING_TOKEN_LEN + 1];

    /* Nothing is open or paired at first, and nothing can be redeemed. */
    fresh(&p);
    assert(!pairing_paired(&p) && !pairing_is_open(&p) && pairing_code(&p)[0] == '\0');
    assert(pairing_seconds_left(&p) == 0 && pairing_pc(&p)[0] == '\0');
    assert(pairing_redeem(&p, "123456", "BOX", token, sizeof token) == PAIRING_CLOSED);
    assert(!pairing_verify(&p, "00000000000000000000000000000000"));

    /* A value that would lean the digits is thrown away; the next one gives the code, zero padded when small. */
    {
        static const uint8_t reject[] = {0xFF, 0xFF, 0xFF, 0xFF};   /* 4294967295, above the limit */
        static const uint8_t small[] = {0x07, 0x00, 0x00, 0x00};
        script(reject, sizeof reject);
        script(small, sizeof small);
        assert(pairing_open(&p));
        assert(strcmp(pairing_code(&p), "000007") == 0);
    }

    /* The code window: 120 s, counted up to the second, closed at the end. */
    fresh(&p);
    open_123456(&p);
    assert(pairing_is_open(&p) && pairing_seconds_left(&p) == 120);
    g_now += 1;
    assert(pairing_seconds_left(&p) == 120);
    g_now += 118'000;   /* 118.001 s in */
    assert(pairing_seconds_left(&p) == 2);
    g_now += 999;       /* 119.000 s */
    assert(pairing_seconds_left(&p) == 1 && pairing_is_open(&p));
    g_now += 1000;      /* 120.000 s */
    assert(!pairing_is_open(&p) && pairing_seconds_left(&p) == 0 && pairing_code(&p)[0] == '\0');
    assert(p.ended == PAIRING_ENDED_TIME);
    assert(pairing_redeem(&p, "123456", "BOX", token, sizeof token) == PAIRING_CLOSED);

    /* Three wrong tries close the window, even for the right code afterwards. */
    fresh(&p);
    open_123456(&p);
    uint32_t rev = p.revision;
    assert(pairing_redeem(&p, "111111", "BOX", token, sizeof token) == PAIRING_WRONG);
    assert(p.revision != rev && pairing_is_open(&p));
    assert(pairing_redeem(&p, "12345", "BOX", token, sizeof token) == PAIRING_WRONG);       /* too short counts */
    assert(pairing_is_open(&p));
    assert(pairing_redeem(&p, "1234567", "BOX", token, sizeof token) == PAIRING_WRONG);     /* too long counts */
    assert(!pairing_is_open(&p) && p.ended == PAIRING_ENDED_TRIES);
    assert(pairing_redeem(&p, "123456", "BOX", token, sizeof token) == PAIRING_CLOSED);
    assert(!pairing_paired(&p));

    /* A right code on the third try still works. Reopening gives full tries again. */
    fresh(&p);
    open_123456(&p);
    assert(pairing_redeem(&p, "000000", "BOX", token, sizeof token) == PAIRING_WRONG);
    assert(pairing_redeem(&p, "000001", "BOX", token, sizeof token) == PAIRING_WRONG);
    script_code_123456();
    assert(pairing_open(&p));   /* a new window while one is open: new code, tries back to 3 */
    assert(pairing_redeem(&p, "000000", "BOX", token, sizeof token) == PAIRING_WRONG);
    assert(pairing_redeem(&p, "000001", "BOX", token, sizeof token) == PAIRING_WRONG);
    assert(pairing_is_open(&p));
    pairing_close(&p);
    assert(!pairing_is_open(&p) && p.ended == PAIRING_ENDED_CLOSED);

    /* The good path: a token comes back once, the window closes, the PC is paired and the token verifies. */
    fresh(&p);
    open_123456(&p);
    static const uint8_t tok_bytes[16] = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
                                          0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f};
    script(tok_bytes, sizeof tok_bytes);
    assert(pairing_redeem(&p, "123456", "OFFICE-PC", token, sizeof token) == PAIRING_OK);
    assert(strcmp(token, "000102030405060708090a0b0c0d0e0f") == 0);
    assert(!pairing_is_open(&p) && pairing_code(&p)[0] == '\0' && p.ended == PAIRING_ENDED_PAIRED);
    assert(pairing_paired(&p) && strcmp(pairing_pc(&p), "OFFICE-PC") == 0);
    assert(pairing_verify(&p, token));
    assert(!pairing_verify(&p, "000102030405060708090a0b0c0d0e0e"));   /* one digit off */
    assert(!pairing_verify(&p, ""));
    assert(!pairing_verify(&p, "0001020304050607"));                    /* wrong length */
    assert(strstr(p.hash, token) == nullptr);                           /* only a hash is kept */

    /* The pairing survives a restart (a new object on the same storage). */
    pairing_t again;
    pairing_init(&again, &(pairing_cfg_t){.kv = &kv.kv, .clock = &CLOCK, .random = &RNG});
    assert(pairing_paired(&again) && strcmp(pairing_pc(&again), "OFFICE-PC") == 0 && pairing_verify(&again, token));

    /* Pairing again replaces the token: the old one stops working. */
    char token2[PAIRING_TOKEN_LEN + 1];
    script_code_123456();
    assert(pairing_open(&p));
    assert(pairing_redeem(&p, "123456", "LAPTOP", token2, sizeof token2) == PAIRING_OK);
    assert(strcmp(token, token2) != 0);
    assert(!pairing_verify(&p, token) && pairing_verify(&p, token2) && strcmp(pairing_pc(&p), "LAPTOP") == 0);

    /* Forget removes it, and that also survives a restart. */
    rev = p.revision;
    pairing_forget(&p);
    assert(p.revision != rev && !pairing_paired(&p) && !pairing_verify(&p, token2) && pairing_pc(&p)[0] == '\0');
    pairing_init(&again, &(pairing_cfg_t){.kv = &kv.kv, .clock = &CLOCK, .random = &RNG});
    assert(!pairing_paired(&again) && !pairing_verify(&again, token2));

    /* A damaged stored hash means not paired. */
    fresh(&p);
    assert(kv.kv.set_str(kv.kv.ctx, "pair.hash", "not-a-hash"));
    pairing_init(&p, &(pairing_cfg_t){.kv = &kv.kv, .clock = &CLOCK, .random = &RNG});
    assert(!pairing_paired(&p));

    /* No random numbers: no window, and a good code cannot produce a token. */
    fresh(&p);
    g_rng_fails = true;
    assert(!pairing_open(&p) && !pairing_is_open(&p));
    g_rng_fails = false;
    open_123456(&p);
    g_rng_fails = true;
    assert(pairing_redeem(&p, "123456", "BOX", token, sizeof token) == PAIRING_CLOSED);
    assert(!pairing_paired(&p) && !pairing_is_open(&p));

    /* A small buffer is refused rather than overrun. */
    fresh(&p);
    open_123456(&p);
    char small[PAIRING_TOKEN_LEN];
    assert(pairing_redeem(&p, "123456", "BOX", small, sizeof small) == PAIRING_CLOSED);
    assert(!pairing_paired(&p));

    /* The PC name: control characters become spaces, a long name is cut to fit. */
    fresh(&p);
    open_123456(&p);
    assert(pairing_redeem(&p, "123456", "A\nB\tC", token, sizeof token) == PAIRING_OK);
    assert(strcmp(pairing_pc(&p), "A B C") == 0);
    pairing_init(&again, &(pairing_cfg_t){.kv = &kv.kv, .clock = &CLOCK, .random = &RNG});
    assert(strcmp(pairing_pc(&again), "A B C") == 0);
    open_123456(&p);   /* the script is spent, so this one comes from the counting pattern; read it back */
    char long_name[80];
    memset(long_name, 'x', sizeof long_name - 1);
    long_name[sizeof long_name - 1] = '\0';
    assert(pairing_redeem(&p, pairing_code(&p), long_name, token, sizeof token) == PAIRING_OK);
    assert(strlen(pairing_pc(&p)) == PAIRING_PC_MAX - 1);

    puts("pairing ok");
    return 0;
}
