#include "printer/printer_creds.h"

#include <ctype.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/json.h"
#include "base/lockutil.h"

/* Storage keys (at most 15 characters). The token is split over pr.t0, pr.t1, ... of CHUNK characters each. */
#define KEY_CHUNKS "pr.n"
#define KEY_USER   "pr.user"
#define KEY_SERIAL "pr.serial"
#define KEY_REGION "pr.region"
#define KEY_EXPIRY "pr.exp"
#define KEY_NAME   "pr.name"
#define KEY_ADDED  "pr.at"

constexpr size_t CHUNK = HAL_KV_STR_MAX - 1;
constexpr size_t MAX_CHUNKS = (PRINTER_TOKEN_MAX + CHUNK - 1) / CHUNK;

static void chunk_key(size_t i, char out[HAL_KV_KEY_MAX + 1])
{
    snprintf(out, HAL_KV_KEY_MAX + 1, "pr.t%u", (unsigned)i);
}

/* ---- the token ---- */

static bool is_b64url(char c)
{
    return isalnum((unsigned char)c) || c == '-' || c == '_';
}

static int b64_value(char c)
{
    if (c >= 'A' && c <= 'Z') {
        return c - 'A';
    }
    if (c >= 'a' && c <= 'z') {
        return c - 'a' + 26;
    }
    if (c >= '0' && c <= '9') {
        return c - '0' + 52;
    }
    if (c == '-') {
        return 62;
    }
    if (c == '_') {
        return 63;
    }
    return -1;
}

/* Decodes unpadded base64url into `out` (terminated); false when it holds a bad character or does not fit. */
static bool b64url_decode(const char *in, size_t n, char *out, size_t cap)
{
    size_t o = 0;
    unsigned acc = 0;
    int bits = 0;
    for (size_t i = 0; i < n; i++) {
        int v = b64_value(in[i]);
        if (v < 0) {
            return false;
        }
        acc = (acc << 6) | (unsigned)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (o + 1 >= cap) {
                return false;
            }
            out[o++] = (char)((acc >> bits) & 0xFF);
        }
    }
    out[o] = '\0';
    return true;
}

/* The account number and the expiry from the token's middle part. */
static bool read_claims(const char *payload, size_t n, char user[PRINTER_USER_MAX], uint32_t *expires, bool *has_user)
{
    char json[600];
    if (n > 800 || !b64url_decode(payload, n, json, sizeof json)) {
        return false;
    }
    json_t obj = json_parse(json, strlen(json));
    if (!json_present(obj) || obj.p[0] != '{') {
        return false;
    }
    char   id[PRINTER_USER_MAX - 2] = "";
    double d;
    static const char *const KEYS[] = {"uid", "sub", "user_id"};   /* the names Bambu's tokens have been seen to use */
    for (size_t i = 0; i < sizeof KEYS / sizeof KEYS[0] && id[0] == '\0'; i++) {
        json_t v = json_get(obj, KEYS[i]);
        if (json_str(v, id, sizeof id)) {
            continue;
        }
        if (json_num(v, &d) && d >= 0 && d < 1e15) {
            snprintf(id, sizeof id, "%.0f", d);
        }
    }
    for (const char *p = id; *p; p++) {
        if (!isalnum((unsigned char)*p)) {
            id[0] = '\0';   /* an id with odd characters would not make a user name the broker knows */
            break;
        }
    }
    *has_user = id[0] != '\0';
    if (*has_user) {
        snprintf(user, PRINTER_USER_MAX, "u_%s", id);
    }
    *expires = json_num(json_get(obj, "exp"), &d) && d > 0 && d < 4e9 ? (uint32_t)d : 0;
    return true;
}

/* Cleans what a copy from the browser brings along; false when nothing is left or it is too long. */
static bool clean_token(const char *in, char out[PRINTER_TOKEN_MAX + 1])
{
    while (*in && isspace((unsigned char)*in)) {
        in++;
    }
    if (strncasecmp(in, "Bearer", 6) == 0 && isspace((unsigned char)in[6])) {
        in += 7;
        while (*in && isspace((unsigned char)*in)) {
            in++;
        }
    }
    if (*in == '"' || *in == '\'') {
        in++;
    }
    size_t n = strlen(in);
    while (n > 0 && (isspace((unsigned char)in[n - 1]) || in[n - 1] == '"' || in[n - 1] == '\'')) {
        n--;
    }
    if (n == 0 || n > PRINTER_TOKEN_MAX) {
        return false;
    }
    memcpy(out, in, n);
    out[n] = '\0';
    return true;
}

