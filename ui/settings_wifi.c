/* Wi-Fi, a category of Settings: the connection, the networks nearby, and the two buttons for one that is not listed. What
 * the first row says is in core/settings_view.c. */
#include "settings_blocks.h"

#include "settings_view.h"
#include "text.h"

constexpr int BARS = 4;
constexpr int BAR_W = 5;
constexpr int BAR_STEP_X = 8;
constexpr int BAR_STEP_H = 6;
constexpr int BAND_W = 100;

static struct {
    wifi_t  *wifi;
    uint32_t revision;   /* on screen */
    bool     asking;     /* whether to forget the network */
} wf;

void settings_page_set_wifi(wifi_t *wifi)
{
    wf.wifi = wifi;
}

void settings_page_open_wifi(const char *ssid)
{
    if (wf.wifi != nullptr) {
        settings_wifi_join_open(wf.wifi, ssid);
    }
}

const char *settings_wifi_address(void)
{
    return wf.wifi != nullptr && wf.wifi->st.state == HAL_WIFI_CONNECTED ? wf.wifi->st.ip : nullptr;
}

/* ---- touches ---- */

static void scan_clicked(lv_event_t *e)
{
    (void)e;
    (void)wifi_scan(wf.wifi);
    settings_pane_redraw();
}

static void name_clicked(lv_event_t *e)
{
    (void)e;
    settings_wifi_join_open(wf.wifi, nullptr);
}

static void disconnect_clicked(lv_event_t *e)
{
    (void)e;
    wifi_disconnect(wf.wifi);
}

static void ask(bool on)
{
    wf.asking = on;
    settings_pane_redraw();
}

static void forget_clicked(lv_event_t *e)
{
    (void)e;
    ask(true);
}

static void cancel_clicked(lv_event_t *e)
{
    (void)e;
    ask(false);
}

static void sure_clicked(lv_event_t *e)
{
    (void)e;
    wifi_forget(wf.wifi);
    ask(false);
}

static void network_clicked(lv_event_t *e)
{
    size_t i = (size_t)(uintptr_t)lv_event_get_user_data(e);
    if (i >= wf.wifi->count) {
        return;
    }
    const char *ssid = wf.wifi->nearby[i].ssid;
    switch (settings_view_wifi_tap(wf.wifi, i)) {
    case SETTINGS_WIFI_JOIN_SAVED:
        (void)wifi_join_saved(wf.wifi, ssid);
        break;
    case SETTINGS_WIFI_JOIN_OPEN:
        (void)wifi_join(wf.wifi, ssid, nullptr);
        break;
    case SETTINGS_WIFI_ASK:
        settings_wifi_join_open(wf.wifi, ssid);
        break;
    }
}

/* ---- rows ---- */

static void add_scan(lv_obj_t *row)
{
    bool busy = wf.wifi->scanning;
    lv_obj_t *scan = settings_button(row, CONTROLS_NORMAL, ICON_RELOAD, busy ? "Scanning..." : "Scan", scan_clicked);
    if (busy) {
        controls_button_disable(scan);
    }
    (void)settings_button(row, CONTROLS_NORMAL, CONTROLS_NO_ICON, "Type a name", name_clicked);
}

static void add_bars(lv_obj_t *slot, int lit)
{
    lv_obj_t *bars = lv_obj_create(slot);
    lv_obj_remove_style_all(bars);
    lv_obj_set_clickable(bars, false);
    lv_obj_set_size(bars, BARS * BAR_STEP_X - (BAR_STEP_X - BAR_W) + 1, BARS * BAR_STEP_H);
    for (int i = 0; i < BARS; i++) {
        int h = (i + 1) * BAR_STEP_H;
        lv_obj_t *bar = lv_obj_create(bars);
        lv_obj_remove_style_all(bar);
        lv_obj_set_clickable(bar, false);
        lv_obj_set_pos(bar, i * BAR_STEP_X, BARS * BAR_STEP_H - h);
        lv_obj_set_size(bar, BAR_W, h);
        lv_obj_set_style_radius(bar, 2, 0);
        lv_obj_set_style_bg_color(bar, i < lit ? STYLE_TEXT : STYLE_SIGNAL_OFF, 0);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    }
}

static void add_network(lv_obj_t *pane, size_t i)
{
    const hal_wifi_ap_t *ap = &wf.wifi->nearby[i];
    lv_obj_t *row = settings_row(pane, ap->ssid, nullptr), *slot = controls_row_slot(row);
    lv_obj_add_event_cb(row, network_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
    if (ap->secured) {
        (void)icon_create(slot, ICON_LOCK, STYLE_ICON_24, STYLE_QUIET);
    }
    lv_obj_t *band = text_create(slot, STYLE_BODY, STYLE_QUIET, wifi_band(ap->channel));
    lv_obj_set_width(band, BAND_W);
    lv_obj_set_style_text_align(band, LV_TEXT_ALIGN_RIGHT, 0);
    add_bars(slot, wifi_bars(ap->rssi));
}

static void add_first(lv_obj_t *pane, const settings_wifi_row_t *first)
{
    if (wf.asking && first->connected) {
        char question[HAL_WIFI_SSID_MAX + 16];
        lv_snprintf(question, sizeof question, "Forget %s?", first->name);
        settings_ask_row(pane, question, "You will need its password to join again", "Forget", cancel_clicked, sure_clicked);
        return;
    }
    lv_obj_t *row = settings_row(pane, first->name, first->note[0] != '\0' ? first->note : nullptr);
    if (first->warn) {
        text_set_color(controls_row_note(row), STYLE_WARNING);
    }
    if (first->connected) {
        (void)settings_button(row, CONTROLS_NORMAL, CONTROLS_NO_ICON, "Disconnect", disconnect_clicked);
        (void)settings_button(row, CONTROLS_DANGER, CONTROLS_NO_ICON, "Forget", forget_clicked);
    } else if (first->scan_here) {
        add_scan(row);
    }
}

static void build(lv_obj_t *pane)
{
    if (wf.wifi == nullptr) {
        return;
    }
    settings_wifi_row_t first;
    settings_view_wifi(wf.wifi, &first);
    wf.revision = wifi_revision(wf.wifi);
    add_first(pane, &first);
    for (size_t i = 0; i < wf.wifi->count; i++) {
        if (settings_view_wifi_listed(wf.wifi, i)) {
            add_network(pane, i);
        }
    }
    if (!first.scan_here) {
        add_scan(settings_row(pane, "Another network", nullptr));
    }
}

static void enter(void)
{
    if (wf.wifi != nullptr) {
        (void)wifi_scan(wf.wifi);   /* a fresh list each time the category is opened */
    }
}

static void leave(void)
{
    wf.asking = false;
}

static void refresh(void)
{
    if (wf.wifi != nullptr && wifi_revision(wf.wifi) != wf.revision) {
        settings_pane_redraw();
    }
}

const settings_pane_t SETTINGS_PANE_WIFI = {.build = build, .enter = enter, .leave = leave, .refresh = refresh};
