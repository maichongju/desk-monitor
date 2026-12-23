#include "settings_view.h"

#include <stdio.h>
#include <string.h>

#include "clockfmt.h"

constexpr int DAY_MINUTES = 24 * 60;

/* ---- times of day ---- */

void settings_view_time(char *buf, size_t cap, int minutes, bool use24)
{
    char time[16], half[4];
    clockfmt_time(time, sizeof time, half, sizeof half, minutes / 60, minutes % 60, use24);
    snprintf(buf, cap, "%s%s%s", time, half[0] != '\0' ? " " : "", half);
}

void settings_view_range(char *buf, size_t cap, int from, int to, bool use24)
{
    char a[24], b[24];
    settings_view_time(a, sizeof a, from, use24);
    settings_view_time(b, sizeof b, to, use24);
    snprintf(buf, cap, "%s to %s", a, b);
}

void settings_view_total(char *buf, size_t cap, const char *word, int from, int to)
{
    int total = (to - from + DAY_MINUTES) % DAY_MINUTES, h = total / 60, m = total % 60;
    if (total == 0) {
        snprintf(buf, cap, "Never %s", strcmp(word, "Off") == 0 ? "off" : "on");
    } else if (h == 0) {
        snprintf(buf, cap, "%s for %d min", word, m);
    } else if (m == 0) {
        snprintf(buf, cap, "%s for %d hour%s", word, h, h == 1 ? "" : "s");
    } else {
        snprintf(buf, cap, "%s for %d h %d min", word, h, m);
    }
}

int settings_view_hour_row(int hour, bool use24)
{
    return use24 ? hour : (hour + 11) % 12;
}

int settings_view_hour_of(int row, bool pm, bool use24)
{
    return use24 ? row : (row + 1) % 12 + (pm ? 12 : 0);
}

/* ---- the manual clock ---- */

void settings_view_date(char *buf, size_t cap, const wall_time_t *t, bool use24)
{
    char time[24];
    settings_view_time(time, sizeof time, t->hour * 60 + t->minute, use24);
    snprintf(buf, cap, "%d %.3s %d, %s", t->day, clockfmt_month(t->month), t->year, time);
}

int settings_view_day(int year, int month, int day)
{
    int last = manual_clock_days_in_month(year, month);
    return day > last ? last : day;
}

/* ---- places ---- */

void settings_view_place(char *buf, size_t cap, const place_info_t *p)
{
    place_info_t brief = *p;
    brief.region[0] = '\0';
    if (strcmp(brief.country, brief.place.name) == 0) {
        brief.country[0] = '\0';
    }
    (void)place_label(&brief, buf, cap);
}

void settings_view_place_rest(char *buf, size_t cap, const place_info_t *p)
{
    place_info_t rest = *p;
    rest.place.name[0] = '\0';
    if (strcmp(rest.region, p->place.name) == 0) {
        rest.region[0] = '\0';
    }
    (void)place_label(&rest, buf, cap);
}

/* ---- the heat limit ---- */

void settings_view_heat(char *buf, size_t cap, int step, bool fahrenheit)
{
    settings_t limit = {.v.pc_hot = step};
    int degrees = settings_pc_hot_degrees(&limit);
    snprintf(buf, cap, "%d\xC2\xB0", fahrenheit ? degrees * 9 / 5 + 32 : degrees);
}

/* ---- the order of the pages ---- */

bool settings_view_move_page(settings_page_t order[SETTINGS_PAGE_COUNT], int place, int by)
{
    int to = place + by;
    if (place < 0 || place >= SETTINGS_PAGE_COUNT || to < 0 || to >= SETTINGS_PAGE_COUNT || to == place) {
        return false;
    }
    settings_page_t page = order[place];
    order[place] = order[to];
    order[to] = page;
    return true;
}

/* ---- Wi-Fi ---- */

static bool joining(const wifi_t *w)
{
    return w->st.state == HAL_WIFI_CONNECTED || w->st.state == HAL_WIFI_CONNECTING;
}

void settings_view_wifi(const wifi_t *w, settings_wifi_row_t *out)
{
    *out = (settings_wifi_row_t){.connected = w->st.state == HAL_WIFI_CONNECTED, .scan_here = w->count == 0 && !joining(w)};
    const char *note = "";
    snprintf(out->name, sizeof out->name, "%s", w->st.ssid);
    switch (w->st.state) {
    case HAL_WIFI_CONNECTED:
        snprintf(out->note, sizeof out->note, "Connected, %s", w->st.ip);
        return;
    case HAL_WIFI_CONNECTING:
        note = "Connecting...";
        break;
    case HAL_WIFI_FAILED_AUTH:
        note = "Wrong password";
        out->warn = true;
        break;
    case HAL_WIFI_FAILED_NOT_FOUND:
        note = "Network not found";
        out->warn = true;
        break;
    default:
        snprintf(out->name, sizeof out->name, "Not connected");
        if (w->count == 0) {
            note = w->scanning ? "Looking for networks..." : w->scanned ? "No networks found, try another scan" : "";
        }
        break;
    }
    snprintf(out->note, sizeof out->note, "%s", note);
}

bool settings_view_wifi_listed(const wifi_t *w, size_t i)
{
    return i < w->count && !(joining(w) && strcmp(w->nearby[i].ssid, w->st.ssid) == 0);
}