printer_creds_result_t printer_creds_make(printer_creds_t *out, const char *token, const char *serial, int region)
{
    if (region != PRINTER_REGION_GLOBAL && region != PRINTER_REGION_CN) {
        return PRINTER_CREDS_BAD_REGION;
    }
    printer_creds_t c = {};
    if (token == nullptr || !clean_token(token, c.token) || strlen(c.token) < PRINTER_TOKEN_MIN) {
        return PRINTER_CREDS_BAD_TOKEN;
    }
    for (const char *p = c.token; *p; p++) {
        if (*p != '.' && !is_b64url(*p)) {
            return PRINTER_CREDS_BAD_TOKEN;
        }
    }
    /* Two kinds of token. Bambu's current one is a single opaque string (about 150 characters) that says nothing about
     * whose it is, so `user` stays empty and the printer link asks Bambu for the account number. An older kind is a JWT,
     * header.payload.signature, whose middle part may carry the account number and the expiry. */
    const char *dot1 = strchr(c.token, '.');
    if (dot1 != nullptr) {
        const char *dot2 = strchr(dot1 + 1, '.');
        if (dot2 == nullptr || strchr(dot2 + 1, '.') != nullptr || dot1 == c.token || dot2 == dot1 + 1 || dot2[1] == '\0') {
            return PRINTER_CREDS_BAD_TOKEN;
        }
        bool has_user = false;
        if (!read_claims(dot1 + 1, (size_t)(dot2 - dot1 - 1), c.user, &c.expires, &has_user)) {
            return PRINTER_CREDS_BAD_TOKEN;
        }
    }

    size_t n = serial != nullptr ? strlen(serial) : 0;
    while (n > 0 && isspace((unsigned char)serial[n - 1])) {
        n--;
    }
    while (serial != nullptr && n > 0 && isspace((unsigned char)*serial)) {
        serial++;
        n--;
    }
    if (n != 0) {   /* empty is allowed: the printer is chosen later */
        if (n != PRINTER_SERIAL_LEN) {
            return PRINTER_CREDS_BAD_SERIAL;
        }
        for (size_t i = 0; i < n; i++) {
            if (!isalnum((unsigned char)serial[i])) {
                return PRINTER_CREDS_BAD_SERIAL;
            }
            c.serial[i] = (char)toupper((unsigned char)serial[i]);
        }
        c.serial[n] = '\0';
    }
    c.region = (printer_region_t)region;
    c.set = true;
    *out = c;
    return PRINTER_CREDS_OK;
}

void printer_serial_mask(const char *serial, char out[PRINTER_SERIAL_MASK_MAX])
{
    size_t n = strlen(serial);
    if (n < 9) {
        out[0] = '\0';
        return;
    }
    snprintf(out, PRINTER_SERIAL_MASK_MAX, "%.4s***%s", serial, serial + n - 4);
}

bool printer_creds_expired(const printer_creds_t *c, uint32_t wall_s)
{
    return c->set && c->expires != 0 && wall_s != 0 && wall_s >= c->expires;
}

/* ---- storage ---- */

static const hal_lock_t *creds_lock;
static atomic_uint creds_revision;

void printer_creds_set_lock(const hal_lock_t *lock)
{
    creds_lock = lock;
}

unsigned printer_creds_revision(void)
{
    return atomic_load(&creds_revision);
}

/* The lock is held. */
static void load(hal_kv_t *kv, printer_creds_t *out)
{
    int32_t chunks = 0, region = 0, expiry = 0;
    if (!kv->get_i32(kv->ctx, KEY_CHUNKS, &chunks) || chunks <= 0 || (size_t)chunks > MAX_CHUNKS) {
        return;
    }
    size_t len = 0;
    for (int32_t i = 0; i < chunks; i++) {
        char key[HAL_KV_KEY_MAX + 1], part[HAL_KV_STR_MAX];
        chunk_key((size_t)i, key);
        if (!kv->get_str(kv->ctx, key, part, sizeof part) || len + strlen(part) > PRINTER_TOKEN_MAX) {
            return;
        }
        size_t n = strlen(part);
        memcpy(out->token + len, part, n);
        len += n;
    }
    out->token[len] = '\0';
    if (!kv->get_str(kv->ctx, KEY_USER, out->user, sizeof out->user) ||
        !kv->get_str(kv->ctx, KEY_SERIAL, out->serial, sizeof out->serial) ||
        (out->serial[0] != '\0' && strlen(out->serial) != PRINTER_SERIAL_LEN) ||
        !kv->get_i32(kv->ctx, KEY_REGION, &region) || (region != PRINTER_REGION_GLOBAL && region != PRINTER_REGION_CN) ||
        len < PRINTER_TOKEN_MIN) {
        *out = (printer_creds_t){.revision = out->revision};   /* damaged: as if nothing were saved */
        return;
    }
    if (kv->get_i32(kv->ctx, KEY_EXPIRY, &expiry)) {
        out->expires = (uint32_t)expiry;
    }
    int32_t added = 0;
    if (kv->get_i32(kv->ctx, KEY_ADDED, &added)) {
        out->added = (uint32_t)added;
    }
    (void)kv->get_str(kv->ctx, KEY_NAME, out->name, sizeof out->name);   /* optional */
    out->region = (printer_region_t)region;
    out->set = true;
}

