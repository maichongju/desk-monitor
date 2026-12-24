/* Commands on the serial port, one a line, each answered with "OK" when done:
 *   page N | settings 0/1 | menu 0/1 | allpages 0/1 (opens or closes it and measures the motion) | examples N (extra tiles
 *   on the all-pages screen) | cover N | weather N | slide 0/1 | state
 *   tap X Y | drag X0 Y0 X1 Y1 MS [HOLD_MS] | release | wiggle X0 X1 Y MS | wigglev X Y0 Y1 MS (up and down, to scroll)
 *   | twice X0 X1 GAP X2 X3 [KEEP] | swipemenu GAP
 *   redraw N | busy MS | dump | frame | mem
 *   set KEY VALUE | get | fill | forget | contract | restart | churn | wake X Y | clock Y M D H MIN
 *   focus SECONDS (0 taps "Time is up" away) | pair 0/1
 * With sample data (CONFIG_DASH_SAMPLE) only: weather N | fill | forget | contract | churn, which write test data into
 * the saved settings. Live only:
 *   log list | log tail [N] | log read NAME (the log saved on the card) | crash (a crash on purpose)
 *   net | ip (this device's address on the local network) | scan (starts one) | found (how many the last one saw; no names) | feeds | radio 0/1 (the station off and on) | join wrong/none/saved (a wrong password for the saved network,
 *   a network that is not there, the saved one again) | rejoin (as typing the saved password again: it is saved once more)
 *   | wifiscreen (Settings, Wi-Fi) | city NAME (the city search, searching at once) | refresh (every feed now) | fetch URL (one request; the answer's status and first bytes)
 * No command prints a password, a network name or the place. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <dirent.h>
#include <sys/stat.h>

#include "sdkconfig.h"
#ifdef CONFIG_DASH_SAMPLE
#include "../../core/tests/kv_contract.h"
#endif
#include "all_pages_screen.h"
#include "bench.h"
#include "card.h"
#include "board.h"
#include "cover.h"
#include "lvgl.h"
#include "menu.h"
#include "probe.h"
#include "records.h"
#ifdef CONFIG_DASH_SAMPLE
#include "sample_data.h"
#endif
#include "esp_heap_caps.h"
#include "settings_page.h"
#include "shell.h"
#include "slide.h"
#include "time_mark.h"

#define STEP_MS 5

static bench_ctx_t bx;

typedef struct {
    const char *name;
    int         arg, count;
    const char *line;
} ui_cmd_t;

static uint32_t clock_now(void)
{
    return board_clock()->now_ms(board_clock()->ctx);
}

/* Every key and what is saved beside them. Secrets are told only by their length. */
static void get(void)
{
    for (int i = 0; i < settings_key_count(); i++) {
        int32_t v = 0;
        (void)settings_get(bx.settings, settings_key_name(i), &v);
        printf("KEY %s %ld\n", settings_key_name(i), (long)v);
    }
    printf("WATCH");
    for (int i = 0; i < settings_watch_count(bx.settings); i++) {
        printf(" %s", settings_watch_symbol(bx.settings, i));
    }
    place_info_t place = {};
    bool have = settings_get_place(bx.settings, &place);
#ifdef CONFIG_DASH_SAMPLE
    printf("\nPLACE %d '%s' '%s' '%s' %s %.6f %.6f\n", have, place.place.name, place.region, place.country, place.country_code,
           place.place.latitude, place.place.longitude);
#else
    printf("\nPLACE %d, zone known %d\n", have, settings_zone(bx.settings)[0] != '\0');   /* the place itself is private */
#endif
    char ssid[HAL_KV_STR_MAX] = "", pass[HAL_KV_STR_MAX] = "";
    (void)bx.kv->get_str(bx.kv->ctx, WIFI_KEY_SSID, ssid, sizeof ssid);
    (void)bx.kv->get_str(bx.kv->ctx, WIFI_KEY_PASS, pass, sizeof pass);
    printf("SAVED wifi ssid %u password %u, paired '%s', printer %d token %u\n", (unsigned)strlen(ssid), (unsigned)strlen(pass),
           pairing_pc(bx.pairing), bx.printer->creds.set, (unsigned)strlen(bx.printer->creds.token));
    unsigned used, total;
    board_kv_usage(&used, &total);
    printf("USAGE %u of %u entries\n", used, total);
}

