#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "hal_sim.h"
#include "printer/printer_setup_api.h"

/* A made-up token (header, payload {"uid":"1234567890","exp":1800000000}, arbitrary signature); not a real one. */
#define TOKEN "eyJhbGciOiJSUzI1NiIsInR5cCI6IkpXVCJ9.eyJ1aWQiOiIxMjM0NTY3ODkwIiwiZXhwIjoxODAwMDAwMDAwfQ." \
              "AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8gISIjJCUmJygpKissLS4vMDEyMzQ1Njc4OTo7PD0-P0BBQkNERUZHSElKS0xNTk9QUVJTVFVWV1hZWltcXV5f"

static uint32_t g_now = 1000;
static uint32_t now_cb(void *ctx) { (void)ctx; return g_now; }
static const hal_clock_t CLOCK = {.now_ms = now_cb};
static bool fill_cb(void *ctx, void *buf, size_t len)
{
    (void)ctx;
    static const uint8_t code_123456[4] = {0x40, 0xE2, 0x01, 0x00};
    memcpy(buf, code_123456, len < 4 ? len : 4);
    return true;
}
static const hal_random_t RNG = {.fill = fill_cb};

static hal_sim_kv_t kv;
static printer_setup_t s;
static char out[256];

static void fresh(void)
{
    g_now = 1000;
    hal_sim_kv_open(&kv, nullptr);
    printer_setup_init(&s, &(printer_setup_cfg_t){.kv = &kv.kv, .clock = &CLOCK, .random = &RNG});
}

static int call(const char *method, const char *path, const char *body)
{
    memset(out, 'x', sizeof out);
    return printer_setup_api_handle(&s, method, path, body, body ? strlen(body) : 0, out, sizeof out);
}

static int post(const char *code, const char *token, const char *serial, const char *region)
{
    static char body[2000];
    snprintf(body, sizeof body, "{\"code\":\"%s\",\"token\":\"%s\",\"serial\":\"%s\",\"region\":\"%s\"}", code, token, serial, region);
    return call("POST", "/api/printer/setup", body);
}

static void test_status(void)
{
    fresh();
    assert(call("GET", "/api/printer/status", nullptr) == 200);
    assert(strcmp(out, "{\"set\":false,\"open\":false,\"serial\":\"\",\"name\":\"\",\"region\":\"global\",\"expires\":0,\"added\":0}") == 0);
    assert(printer_setup_open(&s));
    assert(call("GET", "/api/printer/status?x=1", nullptr) == 200 && strstr(out, "\"open\":true") != nullptr);
    assert(strstr(out, "123456") == nullptr);   /* the code is never in the status */
    assert(post("123456", TOKEN, "22e8aa000000001", "cn") == 200 && strcmp(out, "{\"ok\":true}") == 0);
    assert(call("GET", "/api/printer/status", nullptr) == 200);
    assert(strstr(out, "\"set\":true") != nullptr && strstr(out, "\"serial\":\"22E8***0001\"") != nullptr);   /* the middle is hidden */
    assert(strstr(out, "\"region\":\"cn\"") != nullptr && strstr(out, "\"expires\":1800000000") != nullptr);
    /* neither the token nor the user id nor the full serial ever appears */
    assert(strstr(out, "eyJ") == nullptr && strstr(out, "u_") == nullptr && strstr(out, "22E8AA000000001") == nullptr);
}

static void test_setup_errors(void)
{
    fresh();
    assert(post("123456", TOKEN, "22E8AA000000001", "global") == 403 && strcmp(out, "{\"error\":\"closed\"}") == 0);
    assert(printer_setup_open(&s));
    assert(post("111111", TOKEN, "22E8AA000000001", "global") == 403);
    assert(strcmp(out, "{\"error\":\"wrong_code\",\"tries_left\":2}") == 0);
    assert(post("123456", "nonsense", "22E8AA000000001", "global") == 400 && strcmp(out, "{\"error\":\"bad_token\"}") == 0);
    assert(post("123456", TOKEN, "123", "global") == 400 && strcmp(out, "{\"error\":\"bad_serial\"}") == 0);
    assert(post("123456", TOKEN, "22E8AA000000001", "mars") == 400 && strcmp(out, "{\"error\":\"bad_region\"}") == 0);
    assert(call("POST", "/api/printer/setup", "{\"code\":\"123456\",\"serial\":\"22E8AA000000001\"}") == 400);   /* no token */
    assert(strcmp(out, "{\"error\":\"bad_token\"}") == 0);
    assert(call("POST", "/api/printer/setup", "{\"code\":123456,\"token\":\"x\"}") == 403);   /* a number is not the code */
    assert(call("POST", "/api/printer/setup", "not json") == 400 && strcmp(out, "{\"error\":\"bad_json\"}") == 0);
    assert(call("POST", "/api/printer/setup", "") == 400);
    assert(call("POST", "/api/printer/setup", "[1]") == 400);
    /* the last wrong try closes the window and says so */
    assert(printer_setup_open(&s));
    assert(post("000000", TOKEN, "22E8AA000000001", "global") == 403 && strstr(out, "tries_left\":2") != nullptr);
    assert(post("000001", TOKEN, "22E8AA000000001", "global") == 403 && strstr(out, "tries_left\":1") != nullptr);
    assert(post("000002", TOKEN, "22E8AA000000001", "global") == 403 && strcmp(out, "{\"error\":\"closed\"}") == 0);
    assert(!s.creds.set);
}

static void test_routes(void)
{
    fresh();
    assert(call("GET", "/api/state", nullptr) == 0);                   /* not ours: the caller goes on */
    assert(call("GET", "/", nullptr) == 0);
    assert(call("GET", "/api/printer", nullptr) == 0);                 /* no trailing part: not ours either */
    assert(call("POST", "/api/printer/status", "{}") == 405);
    assert(call("GET", "/api/printer/setup", nullptr) == 405);
    assert(call("DELETE", "/api/printer/setup", nullptr) == 405);
    assert(call("GET", "/api/printer/nothing", nullptr) == 404 && strcmp(out, "{\"error\":\"not_found\"}") == 0);
    assert(call("GET", "/api/printer/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", nullptr) == 404);
}

static void test_body_too_big(void)
{
    fresh();
    assert(printer_setup_open(&s));
    static char big[PRINTER_SETUP_API_BODY_MAX + 10];
    memset(big, ' ', sizeof big - 1);
    big[sizeof big - 1] = '\0';
    assert(call("POST", "/api/printer/setup", big) == 400 && strcmp(out, "{\"error\":\"bad_json\"}") == 0);
    assert(s.tries_left == PRINTER_SETUP_TRIES);
}

int main(void)
{
    test_status();
    test_setup_errors();
    test_routes();
    test_body_too_big();
    printf("test_printer_setup_api OK\n");
    return 0;
}