settings_wifi_tap_t settings_view_wifi_tap(const wifi_t *w, size_t i)
{
    const hal_wifi_ap_t *ap = &w->nearby[i];
    /* A saved password that was refused does not work the second time either: ask for the new one. */
    bool refused = w->st.state == HAL_WIFI_FAILED_AUTH && strcmp(w->st.ssid, ap->ssid) == 0;
    if (!ap->secured) {
        return SETTINGS_WIFI_JOIN_OPEN;
    }
    return !refused && wifi_is_saved(w, ap->ssid) ? SETTINGS_WIFI_JOIN_SAVED : SETTINGS_WIFI_ASK;
}

settings_wifi_join_t settings_view_wifi_join(const hal_wifi_status_t *st, const char *ssid)
{
    if (strcmp(st->ssid, ssid) == 0) {
        switch (st->state) {
        case HAL_WIFI_CONNECTED:
            return (settings_wifi_join_t){.text = "", .over = true, .connected = true};
        case HAL_WIFI_FAILED_AUTH:
            return (settings_wifi_join_t){.text = "Wrong password", .warn = true, .over = true};
        case HAL_WIFI_FAILED_NOT_FOUND:
            return (settings_wifi_join_t){.text = "Network not found", .warn = true, .over = true};
        default:
            break;
        }
    }
    return (settings_wifi_join_t){.text = "Connecting..."};
}

/* ---- the PC and the printer ---- */

void settings_view_log_saved(char *buf, size_t cap, uint64_t bytes, uint32_t days)
{
    constexpr uint64_t MB = 1024 * 1024;
    if (bytes == 0) {
        snprintf(buf, cap, "Nothing yet");
        return;
    }
    char size[24];
    if (bytes < MB) {
        snprintf(size, sizeof size, "%u KB", (unsigned)((bytes + 1023) / 1024));
    } else if (bytes < 10 * MB) {
        unsigned tenths = (unsigned)((bytes * 10 + MB / 2) / MB);
        snprintf(size, sizeof size, "%u.%u MB", tenths / 10, tenths % 10);
    } else {
        snprintf(size, sizeof size, "%u MB", (unsigned)((bytes + MB / 2) / MB));
    }
    if (days == 0) {
        snprintf(buf, cap, "%s", size);
    } else {
        snprintf(buf, cap, "%s, %u %s", size, (unsigned)days, days == 1 ? "day" : "days");
    }
}

void settings_view_card(char *buf, size_t cap, bool looked, bool card, uint64_t size, uint64_t free_bytes)
{
    constexpr uint64_t GB = 1'000'000'000;   /* as cards are sold */
    if (!looked || !card || size == 0) {
        snprintf(buf, cap, "%s", !looked ? "--" : "None");
    } else if (free_bytes < GB) {
        snprintf(buf, cap, "%u GB, %u MB free", (unsigned)((size + GB / 2) / GB), (unsigned)(free_bytes / 1'000'000));
    } else {
        snprintf(buf, cap, "%u GB, %u GB free", (unsigned)((size + GB / 2) / GB), (unsigned)(free_bytes / GB));
    }
}

void settings_view_pairing_over(pairing_ended_t ended, printer_message_t *out)
{
    const char *sentence = "It is closed", *hint = "Start again to get a new number.";
    if (ended == PAIRING_ENDED_TIME) {
        sentence = "Time is up";
        hint = "The number was valid for two minutes. Start again to get a new one.";
    } else if (ended == PAIRING_ENDED_TRIES) {
        sentence = "Wrong number";
        hint = "It was typed wrong three times. Start again to get a new one.";
    }
    *out = (printer_message_t){sentence, hint, "Start again"};
}

static printer_link_state_t link_state(const printer_creds_t *creds, const printer_link_rec_t *link)
{
    printer_link_state_t state = link != nullptr ? link->state : PRINTER_LINK_DOWN;
    bool chosen = creds->serial[0] != '\0';
    if (state == PRINTER_LINK_OFF || state == PRINTER_LINK_DOWN) {   /* a new sign-in: the link has not looked yet */
        state = chosen ? PRINTER_LINK_CONNECTING : PRINTER_LINK_FINDING;
    }
    return state;
}

void settings_view_printer(const printer_creds_t *creds, const printer_link_rec_t *link, settings_printer_row_t *out)
{
    *out = (settings_printer_row_t){.name = creds->name[0] != '\0' ? creds->name : "Printer"};
    switch (link_state(creds, link)) {
    case PRINTER_LINK_FINDING:
        out->name = "Looking for your printer";
        out->note = "Asking Bambu which printers are on your account";
        break;
    case PRINTER_LINK_CHOOSE:
        out->name = "Choose your printer";
        out->note = "There are several on your account";
        out->offer = SETTINGS_PRINTER_CHOOSE;
        break;
    case PRINTER_LINK_NO_PRINTER:
        out->name = "No printer on this account";
        out->note = "Add it in the Bambu Handy app, then try again";
        out->offer = SETTINGS_PRINTER_RETRY;
        break;
    case PRINTER_LINK_UNREACHABLE:
        out->name = "Cannot reach Bambu";
        out->note = "Trying again in a moment";
        out->offer = SETTINGS_PRINTER_RETRY;
        break;
    case PRINTER_LINK_REFUSED:
        out->note = "Bambu did not accept the saved sign-in";
        out->status = "Signed out";
        break;
    case PRINTER_LINK_ONLINE:
        out->status = "Connected";
        break;
    default:
        out->status = "Connecting...";
        break;
    }
}