#ifdef CONFIG_DASH_SAMPLE
/* The largest set of everything that is stored. */
static void fill(void)
{
    static const struct {
        const char *key;
        int32_t     value;
    } VALUES[] = {
        {"disp.bright", 41}, {"disp.sleep", 900}, {"time.fmt", 2}, {"u.temp", 2}, {"u.wind", 2}, {"focus.mins", 45},
        {"disp.autooff", 1}, {"disp.off_from", 90}, {"disp.off_to", 420}, {"home.bed", 0}, {"home.bed_from", 1320},
        {"home.bed_to", 480}, {"loc.auto", 0}, {"clk.manual", 1}, {"st.refresh", 15}, {"st.ext", 0}, {"fl.units", 1},
        {"fl.radius", 2}, {"home.pc", 0}, {"home.stocks", 0}, {"home.printer", 0}, {"home.plane", 0}, {"home.hot", 2},
        {"pg.order", 0x01234}, {"pg.hide", 16}, {"pg.bar", 0}, {"log.save", 0}, {"log.size", 100}, {"log.all", 1}, {"log.detail", 1},
    };
    for (size_t i = 0; i < sizeof VALUES / sizeof VALUES[0]; i++) {
        if (settings_set(bx.settings, VALUES[i].key, VALUES[i].value, clock_now()) != SET_OK) {
            printf("FILL refused %s\n", VALUES[i].key);
        }
    }
    static const char *const STOCKS[STOCKS_MAX] = {"ABCDEFGH.TO", "BCDEFGHI.TO", "CDEFGHIJ.TO", "DEFGHIJK.TO",
                                                   "EFGHIJKL.TO", "FGHIJKLM.TO", "GHIJKLMN.TO", "HIJKLMNO.TO"};
    settings_set_watchlist(bx.settings, STOCKS, STOCKS_MAX, clock_now());
    place_info_t place = {.place = {.latitude = -89.123456, .longitude = -179.123456}, .country_code = "CA"};
    memset(place.place.name, 'n', sizeof place.place.name - 1);
    memset(place.region, 'r', sizeof place.region - 1);
    memset(place.country, 'c', sizeof place.country - 1);
    settings_set_place(bx.settings, &place, clock_now());

    char ssid[HAL_WIFI_SSID_MAX + 1] = {}, pass[HAL_WIFI_PASS_MAX + 1] = {};
    memset(ssid, 's', HAL_WIFI_SSID_MAX);
    memset(pass, 'p', HAL_WIFI_PASS_MAX);
    bool ok = bx.kv->set_str(bx.kv->ctx, WIFI_KEY_SSID, ssid) && bx.kv->set_str(bx.kv->ctx, WIFI_KEY_PASS, pass) &&
              bx.kv->commit(bx.kv->ctx);

    char token[PAIRING_TOKEN_LEN + 1], code[PRINTER_SETUP_CODE_LEN + 1];
    ok = pairing_open(bx.pairing) && ok;
    ok = pairing_redeem(bx.pairing, pairing_code(bx.pairing), "a-pc-with-a-name-of-31-letters.", token, sizeof token) ==
             PAIRING_OK && ok;
    static char longest[PRINTER_TOKEN_MAX + 1];
    memset(longest, 'T', PRINTER_TOKEN_MAX);
    ok = printer_setup_open(bx.printer) && ok;
    snprintf(code, sizeof code, "%s", printer_setup_code(bx.printer));
    ok = printer_setup_submit(bx.printer, code, longest, "0123456789ABCDE", PRINTER_REGION_GLOBAL) == PRINTER_SETUP_OK && ok;
    printf("FILL %s\n", ok ? "done" : "FAILED");
}

