#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "hal_sim.h"
#include "printer/printer_creds.h"

/* Tokens made up for the test: a header, a payload with the claim named, and a signature of arbitrary bytes. None of
 * them is, or was, a real token. */
#define SIG "AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8gISIjJCUmJygpKissLS4vMDEyMzQ1Njc4OTo7PD0-P0BBQkNERUZHSElKS0xNTk9QUVJTVFVWV1hZWltcXV5f"
#define HEAD "eyJhbGciOiJSUzI1NiIsInR5cCI6IkpXVCJ9"
#define TOK_UID_STR HEAD ".eyJ1aWQiOiIxMjM0NTY3ODkwIiwiZXhwIjoxODAwMDAwMDAwfQ." SIG     /* uid "1234567890", exp 1800000000 */
#define TOK_UID_NUM HEAD ".eyJ1aWQiOjQ0NTU2Njc3ODgsImV4cCI6MTgwMDAwMDAwMH0." SIG        /* uid 4455667788 as a number */
#define TOK_SUB HEAD ".eyJzdWIiOiJhYmMxMjMiLCJleHAiOjE4MDAwMDAwMDB9." SIG                /* sub "abc123" */
#define TOK_NO_USER HEAD ".eyJuYW1lIjoieCIsImV4cCI6MTgwMDAwMDAwMH0." SIG                /* no account claim */
#define TOK_ODD_USER HEAD ".eyJ1aWQiOiIxMiAzNCIsImV4cCI6MX0." SIG                        /* uid "12 34" */
#define TOK_NO_EXP HEAD ".eyJ1aWQiOiI5OSJ9." SIG                                          /* uid "99", no exp */

#define SERIAL "22E8AA000000001"

static hal_sim_kv_t kv;

static printer_creds_result_t make(printer_creds_t *c, const char *token, const char *serial, int region)
{
    return printer_creds_make(c, token, serial, region);
}

static void test_make_good(void)
{
    printer_creds_t c;
    assert(make(&c, TOK_UID_STR, SERIAL, PRINTER_REGION_GLOBAL) == PRINTER_CREDS_OK);
    assert(c.set && strcmp(c.user, "u_1234567890") == 0 && strcmp(c.serial, SERIAL) == 0);
    assert(strcmp(c.token, TOK_UID_STR) == 0 && c.region == PRINTER_REGION_GLOBAL && c.expires == 1800000000u);

    assert(make(&c, TOK_UID_NUM, SERIAL, PRINTER_REGION_CN) == PRINTER_CREDS_OK);   /* the account number as a JSON number */
    assert(strcmp(c.user, "u_4455667788") == 0 && c.region == PRINTER_REGION_CN);

    assert(make(&c, TOK_SUB, SERIAL, PRINTER_REGION_GLOBAL) == PRINTER_CREDS_OK);   /* another claim name */
    assert(strcmp(c.user, "u_abc123") == 0);

    assert(make(&c, TOK_NO_EXP, SERIAL, PRINTER_REGION_GLOBAL) == PRINTER_CREDS_OK);
    assert(c.expires == 0);
}

static void test_make_cleans_what_a_copy_brings(void)
{
    printer_creds_t c;
    char s[1400];
    snprintf(s, sizeof s, "  \n\"%s\"\r\n", TOK_UID_STR);
    assert(make(&c, s, SERIAL, 0) == PRINTER_CREDS_OK && strcmp(c.token, TOK_UID_STR) == 0);
    snprintf(s, sizeof s, "Bearer %s", TOK_UID_STR);
    assert(make(&c, s, SERIAL, 0) == PRINTER_CREDS_OK && strcmp(c.token, TOK_UID_STR) == 0);
    snprintf(s, sizeof s, "bearer   %s ", TOK_UID_STR);
    assert(make(&c, s, SERIAL, 0) == PRINTER_CREDS_OK && strcmp(c.token, TOK_UID_STR) == 0);
    /* the serial: any case, spaces around */
    assert(make(&c, TOK_UID_STR, " 22e8aa000000001\n", 0) == PRINTER_CREDS_OK && strcmp(c.serial, SERIAL) == 0);
}

