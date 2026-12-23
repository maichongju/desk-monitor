#define LOG_TAG "pair"

#include "system/pairing.h"

#include <stdio.h>
#include <string.h>

#include "base/logger.h"
#include "base/sha256.h"

#define KEY_HASH "pair.hash"
#define KEY_PC   "pair.pc"

constexpr size_t HASH_BYTES = PAIRING_TOKEN_LEN / 2;   /* the hash is cut to the token's own 128 bits */

static uint32_t now_ms(const pairing_t *p)
{
    return p->cfg.clock->now_ms(p->cfg.clock->ctx);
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

static void to_hex(const uint8_t *in, size_t n, char *out)
{
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) {
        out[2 * i] = digits[in[i] >> 4];
        out[2 * i + 1] = digits[in[i] & 15];
    }
    out[2 * n] = '\0';
}

/* The stored form of a token: SHA-256 of its text, first 16 bytes, in hex. */
static void hash_of(const char *token, char out[PAIRING_TOKEN_LEN + 1])
{
    uint8_t d[SHA256_LEN];
    sha256(token, strlen(token), d);
    to_hex(d, HASH_BYTES, out);
}

static void save(pairing_t *p)
{
    (void)p->cfg.kv->set_str(p->cfg.kv->ctx, KEY_HASH, p->hash);
    (void)p->cfg.kv->set_str(p->cfg.kv->ctx, KEY_PC, p->pc);
    (void)p->cfg.kv->commit(p->cfg.kv->ctx);
}

void pairing_init(pairing_t *p, const pairing_cfg_t *cfg)
{
    *p = (pairing_t){.cfg = *cfg};
    const hal_kv_t *kv = cfg->kv;
    if (!kv->get_str(kv->ctx, KEY_HASH, p->hash, sizeof p->hash) || strlen(p->hash) != PAIRING_TOKEN_LEN) {
        p->hash[0] = '\0';   /* nothing stored, or damaged: not paired */
        return;
    }
    if (!kv->get_str(kv->ctx, KEY_PC, p->pc, sizeof p->pc)) {
        p->pc[0] = '\0';
    }
}

/* A random number below 10^6, without the lean towards small values that a plain remainder would give. */
static bool random_code(const hal_random_t *rng, char out[PAIRING_CODE_LEN + 1])
{
    constexpr uint32_t LIMIT = 4'294'000'000u;   /* the largest multiple of 10^6 below 2^32 */
    for (int attempt = 0; attempt < 8; attempt++) {
        uint8_t b[4];
        if (!rng->fill(rng->ctx, b, sizeof b)) {
            return false;
        }
        uint32_t v = (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
        if (v < LIMIT) {
            snprintf(out, PAIRING_CODE_LEN + 1, "%06u", (unsigned)(v % 1'000'000u));
            return true;
        }
    }
    return false;
}

bool pairing_open(pairing_t *p)
{
    char code[PAIRING_CODE_LEN + 1];
    if (!random_code(p->cfg.random, code)) {
        return false;
    }
    memcpy(p->code, code, sizeof p->code);
    p->open = true;
    p->opened_ms = now_ms(p);
    p->tries_left = PAIRING_TRIES;
    p->revision++;
    LOG_I("pairing window open for %u s", (unsigned)(PAIRING_WINDOW_MS / 1000));   /* the code itself is never logged */
    return true;
}

static void end(pairing_t *p, pairing_ended_t why)
{
    if (p->open) {
        p->open = false;
        p->ended = why;
        p->code[0] = '\0';
        p->revision++;
    }
}

void pairing_close(pairing_t *p)
{
    end(p, PAIRING_ENDED_CLOSED);
}

bool pairing_is_open(pairing_t *p)
{
    if (p->open && now_ms(p) - p->opened_ms >= PAIRING_WINDOW_MS) {
        end(p, PAIRING_ENDED_TIME);
    }
    return p->open;
}

uint32_t pairing_seconds_left(pairing_t *p)
{
    if (!pairing_is_open(p)) {
        return 0;
    }
    uint32_t left = PAIRING_WINDOW_MS - (now_ms(p) - p->opened_ms);
    return (left + 999) / 1000;
}

const char *pairing_code(pairing_t *p)
{
    return pairing_is_open(p) ? p->code : "";
}

pairing_result_t pairing_redeem(void *self, const char *code, const char *pc, char *token, size_t cap)
{
    pairing_t *p = self;
    if (!pairing_is_open(p)) {
        return PAIRING_CLOSED;
    }
    if (strlen(code) != PAIRING_CODE_LEN || !same(code, p->code, PAIRING_CODE_LEN)) {
        if (--p->tries_left <= 0) {
            LOG_W("wrong pairing code; no tries left, window closed");
            end(p, PAIRING_ENDED_TRIES);
        } else {
            LOG_W("wrong pairing code, %d tries left", p->tries_left);
        }
        p->revision++;
        return PAIRING_WRONG;
    }

    uint8_t raw[HASH_BYTES];
    if (cap < PAIRING_TOKEN_LEN + 1 || !p->cfg.random->fill(p->cfg.random->ctx, raw, sizeof raw)) {
        pairing_close(p);
        return PAIRING_CLOSED;
    }
    to_hex(raw, sizeof raw, token);
    hash_of(token, p->hash);

    /* The name is only shown on the screen; control characters would break the stored line. */
    snprintf(p->pc, sizeof p->pc, "%s", pc);
    for (char *c = p->pc; *c != '\0'; c++) {
        if ((unsigned char)*c < 0x20) {
            *c = ' ';
        }
    }
    save(p);
    end(p, PAIRING_ENDED_PAIRED);
    p->revision++;
    LOG_I("paired with a PC");   /* its name stays out of the log */
    return PAIRING_OK;
}

bool pairing_verify(void *self, const char *token)
{
    const pairing_t *p = self;
    if (p->hash[0] == '\0' || strlen(token) != PAIRING_TOKEN_LEN) {
        return false;
    }
    char h[PAIRING_TOKEN_LEN + 1];
    hash_of(token, h);
    return same(h, p->hash, PAIRING_TOKEN_LEN);
}

bool pairing_paired(const pairing_t *p)
{
    return p->hash[0] != '\0';
}

const char *pairing_pc(const pairing_t *p)
{
    return p->hash[0] != '\0' ? p->pc : "";
}

void pairing_forget(pairing_t *p)
{
    p->hash[0] = '\0';
    p->pc[0] = '\0';
    save(p);
    p->revision++;
    LOG_I("pairing removed");
}
