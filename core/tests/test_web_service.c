/* Routing, the API's two halves and the origin check shared by the two web servers. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "clock_sim.h"
#include "hal_sim.h"
#include "random_sim.h"
#include "web_service.h"

static bool no_get(void *ctx, const char *key, int32_t *out)
{
    (void)ctx, (void)key, (void)out;
    return false;
}

static bool no_get_str(void *ctx, const char *key, char *out, size_t cap)
{
    (void)ctx, (void)key, (void)out, (void)cap;
    return false;
}

static bool yes_i32(void *ctx, const char *key, int32_t v)
{
    (void)ctx, (void)key, (void)v;
    return true;
}

static bool yes_str(void *ctx, const char *key, const char *v)
{
    (void)ctx, (void)key, (void)v;
    return true;
}

static bool yes(void *ctx)
{
    (void)ctx;
    return true;
}

static void test_routes(void)
{
    assert(web_service_route("GET", "/") == WEB_ROUTE_WATCHLIST_PAGE);
    assert(web_service_route("GET", "/index.html") == WEB_ROUTE_WATCHLIST_PAGE);
    assert(web_service_route("GET", "/printer-setup") == WEB_ROUTE_PRINTER_PAGE);
    assert(web_service_route("GET", "/ws") == WEB_ROUTE_AGENT);
    assert(web_service_route("GET", "/api/state") == WEB_ROUTE_API);
    assert(web_service_route("GET", "/?x") == WEB_ROUTE_API);
    assert(web_service_route("POST", "/") == WEB_ROUTE_API);
    assert(web_service_route("POST", "/ws") == WEB_ROUTE_API);
}

static void test_origin(void)
{
    static const char *const hosts[] = {"192.168.1.20", "dashboard.local", nullptr};
#define OK(o) web_service_origin_ok(o, strlen(o), hosts, 3)
    assert(OK("http://192.168.1.20"));
    assert(OK("http://dashboard.local"));
    assert(!OK("https://dashboard.local"));
    assert(!OK("http://dashboard.local.example.com"));
    assert(!OK("http://192.168.1.2"));
    assert(!OK("http://"));
    assert(!OK("null"));
    assert(!OK(""));
#undef OK
}

static void test_api(void)
{
    static hal_kv_t kv = {.get_i32 = no_get, .set_i32 = yes_i32, .get_str = no_get_str, .set_str = yes_str, .commit = yes};
    static settings_t      settings;
    static printer_setup_t printer;
    settings_init(&settings, &kv);
    printer_setup_init(&printer, &(printer_setup_cfg_t){.kv = &kv, .clock = hal_sim_clock(), .random = hal_sim_random()});
    web_service_t w = {&settings, &printer};
    char          out[WEB_REPLY_MAX];

    assert(web_service_api(&w, "GET", "/api/state", nullptr, 0, 0, out, sizeof out) == 200 && strstr(out, "st.list"));
    assert(web_service_api(&w, "GET", "/api/printer/status", nullptr, 0, 0, out, sizeof out) == 200 && strstr(out, "\"set\":false"));
    assert(web_service_api(&w, "GET", "/nothing", nullptr, 0, 0, out, sizeof out) == 404);
}

int main(void)
{
    test_routes();
    test_origin();
    test_api();
    puts("web_service ok");
    return 0;
}
