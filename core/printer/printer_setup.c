#define LOG_TAG "printer"

#include "printer/printer_setup.h"

#include <stdio.h>
#include <string.h>

#include "base/logger.h"

static uint32_t now_ms(const printer_setup_t *s)
{
    return s->cfg.clock->now_ms(s->cfg.clock->ctx);
}

/* Compares in time that does not depend on where the first difference is. */
static bool same(const char *a, const char *b, size_t n)
{
    unsigned diff = 0;
    for (size_t i = 0; i < n; i++) {
        diff |= (unsigned char)a[i] ^ (unsigned char)b[i];
    }
    return diff == 0;
}

void printer_setup_init(printer_setup_t *s, const printer_setup_cfg_t *cfg)
{
    *s = (printer_setup_t){.cfg = *cfg};
    printer_creds_load(cfg->kv, &s->creds);
}

/* A random number below 10^6, without the lean towards small values that a plain remainder would give. */
static bool random_code(const hal_random_t *rng, char out[PRINTER_SETUP_CODE_LEN + 1])
{
    constexpr uint32_t LIMIT = 4'294'000'000u;   /* the largest multiple of 10^6 below 2^32 */
    for (int attempt = 0; attempt < 8; attempt++) {
        uint8_t b[4];
        if (!rng->fill(rng->ctx, b, sizeof b)) {
            return false;
        }
        uint32_t v = (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
        if (v < LIMIT) {
            snprintf(out, PRINTER_SETUP_CODE_LEN + 1, "%06u", (unsigned)(v % 1'000'000u));
            return true;
        }
    }
    return false;
}

bool printer_setup_open(printer_setup_t *s)
{
    char code[PRINTER_SETUP_CODE_LEN + 1];
    if (!random_code(s->cfg.random, code)) {
        return false;
    }
    memcpy(s->code, code, sizeof s->code);
    s->open = true;
    s->opened_ms = now_ms(s);
    s->tries_left = PRINTER_SETUP_TRIES;
    s->ended = PRINTER_SETUP_ENDED_CLOSED;
    s->revision++;
    LOG_I("printer setup window open for %u s", (unsigned)(PRINTER_SETUP_WINDOW_MS / 1000));   /* the code is never logged */
    return true;
}

void printer_setup_close(printer_setup_t *s)
{
    if (s->open) {
        s->open = false;
        s->code[0] = '\0';
        s->revision++;
    }
}

bool printer_setup_is_open(printer_setup_t *s)
{
    if (s->open && now_ms(s) - s->opened_ms >= PRINTER_SETUP_WINDOW_MS) {
        printer_setup_close(s);
        s->ended = PRINTER_SETUP_ENDED_TIME;
    }
    return s->open;
}

uint32_t printer_setup_seconds_left(printer_setup_t *s)
{
    if (!printer_setup_is_open(s)) {
        return 0;
    }
    uint32_t left = PRINTER_SETUP_WINDOW_MS - (now_ms(s) - s->opened_ms);
    return (left + 999) / 1000;
}

const char *printer_setup_code(printer_setup_t *s)
{
    return printer_setup_is_open(s) ? s->code : "";
}

printer_setup_result_t printer_setup_submit(printer_setup_t *s, const char *code, const char *token, const char *serial,
                                            int region)
{
    if (!printer_setup_is_open(s)) {
        return PRINTER_SETUP_CLOSED;
    }
    if (code == nullptr || strlen(code) != PRINTER_SETUP_CODE_LEN || !same(code, s->code, PRINTER_SETUP_CODE_LEN)) {
        if (--s->tries_left <= 0) {
            LOG_W("printer setup closed: too many wrong codes");
            printer_setup_close(s);
            s->ended = PRINTER_SETUP_ENDED_TRIES;
        } else {
            s->revision++;
        }
        return PRINTER_SETUP_WRONG_CODE;
    }
    printer_creds_t c;
    switch (printer_creds_make(&c, token, serial, region)) {
    case PRINTER_CREDS_OK:         break;
    case PRINTER_CREDS_BAD_TOKEN:  return PRINTER_SETUP_BAD_TOKEN;
    case PRINTER_CREDS_BAD_SERIAL: return PRINTER_SETUP_BAD_SERIAL;
    case PRINTER_CREDS_BAD_REGION: return PRINTER_SETUP_BAD_REGION;
    }
    int64_t wall = s->cfg.clock->unix_s != nullptr ? s->cfg.clock->unix_s(s->cfg.clock->ctx) : 0;
    c.added = wall > 0 && wall < 4'000'000'000 ? (uint32_t)wall : 0;   /* the day it was set up, for the Settings row */
    if (!printer_creds_save(s->cfg.kv, &c)) {
        LOG_E("cannot save the printer");
        return PRINTER_SETUP_NOT_SAVED;
    }
    s->creds = c;
    printer_setup_close(s);
    s->ended = PRINTER_SETUP_ENDED_SAVED;
    s->revision++;
    LOG_I("printer set up");
    return PRINTER_SETUP_OK;
}

void printer_setup_refresh(printer_setup_t *s)
{
    printer_creds_t c;
    printer_creds_load(s->cfg.kv, &c);
    if (c.set != s->creds.set || strcmp(c.serial, s->creds.serial) != 0 || strcmp(c.name, s->creds.name) != 0) {
        s->revision++;
    }
    s->creds = c;
    memset(&c, 0, sizeof c);
}

void printer_setup_forget(printer_setup_t *s)
{
    printer_creds_forget(s->cfg.kv);
    s->creds = (printer_creds_t){};
    s->revision++;
}
