#include "printer/plate_pic.h"

#include <stdio.h>
#include <string.h>

#include "base/json.h"

static const uint8_t PNG_SIG[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};

void plate_pic_init(plate_pic_t *p, uint8_t *a, uint8_t *b)
{
    memset(p, 0, sizeof *p);
    p->buf[0] = a;
    p->buf[1] = b;
}

const uint8_t *plate_pic_get(const plate_pic_t *p, size_t *len, uint32_t *version)
{
    unsigned v = atomic_load(&p->version);
    unsigned s = atomic_load(&p->shown);
    if (version != nullptr) {
        *version = v;
    }
    *len = p->len[s];
    return p->len[s] > 0 ? p->buf[s] : nullptr;
}

static bool is_png(const uint8_t *d, size_t len)
{
    return len > 33 && memcmp(d, PNG_SIG, sizeof PNG_SIG) == 0;
}

/* Makes `len` bytes in the hidden buffer the shown picture; len 0 clears it. */
static void publish(plate_pic_t *p, const char *task, int plate, size_t len)
{
    unsigned hidden = 1 - atomic_load(&p->shown);
    p->len[hidden] = len;
    snprintf(p->task, sizeof p->task, "%s", task);
    p->plate = (int16_t)plate;
    atomic_store(&p->shown, hidden);
    atomic_fetch_add(&p->version, 1);
}

bool plate_pic_put(plate_pic_t *p, const char *task, int plate, const uint8_t *png, size_t len)
{
    if (len > PLATE_PNG_MAX || !is_png(png, len)) {
        return false;
    }
    unsigned hidden = 1 - atomic_load(&p->shown);
    memcpy(p->buf[hidden], png, len);
    publish(p, task, plate, len);
    return true;
}

size_t plate_task_url(char *buf, size_t cap, printer_region_t region, const char *task)
{
    int n = snprintf(buf, cap, "%s/v1/iot-service/api/user/task/%s",
                     region == PRINTER_REGION_CN ? "https://api.bambulab.cn" : "https://api.bambulab.com", task);
    return n > 0 && (size_t)n < cap ? (size_t)n : 0;
}

bool plate_thumb_url(const char *json, size_t len, int plate, char *url, size_t cap)
{
    json_t root = json_parse(json, len);
    json_t plates = json_get(json_get(root, "context"), "plates");
    size_t n = json_len(plates);
    for (size_t i = 0; i < n; i++) {
        json_t pl = json_at(plates, i);
        double idx;
        if (!json_num(json_get(pl, "index"), &idx) || (int)idx != plate) {
            continue;
        }
        char u[512];
        if (!json_str(json_get(json_get(pl, "thumbnail"), "url"), u, sizeof u) || strncmp(u, "https://", 8) != 0 ||
            strlen(u) >= cap) {
            return false;
        }
        memcpy(url, u, strlen(u) + 1);
        return true;
    }
    return false;
}

/* ---- the job ---- */

void plate_fetch_init(plate_fetch_t *f, const hal_http_t *http, const hal_clock_t *clock, hal_kv_t *kv,
                      const store_t *store, plate_pic_t *pic)
{
    memset(f, 0, sizeof *f);
    f->http = http;
    f->clock = clock;
    f->kv = kv;
    f->store = store;
    f->pic = pic;
}

static bool json_sink(void *user, const void *data, size_t len)
{
    plate_fetch_t *f = user;
    if (f->json_len + len > sizeof f->json) {
        f->json_over = true;
        return false;
    }
    memcpy(f->json + f->json_len, data, len);
    f->json_len += len;
    return true;
}

static bool png_sink(void *user, const void *data, size_t len)
{
    plate_fetch_t *f = user;
    if (f->png_len + len > PLATE_PNG_MAX) {
        f->png_over = true;
        return false;
    }
    memcpy(f->png_dst + f->png_len, data, len);
    f->png_len += len;
    return true;
}

net_result_t plate_fetch_run(void *user)
{
    plate_fetch_t *f = user;
    printer_rec_t rec;
    uint32_t now = f->clock->now_ms(f->clock->ctx);
    if (!store_read(f->store, STORE_PRINTER, &rec, sizeof rec, now, nullptr)) {
        return net_result(NET_OK);
    }
    plate_pic_t *pic = f->pic;
    if (rec.task_id[0] == '\0') {
        if (pic->task[0] != '\0') {
            publish(pic, "", 0, 0);   /* a print from the SD card has no cloud picture: drop the last one */
        }
        return net_result(NET_OK);
    }
    if (rec.plate <= 0 || (strcmp(rec.task_id, pic->task) == 0 && rec.plate == pic->plate)) {
        return net_result(NET_OK);   /* the plate is not known yet, or the picture is already the right one */
    }

    printer_creds_t creds;
    printer_creds_load(f->kv, &creds);
    int64_t wall = f->clock->unix_s != nullptr ? f->clock->unix_s(f->clock->ctx) : 0;
    if (!creds.set || printer_creds_expired(&creds, wall > 0 ? (uint32_t)wall : 0)) {
        return net_result(NET_OK);
    }

    /* the token goes in one header; it is never logged */
    char auth[PRINTER_TOKEN_MAX + 32];
    snprintf(auth, sizeof auth, "Authorization: Bearer %s", creds.token);
    const char *const headers[] = {"User-Agent: SmartDashboard/0.1", "Accept: application/json", auth, nullptr};
    char url[640];
    if (plate_task_url(url, sizeof url, creds.region, rec.task_id) == 0) {
        memset(auth, 0, sizeof auth);
        return net_result(NET_OK);
    }
    f->json_len = 0;
    f->json_over = false;
    hal_http_result_t r = f->http->get(f->http->ctx, &(hal_http_req_t){.url = url, .headers = headers,
                                                                         .timeout_ms = PLATE_HTTP_TIMEOUT_MS},
                                       json_sink, f);
    memset(auth, 0, sizeof auth);
    memset(&creds, 0, sizeof creds);
    if (r.err != HAL_HTTP_OK || f->json_over) {
        net_result_t bad = net_from_http(r);
        return bad.status == NET_OK ? net_result(NET_BAD_REPLY) : bad;
    }
    if (!plate_thumb_url(f->json, f->json_len, rec.plate, url, sizeof url)) {
        return net_result(NET_BAD_REPLY);
    }

    /* the picture comes from Bambu's storage, which wants no sign-in: the token is not sent there */
    const char *const plain[] = {"User-Agent: SmartDashboard/0.1", nullptr};
    f->png_len = 0;
    f->png_over = false;
    f->png_dst = pic->buf[1 - atomic_load(&pic->shown)];
    r = f->http->get(f->http->ctx, &(hal_http_req_t){.url = url, .headers = plain, .timeout_ms = PLATE_HTTP_TIMEOUT_MS},
                     png_sink, f);
    if (r.err != HAL_HTTP_OK || f->png_over) {
        net_result_t bad = net_from_http(r);
        return bad.status == NET_OK ? net_result(NET_BAD_REPLY) : bad;
    }
    if (!is_png(f->png_dst, f->png_len)) {
        return net_result(NET_BAD_REPLY);
    }
    publish(pic, rec.task_id, rec.plate, f->png_len);
    return net_result(NET_OK);
}
