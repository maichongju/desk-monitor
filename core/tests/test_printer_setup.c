#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "hal_sim.h"
#include "printer/printer_setup.h"

/* A made-up token (header, payload {"uid":"1234567890","exp":1800000000}, arbitrary signature); not a real one. */
#define TOKEN "eyJhbGciOiJSUzI1NiIsInR5cCI6IkpXVCJ9.eyJ1aWQiOiIxMjM0NTY3ODkwIiwiZXhwIjoxODAwMDAwMDAwfQ." \
              "AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8gISIjJCUmJygpKissLS4vMDEyMzQ1Njc4OTo7PD0-P0BBQkNERUZHSElKS0xNTk9QUVJTVFVWV1hZWltcXV5f"
#define SERIAL "22E8AA000000001"

static uint32_t g_now;
static uint32_t now_cb(void *ctx) { (void)ctx; return g_now; }
static const hal_clock_t CLOCK = {.now_ms = now_cb};

static bool g_rng_fails;
static bool fill_cb(void *ctx, void *buf, size_t len)
{
    (void)ctx;
    if (g_rng_fails) {
        return false;
    }
    static const uint8_t code_123456[4] = {0x40, 0xE2, 0x01, 0x00};   /* 0x0001E240 little endian */
    memcpy(buf, code_123456, len < 4 ? len : 4);
    return true;
}
static const hal_random_t RNG = {.fill = fill_cb};

static hal_sim_kv_t kv;

static void fresh(printer_setup_t *s)
{
    g_now = 1000;
    g_rng_fails = false;
    hal_sim_kv_open(&kv, nullptr);
    printer_setup_init(s, &(printer_setup_cfg_t){.kv = &kv.kv, .clock = &CLOCK, .random = &RNG});
}

static void test_window(void)
{
    printer_setup_t s;
    fresh(&s);
    assert(!printer_setup_is_open(&s) && printer_setup_code(&s)[0] == '\0' && printer_setup_seconds_left(&s) == 0);
    assert(printer_setup_submit(&s, "123456", TOKEN, SERIAL, 0) == PRINTER_SETUP_CLOSED);   /* never opened */

    assert(printer_setup_open(&s));
    assert(printer_setup_is_open(&s) && strcmp(printer_setup_code(&s), "123456") == 0);
    assert(printer_setup_seconds_left(&s) == 600);
    g_now += 90'500;
    assert(printer_setup_seconds_left(&s) == 510);   /* rounded up */
    g_now = 1000 + PRINTER_SETUP_WINDOW_MS - 1;
    assert(printer_setup_is_open(&s));
    g_now = 1000 + PRINTER_SETUP_WINDOW_MS;
    assert(!printer_setup_is_open(&s) && printer_setup_code(&s)[0] == '\0' && s.ended == PRINTER_SETUP_ENDED_TIME);
    assert(printer_setup_submit(&s, "123456", TOKEN, SERIAL, 0) == PRINTER_SETUP_CLOSED);   /* timed out */

    g_rng_fails = true;
    assert(!printer_setup_open(&s));   /* no random numbers: no window */
    assert(!printer_setup_is_open(&s));
    g_rng_fails = false;
    assert(printer_setup_open(&s));
    printer_setup_close(&s);
    assert(!printer_setup_is_open(&s) && s.ended == PRINTER_SETUP_ENDED_CLOSED);
}