static void test_make_refuses(void)
{
    printer_creds_t c = {.set = true};
    strcpy(c.serial, "KEEP");
    assert(make(&c, nullptr, SERIAL, 0) == PRINTER_CREDS_BAD_TOKEN);
    assert(make(&c, "", SERIAL, 0) == PRINTER_CREDS_BAD_TOKEN);
    assert(make(&c, "short.token.x", SERIAL, 0) == PRINTER_CREDS_BAD_TOKEN);
    /* cut off: the signature is missing */
    char cut[300];
    snprintf(cut, sizeof cut, "%.*s", (int)(strlen(TOK_UID_STR) - 130), TOK_UID_STR);
    assert(make(&c, cut, SERIAL, 0) == PRINTER_CREDS_BAD_TOKEN);
    /* a fourth part, a bad character, too long */
    char bad[1400];
    snprintf(bad, sizeof bad, "%s.extra", TOK_UID_STR);
    assert(make(&c, bad, SERIAL, 0) == PRINTER_CREDS_BAD_TOKEN);
    snprintf(bad, sizeof bad, "%s", TOK_UID_STR);
    bad[10] = '!';
    assert(make(&c, bad, SERIAL, 0) == PRINTER_CREDS_BAD_TOKEN);
    memset(bad, 'a', 1300);
    bad[1300] = '\0';
    assert(make(&c, bad, SERIAL, 0) == PRINTER_CREDS_BAD_TOKEN);
    /* a payload that is not JSON */
    assert(make(&c, "eyJhbGciOiJSUzI1NiJ9.bm90IGpzb24." SIG, SERIAL, 0) == PRINTER_CREDS_BAD_TOKEN);
    /* a token that names nobody, or somebody with odd characters, is accepted: the printer link asks Bambu who it is */
    printer_creds_t anon;
    assert(make(&anon, TOK_NO_USER, SERIAL, 0) == PRINTER_CREDS_OK && anon.user[0] == '\0');
    assert(make(&anon, TOK_ODD_USER, SERIAL, 0) == PRINTER_CREDS_OK && anon.user[0] == '\0');
    /* Bambu's current token: one opaque string, no dots, no claims (made up, not a real one) */
    static const char OPAQUE[] = "AQCx0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_-0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUV";
    assert(make(&anon, OPAQUE, SERIAL, 0) == PRINTER_CREDS_OK);
    assert(anon.set && anon.user[0] == '\0' && anon.expires == 0 && strcmp(anon.token, OPAQUE) == 0);
    assert(make(&anon, "AQCshort", SERIAL, 0) == PRINTER_CREDS_BAD_TOKEN);   /* cut off */
    /* the serial */
    printer_creds_t chosen_later;   /* no serial is fine: the printer link asks Bambu which printer the account has */
    assert(make(&chosen_later, TOK_UID_STR, "", 0) == PRINTER_CREDS_OK && chosen_later.serial[0] == '\0');
    assert(make(&chosen_later, TOK_UID_STR, nullptr, 0) == PRINTER_CREDS_OK && chosen_later.serial[0] == '\0');
    assert(make(&c, TOK_UID_STR, "22E8AA00000000", 0) == PRINTER_CREDS_BAD_SERIAL);      /* 14 */
    assert(make(&c, TOK_UID_STR, "22E8AA0000000012", 0) == PRINTER_CREDS_BAD_SERIAL);    /* 16 */
    assert(make(&c, TOK_UID_STR, "22E8AA00000000-", 0) == PRINTER_CREDS_BAD_SERIAL);
    assert(make(&c, TOK_UID_STR, "3DP-P2S-110", 0) == PRINTER_CREDS_BAD_SERIAL);         /* the name Studio shows */
    /* the region */
    assert(make(&c, TOK_UID_STR, SERIAL, 2) == PRINTER_CREDS_BAD_REGION);
    assert(make(&c, TOK_UID_STR, SERIAL, -1) == PRINTER_CREDS_BAD_REGION);
    assert(c.set && strcmp(c.serial, "KEEP") == 0);   /* none of them touched the output */
}