void printer_creds_load(hal_kv_t *kv, printer_creds_t *out)
{
    lock_take(creds_lock);
    *out = (printer_creds_t){.revision = printer_creds_revision()};
    load(kv, out);
    lock_give(creds_lock);
}

/* The lock is held. */
static bool write_creds(hal_kv_t *kv, const printer_creds_t *c)
{
    if (!c->set) {
        return false;
    }
    size_t len = strlen(c->token);
    size_t chunks = (len + CHUNK - 1) / CHUNK;
    if (chunks == 0 || chunks > MAX_CHUNKS) {
        return false;
    }
    bool ok = true;
    for (size_t i = 0; i < chunks; i++) {
        char key[HAL_KV_KEY_MAX + 1], part[HAL_KV_STR_MAX];
        size_t n = len - i * CHUNK < CHUNK ? len - i * CHUNK : CHUNK;
        memcpy(part, c->token + i * CHUNK, n);
        part[n] = '\0';
        chunk_key(i, key);
        ok = kv->set_str(kv->ctx, key, part) && ok;
    }
    ok = kv->set_str(kv->ctx, KEY_USER, c->user) && ok;
    ok = kv->set_str(kv->ctx, KEY_SERIAL, c->serial) && ok;
    ok = kv->set_i32(kv->ctx, KEY_REGION, (int32_t)c->region) && ok;
    ok = kv->set_i32(kv->ctx, KEY_EXPIRY, (int32_t)c->expires) && ok;
    ok = kv->set_i32(kv->ctx, KEY_ADDED, (int32_t)c->added) && ok;
    ok = kv->set_str(kv->ctx, KEY_NAME, c->name) && ok;
    ok = kv->set_i32(kv->ctx, KEY_CHUNKS, (int32_t)chunks) && ok;   /* last: a save cut short leaves the old state */
    return kv->commit(kv->ctx) && ok;
}

bool printer_creds_save(hal_kv_t *kv, const printer_creds_t *c)
{
    if (!c->set) {
        return false;
    }
    lock_take(creds_lock);
    bool ok = write_creds(kv, c);
    atomic_fetch_add(&creds_revision, 1);   /* also after a failed write: the storage may hold part of it */
    lock_give(creds_lock);
    return ok;
}

bool printer_creds_update(hal_kv_t *kv, const printer_creds_t *c)
{
    lock_take(creds_lock);
    bool ok = c->revision == printer_creds_revision() && write_creds(kv, c);
    lock_give(creds_lock);
    return ok;
}

void printer_creds_forget(hal_kv_t *kv)
{
    lock_take(creds_lock);
    for (size_t i = 0; i < MAX_CHUNKS; i++) {
        char key[HAL_KV_KEY_MAX + 1];
        chunk_key(i, key);
        (void)kv->set_str(kv->ctx, key, "");   /* the text is overwritten, not just unlinked */
    }
    (void)kv->set_str(kv->ctx, KEY_USER, "");
    (void)kv->set_str(kv->ctx, KEY_SERIAL, "");
    (void)kv->set_i32(kv->ctx, KEY_EXPIRY, 0);
    (void)kv->set_i32(kv->ctx, KEY_ADDED, 0);
    (void)kv->set_str(kv->ctx, KEY_NAME, "");
    (void)kv->set_i32(kv->ctx, KEY_CHUNKS, 0);
    (void)kv->commit(kv->ctx);
    atomic_fetch_add(&creds_revision, 1);
    lock_give(creds_lock);
}
