#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "bedside.h"
#include "settings_view.h"

#define DEG "\xC2\xB0"

static char buf[64];

static void is(const char *want)
{
    if (strcmp(buf, want) != 0) {
        fprintf(stderr, "got '%s', want '%s'\n", buf, want);
    }
    assert(strcmp(buf, want) == 0);
}

static void test_times(void)
{
    settings_view_time(buf, sizeof buf, 0, true);
    is("00:00");
    settings_view_time(buf, sizeof buf, 22 * 60 + 30, false);
    is("10:30 PM");
    settings_view_range(buf, sizeof buf, 1350, 420, true);
    is("22:30 to 07:00");
    settings_view_range(buf, sizeof buf, 0, 360, false);
    is("12:00 AM to 6:00 AM");
}

static void test_totals(void)
{
    settings_view_total(buf, sizeof buf, "Off", 0, 360);
    is("Off for 6 hours");
    settings_view_total(buf, sizeof buf, "On", 1350, 420);   /* across midnight */
    is("On for 8 h 30 min");
    settings_view_total(buf, sizeof buf, "Off", 1410, 30);
    is("Off for 1 hour");
    settings_view_total(buf, sizeof buf, "On", 600, 625);
    is("On for 25 min");
    settings_view_total(buf, sizeof buf, "On", 5, 0);
    is("On for 23 h 55 min");
    /* The same time twice is no hours, and that is what the clock does with it. */
    settings_view_total(buf, sizeof buf, "On", 420, 420);
    is("Never on");
    settings_view_total(buf, sizeof buf, "Off", 420, 420);
    is("Never off");
    for (int from = 0; from < 24 * 60; from += 95) {
        for (int to = 0; to < 24 * 60; to += 85) {
            int inside = 0;
            for (int m = 0; m < 24 * 60; m++) {
                inside += bedside_hours(from, to, m) ? 1 : 0;
            }
            assert(inside == (to - from + 24 * 60) % (24 * 60));
        }
    }
}

static void test_hours(void)
{
    assert(settings_view_hour_row(0, false) == 11 && settings_view_hour_row(1, false) == 0);
    assert(settings_view_hour_row(12, false) == 11 && settings_view_hour_row(23, true) == 23);
    assert(settings_view_hour_of(11, false, false) == 0 && settings_view_hour_of(11, true, false) == 12);
    for (int h = 0; h < 24; h++) {
        assert(settings_view_hour_of(settings_view_hour_row(h, false), h >= 12, false) == h);
        assert(settings_view_hour_of(settings_view_hour_row(h, true), h >= 12, true) == h);
    }
}

static void test_date(void)
{
    wall_time_t t = {.year = 2026, .month = 12, .day = 22, .hour = 17, .minute = 48};
    settings_view_date(buf, sizeof buf, &t, true);
    is("22 Dec 2026, 17:48");
    settings_view_date(buf, sizeof buf, &t, false);
    is("22 Dec 2026, 5:48 PM");
    assert(settings_view_day(2026, 2, 31) == 28 && settings_view_day(2028, 2, 31) == 29);
    assert(settings_view_day(2026, 4, 31) == 30 && settings_view_day(2026, 12, 31) == 31 && settings_view_day(2026, 2, 3) == 3);
}

static void test_places(void)
{
    place_info_t p = {.place.name = "Toronto", .region = "Ontario", .country = "Canada"};
    settings_view_place(buf, sizeof buf, &p);
    is("Toronto, Canada");
    settings_view_place_rest(buf, sizeof buf, &p);
    is("Ontario, Canada");
    p = (place_info_t){.place.name = "Singapore", .region = "Singapore", .country = "Singapore"};
    settings_view_place(buf, sizeof buf, &p);
    is("Singapore");
    p = (place_info_t){.place.name = "Berlin", .region = "Berlin", .country = "Germany"};
    settings_view_place_rest(buf, sizeof buf, &p);
    is("Germany");
}

static void test_heat(void)
{
    static const char *const C[] = {"80" DEG, "85" DEG, "90" DEG}, *const F[] = {"176" DEG, "185" DEG, "194" DEG};
    for (int i = 0; i < 3; i++) {
        settings_view_heat(buf, sizeof buf, i, false);
        is(C[i]);
        settings_view_heat(buf, sizeof buf, i, true);
        is(F[i]);
    }
}