static void forget(void)
{
    wifi_forget(bx.wifi);
    pairing_forget(bx.pairing);
    printer_setup_forget(bx.printer);
}
#else
/* What the fetch jobs have done. */
static void feeds_state(void)
{
    static const struct {
        store_id_t  slot;
        const char *name;
    } SLOTS[] = {{STORE_WEATHER, "weather"}, {STORE_STOCKS, "stocks"}, {STORE_FLIGHTS, "flights"}};
    for (size_t i = 0; i < sizeof SLOTS / sizeof SLOTS[0]; i++) {
        store_info_t info = {};
        (void)store_info(bx.store, SLOTS[i].slot, clock_now(), &info);
        printf("FEED %s: version %u, age %lu ms, freshness %d\n", SLOTS[i].name, info.version,
               (unsigned long)info.age_ms, (int)info.freshness);
    }
    const struct {
        int         id;
        const char *name;
    } JOBS[] = {{bx.feeds->weather_job, "weather"}, {bx.feeds->stocks_job, "stocks"}, {bx.feeds->flights_job, "flights"},
                {bx.feeds->details_job, "details"}, {bx.feeds->geo_job, "ipgeo"}};
    for (size_t i = 0; i < sizeof JOBS / sizeof JOBS[0]; i++) {
        net_result_t last = {};
        bool ran = sched_last(bx.net, JOBS[i].id, &last);
        printf("JOB %s: enabled %d, failures %d, last %d\n", JOBS[i].name, sched_is_enabled(bx.net, JOBS[i].id),
               sched_failures(bx.net, JOBS[i].id), ran ? (int)last.status : -1);
    }
}

static void net_state(void)
{
    hal_wifi_status_t st;
    board_wifi()->status(board_wifi()->ctx, &st);
    int64_t ms = 0;
    bool time = board_net_unix_ms(&ms);
    printf("NET state %d, signal %d, network time %d (%lld)\n", (int)st.state, (int)st.rssi, time, (long long)(ms / 1000));
}

static void found(void)
{
    size_t high = 0;
    int    best = -127;
    for (size_t i = 0; i < bx.wifi->count; i++) {
        high += bx.wifi->nearby[i].channel >= 32;
        best = bx.wifi->nearby[i].rssi > best ? bx.wifi->nearby[i].rssi : best;
    }
    printf("FOUND %u networks, %u on 5 GHz, strongest %d dBm, scanning %d\n", (unsigned)bx.wifi->count, (unsigned)high,
           best, bx.wifi->scanning);
}

static void join(const char *what)
{
    if (!strcmp(what, "none")) {
        printf("JOIN %d\n", wifi_join(bx.wifi, "sd-test-no-such-network", "not-a-password"));
        return;
    }
    char ssid[HAL_WIFI_SSID_MAX + 1] = "";
    if (!bx.kv->get_str(bx.kv->ctx, WIFI_KEY_SSID, ssid, sizeof ssid) || ssid[0] == '\0') {
        printf("JOIN no saved network\n");
    } else if (!strcmp(what, "again")) {
        char pass[HAL_WIFI_PASS_MAX + 1] = "";
        (void)bx.kv->get_str(bx.kv->ctx, WIFI_KEY_PASS, pass, sizeof pass);
        printf("JOIN %d\n", wifi_join(bx.wifi, ssid, pass));
        memset(pass, 0, sizeof pass);
    } else if (!strcmp(what, "wrong")) {
        printf("JOIN %d\n", wifi_join(bx.wifi, ssid, "not-the-password"));   /* saved only if it were right */
    } else {
        printf("JOIN %d\n", wifi_join_saved(bx.wifi, ssid));
    }
}

/* One request on its own task, with the stack a worker has. */
typedef struct {
    char     url[200];
    size_t   bytes;
    char     head[161];
} fetch_t;

static bool take_bytes(void *user, const void *bytes, size_t len)
{
    fetch_t    *f = user;
    const char *data = bytes;
    for (size_t i = 0; i < len; i++, f->bytes++) {
        if (f->bytes < sizeof f->head - 1) {
            f->head[f->bytes] = data[i] >= ' ' && data[i] < 127 ? data[i] : '.';
        }
    }
    return true;
}