static void test_good_setup_saves_and_closes(void)
{
    printer_setup_t s;
    fresh(&s);
    assert(!s.creds.set);
    assert(printer_setup_open(&s));
    uint32_t rev = s.revision;
    assert(printer_setup_submit(&s, "123456", TOKEN, SERIAL, PRINTER_REGION_CN) == PRINTER_SETUP_OK);
    assert(!printer_setup_is_open(&s) && s.revision != rev && s.ended == PRINTER_SETUP_ENDED_SAVED);
    assert(s.creds.set && strcmp(s.creds.serial, SERIAL) == 0 && s.creds.region == PRINTER_REGION_CN);
    assert(strcmp(s.creds.user, "u_1234567890") == 0);

    /* it survives a restart: a new setup object over the same storage sees the printer */
    printer_setup_t again;
    printer_setup_init(&again, &(printer_setup_cfg_t){.kv = &kv.kv, .clock = &CLOCK, .random = &RNG});
    assert(again.creds.set && strcmp(again.creds.token, TOKEN) == 0 && !printer_setup_is_open(&again));
    assert(printer_setup_submit(&again, "123456", TOKEN, SERIAL, 0) == PRINTER_SETUP_CLOSED);   /* the code was used up */
}

static void test_wrong_code_counts_and_closes(void)
{
    printer_setup_t s;
    fresh(&s);
    assert(printer_setup_open(&s));
    assert(printer_setup_submit(&s, "000000", TOKEN, SERIAL, 0) == PRINTER_SETUP_WRONG_CODE && s.tries_left == 2);
    assert(printer_setup_submit(&s, "12345", TOKEN, SERIAL, 0) == PRINTER_SETUP_WRONG_CODE && s.tries_left == 1);   /* short */
    assert(printer_setup_submit(&s, nullptr, TOKEN, SERIAL, 0) == PRINTER_SETUP_WRONG_CODE);   /* the third */
    assert(!printer_setup_is_open(&s) && s.ended == PRINTER_SETUP_ENDED_TRIES);                 /* closed by it */
    assert(printer_setup_submit(&s, "123456", TOKEN, SERIAL, 0) == PRINTER_SETUP_CLOSED);      /* even the right code is refused now */
    assert(!s.creds.set);

    assert(printer_setup_open(&s));   /* a new window starts with full tries and nothing saved */
    assert(s.tries_left == PRINTER_SETUP_TRIES);
    assert(printer_setup_submit(&s, "123456", TOKEN, SERIAL, 0) == PRINTER_SETUP_OK);
}

static void test_bad_input_does_not_use_tries_or_save(void)
{
    printer_setup_t s;
    fresh(&s);
    assert(printer_setup_open(&s));
    assert(printer_setup_submit(&s, "123456", "not a token", SERIAL, 0) == PRINTER_SETUP_BAD_TOKEN);
    assert(printer_setup_submit(&s, "123456", TOKEN, "SHORT", 0) == PRINTER_SETUP_BAD_SERIAL);
    assert(printer_setup_submit(&s, "123456", TOKEN, SERIAL, 5) == PRINTER_SETUP_BAD_REGION);
    assert(s.tries_left == PRINTER_SETUP_TRIES && printer_setup_is_open(&s) && !s.creds.set);   /* the right code is no try */
    /* the code is checked before the token: a wrong code with a bad token is a wrong code, nothing more */
    assert(printer_setup_submit(&s, "654321", "not a token", SERIAL, 0) == PRINTER_SETUP_WRONG_CODE);
    assert(printer_setup_submit(&s, "123456", TOKEN, SERIAL, 0) == PRINTER_SETUP_OK);
}

static void test_forget(void)
{
    printer_setup_t s;
    fresh(&s);
    assert(printer_setup_open(&s));
    assert(printer_setup_submit(&s, "123456", TOKEN, SERIAL, 0) == PRINTER_SETUP_OK);
    printer_setup_forget(&s);
    assert(!s.creds.set && s.creds.token[0] == '\0');
    printer_setup_t again;
    printer_setup_init(&again, &(printer_setup_cfg_t){.kv = &kv.kv, .clock = &CLOCK, .random = &RNG});
    assert(!again.creds.set);
}

int main(void)
{
    test_window();
    test_good_setup_saves_and_closes();
    test_wrong_code_counts_and_closes();
    test_bad_input_does_not_use_tries_or_save();
    test_forget();
    printf("test_printer_setup OK\n");
    return 0;
}
