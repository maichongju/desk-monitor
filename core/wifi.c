#include "wifi.h"

#include <stdio.h>
#include <string.h>

void wifi_init(wifi_t *w, const hal_wifi_t *radio, const hal_kv_t *kv)
{
    *w = (wifi_t){.radio = radio, .kv = kv};
    radio->status(radio->ctx, &w->st);
}

static bool saved_ssid(const wifi_t *w, char *out, size_t cap)
{
    return w->kv != nullptr && w->kv->get_str(w->kv->ctx, WIFI_KEY_SSID, out, cap) && out[0] != '\0';
}

bool wifi_is_saved(const wifi_t *w, const char *ssid)
{
    char saved[HAL_WIFI_SSID_MAX + 1];
    return saved_ssid(w, saved, sizeof saved) && strcmp(saved, ssid) == 0;
}

/* The radio answers on the next poll, so show "connecting" now; an old failure would otherwise be read as the
 * answer to this join. */
static void begin_join(wifi_t *w, const char *ssid)
{
    w->st = (hal_wifi_status_t){.state = HAL_WIFI_CONNECTING};
    snprintf(w->st.ssid, sizeof w->st.ssid, "%s", ssid);
    w->revision++;
}

bool wifi_join(wifi_t *w, const char *ssid, const char *password)
{
    if (password == nullptr) {
        password = "";
    }
    if (!w->radio->connect(w->radio->ctx, ssid, password)) {
        return false;
    }
    snprintf(w->pending_ssid, sizeof w->pending_ssid, "%s", ssid);
    snprintf(w->pending_pass, sizeof w->pending_pass, "%s", password);
    begin_join(w, ssid);
    return true;
}

bool wifi_join_saved(wifi_t *w, const char *ssid)
{
    char pass[HAL_WIFI_PASS_MAX + 1] = "";
    if (!wifi_is_saved(w, ssid)) {
        return false;
    }
    (void)w->kv->get_str(w->kv->ctx, WIFI_KEY_PASS, pass, sizeof pass);   /* an open network saves no password */
    bool ok = w->radio->connect(w->radio->ctx, ssid, pass);
    memset(pass, 0, sizeof pass);
    w->pending_ssid[0] = w->pending_pass[0] = '\0';   /* already saved */
    if (ok) {
        begin_join(w, ssid);
    }
    return ok;
}

bool wifi_restore(wifi_t *w)
{
    char ssid[HAL_WIFI_SSID_MAX + 1];
    hal_wifi_status_t st;
    w->radio->status(w->radio->ctx, &st);
    if (st.state == HAL_WIFI_CONNECTED || st.state == HAL_WIFI_CONNECTING || !saved_ssid(w, ssid, sizeof ssid)) {
        return false;
    }
    return wifi_join_saved(w, ssid);
}

bool wifi_scan(wifi_t *w)
{
    if (!w->radio->scan_start(w->radio->ctx)) {
        return false;
    }
    w->scanning = true;
    w->revision++;
    return true;
}

/* Strongest first; ties by name so the order does not jump between scans. */
static int stronger(const hal_wifi_ap_t *a, const hal_wifi_ap_t *b)
{
    if (a->rssi != b->rssi) {
        return b->rssi - a->rssi;
    }
    return strcmp(a->ssid, b->ssid);
}

/* Drops empty names and repeats of a name (a router that sends on both bands keeps its stronger band),
 * then orders the rest. The lists are short, so an insertion sort is plenty. */
static size_t tidy(const hal_wifi_ap_t *in, size_t n, hal_wifi_ap_t *out)
{
    size_t m = 0;
    for (size_t i = 0; i < n; i++) {
        if (in[i].ssid[0] == '\0') {
            continue;
        }
        size_t dup = m;
        for (size_t j = 0; j < m; j++) {
            if (strcmp(out[j].ssid, in[i].ssid) == 0) {
                dup = j;
                break;
            }
        }
        if (dup < m) {
            if (in[i].rssi > out[dup].rssi) {
                out[dup] = in[i];
            }
        } else {
            out[m++] = in[i];
        }
    }
    for (size_t i = 1; i < m; i++) {
        hal_wifi_ap_t cur = out[i];
        size_t j = i;
        while (j > 0 && stronger(&cur, &out[j - 1]) < 0) {
            out[j] = out[j - 1];
            j--;
        }
        out[j] = cur;
    }
    return m;
}

static void save_joined(wifi_t *w)
{
    if (w->kv != nullptr) {
        (void)w->kv->set_str(w->kv->ctx, WIFI_KEY_SSID, w->pending_ssid);
        (void)w->kv->set_str(w->kv->ctx, WIFI_KEY_PASS, w->pending_pass);
        (void)w->kv->commit(w->kv->ctx);
    }
    memset(w->pending_pass, 0, sizeof w->pending_pass);
    w->pending_ssid[0] = '\0';
}

void wifi_poll(wifi_t *w)
{
    hal_wifi_ap_t found[HAL_WIFI_SCAN_MAX];
    size_t n = 0;
    if (w->radio->scan_take(w->radio->ctx, found, HAL_WIFI_SCAN_MAX, &n)) {
        w->count = tidy(found, n, w->nearby);
        w->scanning = false;
        w->scanned = true;
        w->revision++;
    }

    hal_wifi_status_t st;
    w->radio->status(w->radio->ctx, &st);
    if (st.state != w->st.state || strcmp(st.ssid, w->st.ssid) != 0) {
        w->revision++;
    }
    w->st = st;
    if (w->pending_ssid[0] != '\0') {
        if (st.state == HAL_WIFI_CONNECTED && strcmp(st.ssid, w->pending_ssid) == 0) {
            save_joined(w);
        } else if (st.state != HAL_WIFI_CONNECTING) {
            w->pending_ssid[0] = '\0';   /* refused, or dropped: nothing to remember */
            memset(w->pending_pass, 0, sizeof w->pending_pass);
        }
    }
}

void wifi_disconnect(wifi_t *w)
{
    w->radio->disconnect(w->radio->ctx);
    w->pending_ssid[0] = '\0';
    memset(w->pending_pass, 0, sizeof w->pending_pass);
    wifi_poll(w);
}

void wifi_forget(wifi_t *w)
{
    wifi_disconnect(w);
    if (w->kv != nullptr) {
        (void)w->kv->set_str(w->kv->ctx, WIFI_KEY_SSID, "");
        (void)w->kv->set_str(w->kv->ctx, WIFI_KEY_PASS, "");
        (void)w->kv->commit(w->kv->ctx);
    }
    w->revision++;
}

int wifi_bars(int8_t rssi)
{
    if (rssi >= -55) {
        return 4;
    }
    if (rssi >= -67) {
        return 3;
    }
    return rssi >= -78 ? 2 : 1;
}

const char *wifi_band(uint8_t channel)
{
    return channel >= 32 ? "5 GHz" : "2.4 GHz";
}