static void test_pages(void)
{
    static settings_t s;
    settings_init(&s, nullptr);
    settings_page_t order[SETTINGS_PAGE_COUNT];
    settings_page_list(&s, order);
    settings_page_t first = order[0], second = order[1];
    assert(!settings_view_move_page(order, 0, -1) && !settings_view_move_page(order, SETTINGS_PAGE_COUNT - 1, 1));
    assert(!settings_view_move_page(order, -1, 1) && !settings_view_move_page(order, SETTINGS_PAGE_COUNT, -1));
    assert(settings_view_move_page(order, 0, 1) && order[0] == second && order[1] == first);
    assert(settings_set(&s, "pg.order", settings_pack_pages(order), 1) == SET_OK);
    settings_page_list(&s, order);
    assert(order[0] == second && order[1] == first);
    assert(settings_view_move_page(order, 1, -1) && order[0] == first);
    assert(settings_set(&s, "pg.order", settings_pack_pages(order), 1) == SET_OK);
}

static void row(const wifi_t *w, const char *name, const char *note, bool warn, bool connected, bool scan_here)
{
    settings_wifi_row_t r;
    settings_view_wifi(w, &r);
    if (strcmp(r.name, name) != 0 || strcmp(r.note, note) != 0) {
        fprintf(stderr, "got '%s' / '%s', want '%s' / '%s'\n", r.name, r.note, name, note);
    }
    assert(strcmp(r.name, name) == 0 && strcmp(r.note, note) == 0);
    assert(r.warn == warn && r.connected == connected && r.scan_here == scan_here);
}

static void test_wifi(void)
{
    static wifi_t w;
    row(&w, "Not connected", "", false, false, true);
    w.scanning = true;
    row(&w, "Not connected", "Looking for networks...", false, false, true);
    w.scanning = false;
    w.scanned = true;
    row(&w, "Not connected", "No networks found, try another scan", false, false, true);

    w.count = 2;
    w.nearby[0] = (hal_wifi_ap_t){.ssid = "Attic", .secured = true};
    w.nearby[1] = (hal_wifi_ap_t){.ssid = "Cafe"};
    row(&w, "Not connected", "", false, false, false);
    assert(settings_view_wifi_listed(&w, 0) && settings_view_wifi_listed(&w, 1) && !settings_view_wifi_listed(&w, 2));

    snprintf(w.st.ssid, sizeof w.st.ssid, "Attic");
    snprintf(w.st.ip, sizeof w.st.ip, "10.0.0.7");
    w.st.state = HAL_WIFI_CONNECTING;
    row(&w, "Attic", "Connecting...", false, false, false);
    assert(!settings_view_wifi_listed(&w, 0) && settings_view_wifi_listed(&w, 1));
    w.st.state = HAL_WIFI_CONNECTED;
    row(&w, "Attic", "Connected, 10.0.0.7", false, true, false);
    w.count = 0;   /* a scan that found nothing leaves the connection's own buttons in the row */
    row(&w, "Attic", "Connected, 10.0.0.7", false, true, false);
    w.count = 2;
    w.st.state = HAL_WIFI_FAILED_AUTH;
    row(&w, "Attic", "Wrong password", true, false, false);
    assert(settings_view_wifi_listed(&w, 0));   /* to try again */
    w.st.state = HAL_WIFI_FAILED_NOT_FOUND;
    row(&w, "Attic", "Network not found", true, false, false);

    /* without storage nothing is saved, so a locked network asks and an open one joins */
    assert(settings_view_wifi_tap(&w, 0) == SETTINGS_WIFI_ASK && settings_view_wifi_tap(&w, 1) == SETTINGS_WIFI_JOIN_OPEN);
}

static void test_join(void)
{
    hal_wifi_status_t st = {.state = HAL_WIFI_FAILED_AUTH, .ssid = "Other"};
    settings_wifi_join_t j = settings_view_wifi_join(&st, "Attic");   /* what an older attempt said does not count */
    assert(!j.over && !j.warn && strcmp(j.text, "Connecting...") == 0);
    snprintf(st.ssid, sizeof st.ssid, "Attic");
    j = settings_view_wifi_join(&st, "Attic");
    assert(j.over && j.warn && !j.connected && strcmp(j.text, "Wrong password") == 0);
    st.state = HAL_WIFI_FAILED_NOT_FOUND;
    j = settings_view_wifi_join(&st, "Attic");
    assert(j.over && j.warn && strcmp(j.text, "Network not found") == 0);
    st.state = HAL_WIFI_CONNECTING;
    j = settings_view_wifi_join(&st, "Attic");
    assert(!j.over);
    st.state = HAL_WIFI_CONNECTED;
    j = settings_view_wifi_join(&st, "Attic");
    assert(j.over && j.connected && !j.warn);
}