static void fetch_task(void *arg)
{
    fetch_t *f = arg;
    int64_t start = board_us();
    hal_http_result_t r = board_http()->get(nullptr, &(hal_http_req_t){.url = f->url, .timeout_ms = 30'000},
                                            take_bytes, f);
    printf("FETCH err %d status %d retry_after %lu code %d, %u bytes, %lld ms\nFETCH body %s\n", (int)r.err, r.status,
           (unsigned long)r.retry_after_ms, r.platform_code, (unsigned)f->bytes, (long long)((board_us() - start) / 1000),
           f->head);
    free(f);
}

static void fetch(const char *url)
{
    fetch_t *f = heap_caps_calloc(1, sizeof *f, MALLOC_CAP_SPIRAM);
    if (f == nullptr) {
        return;
    }
    snprintf(f->url, sizeof f->url, "%s", url);
    if (!board_runner()->spawn(board_runner()->ctx, "fetch", fetch_task, f)) {
        free(f);
    }
}
#endif

/* Where the pages are, for following a slide. */
static void trace(void *p)
{
    lv_obj_t *screen = lv_screen_active(), *tv = nullptr;
    for (uint32_t i = 0; i < lv_obj_get_child_count(screen); i++) {
        lv_obj_t *child = lv_obj_get_child(screen, (int32_t)i);
        if (lv_obj_check_type(child, &lv_tileview_class)) {
            tv = child;
        }
    }
    printf("TRACE %d ms: scroll %d sliding %d page %d menu %d allpages %d steps %u\n", *(int *)p,
           tv ? (int)lv_obj_get_scroll_x(tv) : -1, slide_active(), shell_page(), menu_shown(), all_pages_screen_shown(),
           (unsigned)slide_stats().frames);
}

static void on_ui(void *p)
{
    ui_cmd_t *c = p;
    if (!strcmp(c->name, "page")) {
        shell_show_page(c->arg);
    } else if (!strcmp(c->name, "settings")) {
        shell_show_settings(c->arg);
    } else if (!strcmp(c->name, "menu")) {
        shell_show_menu(c->arg);
    } else if (!strcmp(c->name, "allpages")) {
        shell_show_all_pages(c->arg);
    } else if (!strcmp(c->name, "examples")) {
        all_pages_screen_set_examples(c->arg);
    } else if (!strcmp(c->name, "set")) {
        char key[HAL_KV_KEY_MAX + 1] = {};
        long value = 0;
        if (sscanf(c->line, "set %15s %ld", key, &value) == 2) {
            printf("SET %s %ld: %d\n", key, value, (int)settings_set(bx.settings, key, (int32_t)value, clock_now()));
        }
    } else if (!strcmp(c->name, "get")) {
        get();
#ifdef CONFIG_DASH_SAMPLE
    } else if (!strcmp(c->name, "fill")) {
        fill();
    } else if (!strcmp(c->name, "forget")) {
        forget();
    } else if (!strcmp(c->name, "contract")) {
        printf("CONTRACT %d failures\n", kv_contract_check(bx.kv));
    } else if (!strcmp(c->name, "weather")) {
        sample_data_weather(c->arg);
#else
    } else if (!strcmp(c->name, "feeds")) {
        feeds_state();
    } else if (!strcmp(c->name, "net")) {
        net_state();
    } else if (!strcmp(c->name, "ip")) {
        hal_wifi_status_t st;
        board_wifi()->status(board_wifi()->ctx, &st);
        printf("IP %s\n", st.ip);
    } else if (!strcmp(c->name, "scan")) {
        printf("SCAN %d\n", wifi_scan(bx.wifi));
    } else if (!strcmp(c->name, "found")) {
        found();
    } else if (!strcmp(c->name, "radio")) {
        board_wifi_off(c->arg == 0);
    } else if (!strcmp(c->name, "join")) {
        char what[8] = {};
        (void)sscanf(c->line, "join %7s", what);
        join(what);
    } else if (!strcmp(c->name, "city")) {
        static char typed[40];
        if (sscanf(c->line, "city %39[^\n]", typed) == 1) {
            shell_show_settings(true);
            settings_page_open_city(typed);
        }
    } else if (!strcmp(c->name, "refresh")) {
        feeds_refresh(bx.feeds);
    } else if (!strcmp(c->name, "rejoin")) {
        join("again");
    } else if (!strcmp(c->name, "wifiscreen")) {
        shell_show_settings(true);
        settings_page_open_wifi(nullptr);
    } else if (!strcmp(c->name, "fetch")) {
        char url[200] = {};
        if (sscanf(c->line, "fetch %199s", url) == 1) {
            fetch(url);
        }
#endif
    } else if (!strcmp(c->name, "restart")) {
        printf("OK restart\n");
        board_restart();
    } else if (!strcmp(c->name, "clock")) {
        wall_time_t w = {};
        if (sscanf(c->line, "clock %d %d %d %d %d", &w.year, &w.month, &w.day, &w.hour, &w.minute) == 5) {
            printf("CLOCK %d\n", manual_clock_set(bx.manual, &w));
        }
    } else if (!strcmp(c->name, "focus")) {
        focus_t *f = shell_focus();
        if (c->arg > 0) {
            focus_stop(f);
            focus_toggle(f, lv_tick_get());
            f->remaining_ms = (uint32_t)c->arg * 1000;
        } else {
            focus_dismiss(f);
        }
    } else if (!strcmp(c->name, "pair")) {
        if (c->arg) {
            (void)pairing_open(bx.pairing);
        } else {
            pairing_close(bx.pairing);
        }
    } else if (!strcmp(c->name, "cover")) {
        shell_show_cover((cover_kind_t)c->arg);
    } else if (!strcmp(c->name, "slide")) {
        slide_enable(c->arg);
    } else if (!strcmp(c->name, "state")) {
        printf("STATE page %d menu %d allpages %d scrolled %d cover %d sliding %d, unix time %lld, backlight %d\n", shell_page(),
               menu_shown(), all_pages_screen_shown(), all_pages_screen_scrolled(), (int)cover_shown(), slide_active(),
               (long long)time(nullptr), board_light());
        time_rec_t t = {.hour = -1};
        (void)store_read(bx.store, STORE_TIME, &t, sizeof t, clock_now(), nullptr);
        printf("TIME shown %d:%02d %d-%d, mark %d, up %lu ms\n", t.hour, t.minute, t.month, t.day,
               (int)time_mark_read(board_kept_words()), (unsigned long)clock_now());
    } else if (!strcmp(c->name, "redraw")) {
        display_stats_t before = display_stats();
        uint64_t total = 0, most = 0;
        for (int i = 0; i < c->count; i++) {
            lv_obj_invalidate(lv_screen_active());
            lv_obj_invalidate(lv_layer_top());
            int64_t start = board_us();
            lv_refr_now(nullptr);
            uint64_t us = (uint64_t)(board_us() - start);
            total += us;
            most = us > most ? us : most;
        }
        display_stats_t after = display_stats();
        printf("REDRAW page %d: mean %llu us, worst %llu, of it copy %llu, wait %llu\n", shell_page(),
               (unsigned long long)(total / c->count), (unsigned long long)most,
               (unsigned long long)((after.copy_us - before.copy_us) / c->count),
               (unsigned long long)((after.wait_us - before.wait_us) / c->count));
    }
}

static uint32_t frames(void)
{
    return display_stats().frames + slide_stats().frames;
}

/* The steps of the next `ms`: when the first came, how many, over how long, and the longest wait between two. */
static void follow_steps(const char *name, int ms)
{
    uint32_t seen = slide_stats().frames, steps = 0;
    uint64_t copied = slide_stats().draw_us;
    int64_t  stopped = board_us(), one = 0, last = 0, longest = 0;
    while (board_us() - stopped < ms * 1000LL) {
        probe_sleep_ms(1);
        uint32_t f = slide_stats().frames;
        if (f != seen) {
            int64_t t = board_us();
            longest = last != 0 && t - last > longest ? t - last : longest;
            one = one != 0 ? one : t;
            last = t;
            steps += f - seen;
            seen = f;
        }
    }
    if (steps > 0) {
        printf("%s first step %lld ms, %u steps in %lld ms, longest gap %lld ms, copy %llu us each\n", name,
               (long long)(one - stopped) / 1000, (unsigned)steps, (long long)(last - one) / 1000, (long long)longest / 1000,
               (unsigned long long)((slide_stats().draw_us - copied) / steps));
    } else {
        printf("%s no steps\n", name);
    }
}

/* The finger goes down, rests, moves in a straight line, stays `hold_ms` and (hold_ms >= 0) lifts. */
static void drag(int x0, int y0, int x1, int y1, int ms, int hold_ms)
{
    touch_inject(x0, y0, true);
    probe_sleep_ms(50);
    uint32_t at_start = frames(), slid = slide_stats().frames, drawn = display_stats().frames;
    int64_t  start = board_us(), first = 0, now = start;
    int      x = x0, y = y0;
    int64_t  slide_first = 0, drawn_first = 0;
    while (x != x1 || y != y1) {
        now = board_us();
        int t = (int)((now - start) / 1000) + STEP_MS;
        t = t > ms ? ms : t;
        x = x0 + (x1 - x0) * t / ms;
        y = y0 + (y1 - y0) * t / ms;
        touch_inject(x, y, true);
        for (int i = 0; i < STEP_MS; i++) {
            probe_sleep_ms(1);
            if (first == 0 && frames() != at_start) {
                first = board_us();
            }
            if (drawn_first == 0 && display_stats().frames != drawn) {
                drawn_first = board_us();
            }
            if (slide_first == 0 && slide_stats().frames != slid) {
                slide_first = board_us();
            }
        }
    }
    int64_t moved = board_us() - start;
    printf("DRAG %d ms: slide frames %u, drawn frames %u, first movement after %lld us\n", (int)(moved / 1000),
           (unsigned)(slide_stats().frames - slid), (unsigned)(display_stats().frames - drawn),
           first ? (long long)(first - start) : -1);
    printf("DRAG first slide frame %lld us, first drawn frame %lld us\n", slide_first ? (long long)(slide_first - start) : -1,
           drawn_first ? (long long)(drawn_first - start) : -1);
    if (hold_ms >= 0) {
        /* what still moves after the finger has stopped, such as the menu */
        follow_steps("AFTER", hold_ms);
        touch_inject(x1, y1, false);
    }
}

/* Back and forth between two places without lifting, to count how many pictures a second follow the finger. */
static void wiggle(int x0, int y0, int x1, int y1, int ms)
{
    constexpr int SWEEP_MS = 600;
    touch_inject(x0, y0, true);
    probe_sleep_ms(50);
    int64_t  start = board_us(), counting = 0;
    uint32_t slid = 0, drawn = 0;
    uint64_t draw_us = 0, busy = 0;
    int      t = 0;
    while (t < ms) {
        t = (int)((board_us() - start) / 1000);
        int phase = t % (2 * SWEEP_MS);
        int part = phase < SWEEP_MS ? phase : 2 * SWEEP_MS - phase;
        touch_inject(x0 + (x1 - x0) * part / SWEEP_MS, y0 + (y1 - y0) * part / SWEEP_MS, true);
        if (counting == 0 && t >= 300) {
            counting = board_us();
            slid = slide_stats().frames;
            drawn = display_stats().frames;
            draw_us = slide_stats().draw_us;
            busy = board_ui_busy_us();
        }
        probe_sleep_ms(STEP_MS);
    }
    if (counting != 0) {
        double   seconds = (double)(board_us() - counting) / 1e6;
        uint32_t s = slide_stats().frames - slid, d = display_stats().frames - drawn;
        printf("WIGGLE %.1f s: %.1f slide steps/s (copy %llu us each), %.1f drawn steps/s, ui busy %.0f%%\n", seconds,
               s / seconds, s ? (unsigned long long)((slide_stats().draw_us - draw_us) / s) : 0, d / seconds,
               (double)(board_ui_busy_us() - busy) / 1e4 / seconds);
    }
    touch_inject(x0, y0, false);
}

/* The saved log: its files, the last lines of the newest one, or one file whole. */
static void print_file(const char *name, int tail)
{
    char path[80];
    snprintf(path, sizeof path, "%s/%s", CARD_LOG_DIR, name);
    FILE *f = fopen(path, "r");
    char *text = heap_caps_malloc(LOGSAVE_PART_MAX * 2, MALLOC_CAP_SPIRAM);
    size_t n = f != nullptr && text != nullptr ? fread(text, 1, LOGSAVE_PART_MAX * 2, f) : 0;
    if (f != nullptr) {
        fclose(f);
    }
    size_t from = n > 0 && tail > 0 ? n - 1 : 0;
    while (from > 0 && tail > 0) {
        if (text[from - 1] == '\n') {
            tail--;
        }
        from -= tail > 0 ? 1 : 0;
    }
    if (n > 0) {
        fwrite(text + from, 1, n - from, stdout);
    } else {
        printf("LOG cannot read %s\n", name);
    }
    free(text);
}

static void log_command(const char *line)
{
    char what[8] = {}, arg[LOGSAVE_NAME_MAX] = {};
    (void)sscanf(line, "log %7s %31s", what, arg);
    if (!strcmp(what, "read") && arg[0] != '\0' && strchr(arg, '/') == nullptr) {
        print_file(arg, 0);
        return;
    }
    DIR *dir = opendir(CARD_LOG_DIR);
    if (dir == nullptr) {
        printf("LOG no card or no log\n");
        return;
    }
    char newest[LOGSAVE_NAME_MAX] = "";
    uint32_t newest_seq = 0, seq = 0, date = 0;
    uint64_t total = 0;
    int count = 0;
    for (struct dirent *e; (e = readdir(dir)) != nullptr;) {
        if (!logsave_parse_name(e->d_name, &seq, &date)) {
            continue;
        }
        char path[320];
        struct stat st = {};
        snprintf(path, sizeof path, "%s/%s", CARD_LOG_DIR, e->d_name);
        (void)stat(path, &st);
        if (!strcmp(what, "list")) {
            printf("LOG %s %ld\n", e->d_name, (long)st.st_size);
        }
        total += (uint64_t)st.st_size;
        count++;
        if (seq >= newest_seq) {
            newest_seq = seq;
            snprintf(newest, sizeof newest, "%.31s", e->d_name);
        }
    }
    closedir(dir);
    if (!strcmp(what, "tail") && count > 0) {
        print_file(newest, atoi(arg) > 0 ? atoi(arg) : 20);
    }
    printf("LOG %d files, %llu bytes\n", count, (unsigned long long)total);
}

static unsigned steps_before;
static int64_t  step_shown;   /* when the first step after `steps_before` was seen */

/* The finger goes from x0 to x1 in `ms` and, with `hold_ms` 0 or more, lifts after that. Where the pages are is noted
 * every 40 ms of what follows the start. */
static void stroke(int x0, int x1, int ms, int64_t since, int64_t *noted)
{
    int64_t start = board_us();
    for (int t = 0; t <= ms; t = (int)((board_us() - start) / 1000)) {
        touch_inject(x0 + (x1 - x0) * t / (ms > 0 ? ms : 1), 226, true);
        probe_sleep_ms(STEP_MS);
        if (step_shown == 0 && slide_stats().frames > steps_before) {
            step_shown = board_us();
        }
        int at = (int)((board_us() - since) / 1000);
        if (board_us() - *noted > 40'000) {
            *noted = board_us();
            probe_on_ui(trace, &at);
        }
    }
    touch_inject(x1, 226, true);
}

static void follow(int ms, int64_t since)
{
    int64_t end = board_us() + ms * 1000;
    while (board_us() < end) {
        int at = (int)((board_us() - since) / 1000);
        probe_on_ui(trace, &at);
        probe_sleep_ms(40);
    }
}

/* Two swipes, the second `gap` ms after the first lifts. x2 == x3 is a tap. With `keep` the second stays down. */
static void twice(int x0, int x1, int gap, int x2, int x3, int keep)
{
    int64_t since = board_us(), noted = 0;
    stroke(x0, x1, 150, since, &noted);
    touch_inject(x1, 226, false);
    probe_sleep_ms((uint32_t)gap);
    steps_before = slide_stats().frames;
    step_shown = 0;
    int64_t pressed = board_us();
    stroke(x2, x3, x2 == x3 ? 60 : 250, since, &noted);
    printf("SECOND gap %d first step after %d ms\n", gap, step_shown != 0 ? (int)((step_shown - pressed) / 1000) : -1);
    if (keep) {
        follow(300, since);
        return;
    }
    touch_inject(x3, 226, false);
    follow(900, since);
}

/* A swipe, and `gap` ms after it lifts the menu is pulled down from the top. */
static void swipe_menu(int gap)
{
    int64_t since = board_us(), noted = 0;
    stroke(1000, 400, 150, since, &noted);
    touch_inject(400, 226, false);
    probe_sleep_ms((uint32_t)gap);
    for (int y = 4; y <= 330; y += 8) {
        touch_inject(640, y, true);
        probe_sleep_ms(8);
    }
    follow(500, since);   /* the finger stays down */
    touch_inject(640, 330, false);
    follow(400, since);
}

/* A touch on a dark screen: how long until there is light. */
static void wake(int x, int y)
{
    int64_t start = board_us(), lit = 0;
    touch_inject(x, y, true);
    while (lit == 0 && board_us() - start < 2'000'000) {
        probe_sleep_ms(1);
        if (board_light() > 0) {
            lit = board_us();
        }
    }
    printf("WAKE light after %lld us\n", lit != 0 ? (long long)(lit - start) : -1);
    probe_sleep_ms(50);
    touch_inject(x, y, false);
}

#ifdef CONFIG_DASH_SAMPLE
/* Writes without pause, for a reset in the middle of a write (from the PC). */
static void churn(void)
{
    printf("CHURN\n");
    for (int i = 0;; i++) {
        char symbol[12];
        snprintf(symbol, sizeof symbol, "CH%05d", i % 100000);
        (void)bx.kv->set_i32(bx.kv->ctx, "disp.bright", 40 + i % 21);
        (void)bx.kv->set_str(bx.kv->ctx, "st.s0", symbol);
        (void)bx.kv->commit(bx.kv->ctx);
        probe_sleep_ms(2);
    }
}
#endif

static void busy(int ms)
{
    display_stats_t before = display_stats();
    uint64_t        busy_before = board_ui_busy_us(), step_before = board_ui_step_us();
    (void)board_ui_step_worst_us();
    int64_t         start = board_us();
    probe_sleep_ms((uint32_t)ms);
    display_stats_t after = display_stats();
    double          seconds = (double)(board_us() - start) / 1e6;
    uint32_t        n = after.frames - before.frames;
    printf("BUSY %.1f s: %.1f frames/s, lvgl %.1f ms/s, of it copy %.1f, wait %.1f; page refresh %.1f ms/s, worst %.1f ms\n",
           seconds, n / seconds, (double)(board_ui_busy_us() - busy_before) / 1e3 / seconds,
           (double)(after.copy_us - before.copy_us) / 1e3 / seconds, (double)(after.wait_us - before.wait_us) / 1e3 / seconds,
           (double)(board_ui_step_us() - step_before) / 1e3 / seconds, (double)board_ui_step_worst_us() / 1e3);
}

static void script(void)
{
    static char line[224];
    printf("BENCH ready\n");
    while (true) {
        probe_line(line, sizeof line);
        char name[16] = {};
        int  a[6] = {};
        int  n = sscanf(line, "%15s %d %d %d %d %d %d", name, &a[0], &a[1], &a[2], &a[3], &a[4], &a[5]) - 1;
        if (!strcmp(name, "tap")) {
            touch_inject(a[0], a[1], true);
            probe_sleep_ms(80);
            touch_inject(a[0], a[1], false);
        } else if (!strcmp(name, "drag")) {
            drag(a[0], a[1], a[2], a[3], a[4] > 0 ? a[4] : 300, n > 5 ? a[5] : 0);
        } else if (!strcmp(name, "twice")) {
            twice(a[0], a[1], a[2], a[3], a[4], a[5]);
        } else if (!strcmp(name, "log")) {
            log_command(line);
        } else if (!strcmp(name, "crash")) {
            abort();
        } else if (!strcmp(name, "swipemenu")) {
            swipe_menu(a[0]);
        } else if (!strcmp(name, "release")) {
            touch_inject(a[0], a[1], false);
        } else if (!strcmp(name, "wiggle")) {
            wiggle(a[0], a[2], a[1], a[2], a[3]);
        } else if (!strcmp(name, "wigglev")) {
            wiggle(a[0], a[1], a[0], a[2], a[3]);
        } else if (!strcmp(name, "wake")) {
            wake(a[0], a[1]);
#ifdef CONFIG_DASH_SAMPLE
        } else if (!strcmp(name, "churn")) {
            churn();
#endif
        } else if (!strcmp(name, "busy")) {
            busy(a[0]);
        } else if (!strcmp(name, "dump") || !strcmp(name, "frame")) {
            probe_dump(name[0] == 'f');
        } else if (!strcmp(name, "mem")) {
            probe_memory();
        } else {
            probe_on_ui(on_ui, &(ui_cmd_t){.name = name, .arg = a[0], .count = a[0] > 0 ? a[0] : 1, .line = line});
            if (!strcmp(name, "allpages")) {
                follow_steps("MOTION", 900);
            }
        }
        printf("OK %s\n", line);
    }
}

void bench_start(const bench_ctx_t *ctx)
{
    bx = *ctx;
    probe_start(script);
}