static void test_mask(void)
{
    char m[PRINTER_SERIAL_MASK_MAX];
    printer_serial_mask("22E8AA000000001", m);
    assert(strcmp(m, "22E8***0001") == 0);
    printer_serial_mask("", m);
    assert(m[0] == '\0');
    printer_serial_mask("SHORT", m);
    assert(m[0] == '\0');   /* too short to hide anything */
}

static void test_expiry(void)
{
    printer_creds_t c;
    assert(make(&c, TOK_UID_STR, SERIAL, 0) == PRINTER_CREDS_OK);
    assert(!printer_creds_expired(&c, 1799999999u));
    assert(printer_creds_expired(&c, 1800000000u));
    assert(printer_creds_expired(&c, 1900000000u));
    assert(!printer_creds_expired(&c, 0));   /* time not known yet: nothing is called expired */
    assert(make(&c, TOK_NO_EXP, SERIAL, 0) == PRINTER_CREDS_OK);
    assert(!printer_creds_expired(&c, 1900000000u));
    printer_creds_t none = {};
    assert(!printer_creds_expired(&none, 1900000000u));
}

static void test_store(void)
{
    hal_sim_kv_open(&kv, nullptr);
    printer_creds_t c, back;
    printer_creds_load(&kv.kv, &back);
    assert(!back.set);   /* nothing saved yet */

    assert(make(&c, TOK_UID_STR, SERIAL, PRINTER_REGION_CN) == PRINTER_CREDS_OK);
    assert(printer_creds_save(&kv.kv, &c));
    printer_creds_load(&kv.kv, &back);
    assert(back.set && strcmp(back.token, c.token) == 0 && strcmp(back.user, c.user) == 0);
    assert(strcmp(back.serial, SERIAL) == 0 && back.region == PRINTER_REGION_CN && back.expires == c.expires);

    /* the name, the day it was set up, and no serial yet */
    assert(make(&c, TOK_UID_STR, "", PRINTER_REGION_GLOBAL) == PRINTER_CREDS_OK);
    c.added = 1'700'000'000u;
    assert(printer_creds_save(&kv.kv, &c));
    printer_creds_load(&kv.kv, &back);
    assert(back.set && back.serial[0] == '\0' && back.name[0] == '\0' && back.added == 1'700'000'000u);
    snprintf(c.serial, sizeof c.serial, "%s", SERIAL);
    snprintf(c.name, sizeof c.name, "P2S");
    assert(printer_creds_save(&kv.kv, &c));
    printer_creds_load(&kv.kv, &back);
    assert(strcmp(back.serial, SERIAL) == 0 && strcmp(back.name, "P2S") == 0 && back.added == 1'700'000'000u);
    printer_creds_forget(&kv.kv);
    printer_creds_load(&kv.kv, &back);
    assert(!back.set);

    /* a token of the longest size crosses every chunk and comes back whole */
    char big[PRINTER_TOKEN_MAX + 1];
    size_t at = strlen(HEAD ".eyJ1aWQiOiIxMjM0NTY3ODkwIiwiZXhwIjoxODAwMDAwMDAwfQ.");
    memcpy(big, TOK_UID_STR, at);
    for (; at < PRINTER_TOKEN_MAX; at++) {
        big[at] = (char)('A' + at % 26);
    }
    big[at] = '\0';
    assert(strlen(big) == PRINTER_TOKEN_MAX);
    assert(make(&c, big, SERIAL, 0) == PRINTER_CREDS_OK);
    assert(printer_creds_save(&kv.kv, &c));
    printer_creds_load(&kv.kv, &back);
    assert(back.set && strcmp(back.token, big) == 0);

    /* a shorter token after a longer one leaves nothing of the old one */
    assert(make(&c, TOK_UID_STR, SERIAL, 0) == PRINTER_CREDS_OK);
    assert(printer_creds_save(&kv.kv, &c));
    printer_creds_load(&kv.kv, &back);
    assert(back.set && strcmp(back.token, TOK_UID_STR) == 0);

    /* an unset record is not saved */
    printer_creds_t none = {};
    assert(!printer_creds_save(&kv.kv, &none));

    /* forget wipes it, and the old text is not left behind under the keys */
    printer_creds_forget(&kv.kv);
    printer_creds_load(&kv.kv, &back);
    assert(!back.set && back.token[0] == '\0');
    char part[HAL_KV_STR_MAX];
    assert(kv.kv.get_str(kv.kv.ctx, "pr.t0", part, sizeof part) && part[0] == '\0');
    assert(kv.kv.get_str(kv.kv.ctx, "pr.t5", part, sizeof part) && part[0] == '\0');
}

static void test_damaged_store_reads_as_empty(void)
{
    hal_sim_kv_open(&kv, nullptr);
    printer_creds_t c, back;
    assert(make(&c, TOK_UID_STR, SERIAL, 0) == PRINTER_CREDS_OK);
    assert(printer_creds_save(&kv.kv, &c));
    assert(kv.kv.set_str(kv.kv.ctx, "pr.serial", "SHORT"));   /* a serial of the wrong length */
    printer_creds_load(&kv.kv, &back);
    assert(!back.set && back.token[0] == '\0');
    assert(printer_creds_save(&kv.kv, &c));
    assert(kv.kv.set_i32(kv.kv.ctx, "pr.n", 99));             /* more chunks than a token can have */
    printer_creds_load(&kv.kv, &back);
    assert(!back.set);
    assert(printer_creds_save(&kv.kv, &c));
    assert(kv.kv.set_i32(kv.kv.ctx, "pr.region", 7));
    printer_creds_load(&kv.kv, &back);
    assert(!back.set);
}

/* A lock that counts, around storage that checks it is held: a load can then never see half of a save. */
static int lock_depth, lock_takes;

static void spy_lock(void *ctx)
{
    (void)ctx;
    assert(lock_depth++ == 0);   /* the locks are not recursive */
    lock_takes++;
}

static void spy_unlock(void *ctx)
{
    (void)ctx;
    assert(--lock_depth == 0);
}

static hal_kv_t plain;
static bool spy_get_i32(void *ctx, const char *key, int32_t *out) { assert(lock_depth == 1); return plain.get_i32(ctx, key, out); }
static bool spy_set_i32(void *ctx, const char *key, int32_t v)    { assert(lock_depth == 1); return plain.set_i32(ctx, key, v); }
static bool spy_get_str(void *ctx, const char *key, char *out, size_t cap) { assert(lock_depth == 1); return plain.get_str(ctx, key, out, cap); }
static bool spy_set_str(void *ctx, const char *key, const char *v) { assert(lock_depth == 1); return plain.set_str(ctx, key, v); }

static void test_lock_and_revision(void)
{
    static const hal_lock_t lock = {.lock = spy_lock, .unlock = spy_unlock};
    hal_sim_kv_open(&kv, nullptr);
    plain = kv.kv;
    hal_kv_t spy = plain;
    spy.get_i32 = spy_get_i32;
    spy.set_i32 = spy_set_i32;
    spy.get_str = spy_get_str;
    spy.set_str = spy_set_str;
    printer_creds_set_lock(&lock);

    printer_creds_t c, back;
    assert(make(&c, TOK_UID_STR, SERIAL, 0) == PRINTER_CREDS_OK);
    unsigned rev = printer_creds_revision();
    assert(printer_creds_save(&spy, &c));
    assert(printer_creds_revision() != rev);
    printer_creds_load(&spy, &back);
    assert(back.set && back.revision == printer_creds_revision());

    /* what was found out about a sign-in is written back without counting as a change ... */
    rev = printer_creds_revision();
    snprintf(back.name, sizeof back.name, "P2S");
    assert(printer_creds_update(&spy, &back));
    assert(printer_creds_revision() == rev);

    /* ... but not once the owner removed it */
    printer_creds_forget(&spy);
    assert(printer_creds_revision() != rev);
    assert(!printer_creds_update(&spy, &back));
    printer_creds_load(&spy, &back);
    assert(!back.set);
    assert(lock_takes == 6 && lock_depth == 0);
    printer_creds_set_lock(nullptr);
}

int main(void)
{
    test_lock_and_revision();
    test_make_good();
    test_make_cleans_what_a_copy_brings();
    test_make_refuses();
    test_mask();
    test_expiry();
    test_store();
    test_damaged_store_reads_as_empty();
    printf("test_printer_creds OK\n");
    return 0;
}