static void printer(const printer_creds_t *c, const printer_link_rec_t *l, const char *name, const char *status,
                    settings_printer_offer_t offer)
{
    settings_printer_row_t r;
    settings_view_printer(c, l, &r);
    assert(strcmp(r.name, name) == 0 && r.offer == offer);
    assert(status == nullptr ? r.status == nullptr : r.status != nullptr && strcmp(r.status, status) == 0);
}

static void test_printer(void)
{
    static printer_creds_t c = {.set = true};
    static printer_link_rec_t l;
    /* just signed in: nothing is known yet, whatever the link last said */
    printer(&c, nullptr, "Looking for your printer", nullptr, SETTINGS_PRINTER_NOTHING);
    l.state = PRINTER_LINK_OFF;
    printer(&c, &l, "Looking for your printer", nullptr, SETTINGS_PRINTER_NOTHING);
    l.state = PRINTER_LINK_CHOOSE;
    printer(&c, &l, "Choose your printer", nullptr, SETTINGS_PRINTER_CHOOSE);
    l.state = PRINTER_LINK_NO_PRINTER;
    printer(&c, &l, "No printer on this account", nullptr, SETTINGS_PRINTER_RETRY);
    l.state = PRINTER_LINK_UNREACHABLE;
    printer(&c, &l, "Cannot reach Bambu", nullptr, SETTINGS_PRINTER_RETRY);
    snprintf(c.serial, sizeof c.serial, "22E8AB123456789");
    snprintf(c.name, sizeof c.name, "Bambu Lab P2S");
    printer(&c, nullptr, "Bambu Lab P2S", "Connecting...", SETTINGS_PRINTER_NOTHING);
    l.state = PRINTER_LINK_DOWN;
    printer(&c, &l, "Bambu Lab P2S", "Connecting...", SETTINGS_PRINTER_NOTHING);
    l.state = PRINTER_LINK_ONLINE;
    printer(&c, &l, "Bambu Lab P2S", "Connected", SETTINGS_PRINTER_NOTHING);
    l.state = PRINTER_LINK_REFUSED;
    printer(&c, &l, "Bambu Lab P2S", "Signed out", SETTINGS_PRINTER_NOTHING);

    printer_message_t m;
    settings_view_pairing_over(PAIRING_ENDED_TRIES, &m);
    assert(strcmp(m.sentence, "Wrong number") == 0);
    settings_view_pairing_over(PAIRING_ENDED_TIME, &m);
    assert(strcmp(m.sentence, "Time is up") == 0);
}

static void test_log_and_card(void)
{
    char t[40];
    settings_view_log_saved(t, sizeof t, 0, 0);
    assert(strcmp(t, "Nothing yet") == 0);
    settings_view_log_saved(t, sizeof t, 100, 1);
    assert(strcmp(t, "1 KB, 1 day") == 0);
    settings_view_log_saved(t, sizeof t, 3'355'443, 6);
    assert(strcmp(t, "3.2 MB, 6 days") == 0);
    settings_view_log_saved(t, sizeof t, 48ULL << 20, 71);
    assert(strcmp(t, "48 MB, 71 days") == 0);
    settings_view_log_saved(t, sizeof t, 2048, 0);
    assert(strcmp(t, "2 KB") == 0);
    settings_view_card(t, sizeof t, false, false, 0, 0);
    assert(strcmp(t, "--") == 0);
    settings_view_card(t, sizeof t, true, false, 0, 0);
    assert(strcmp(t, "None") == 0);
    settings_view_card(t, sizeof t, true, true, 31'902'400'000, 31'800'000'000);
    assert(strcmp(t, "32 GB, 31 GB free") == 0);
    settings_view_card(t, sizeof t, true, true, 31'902'400'000, 40'000'000);
    assert(strcmp(t, "32 GB, 40 MB free") == 0);
}

int main(void)
{
    test_times();
    test_totals();
    test_hours();
    test_date();
    test_places();
    test_heat();
    test_pages();
    test_wifi();
    test_join();
    test_printer();
    test_log_and_card();
    printf("test_settings_view: ok\n");
    return 0;
}
