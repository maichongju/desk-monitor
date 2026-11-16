#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "hal_sim.h"
#include "printer/bambu_report.h"
#include "printer/plate_pic.h"

/* A token made up for the test (see test_printer_creds.c): uid "1234567890", exp 1800000000. Not a real one. */
#define TOKEN "eyJhbGciOiJSUzI1NiIsInR5cCI6IkpXVCJ9.eyJ1aWQiOiIxMjM0NTY3ODkwIiwiZXhwIjoxODAwMDAwMDAwfQ.AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8gISIjJCUmJygpKissLS4vMDEyMzQ1Njc4OTo7PD0-P0BBQkNERUZHSElKS0xNTk9QUVJTVFVWV1hZWltcXV5f"
#define SERIAL "22E8AA000000001"

static const char JOB[] =
    "{\"context\":{\"plates\":[{\"index\":1,\"thumbnail\":{\"url\":\"https://store.example.test/p1.png\"}},"
    "{\"index\":2,\"thumbnail\":{\"url\":\"https://store.example.test/p2.png?sig=abc\"}},"
    "{\"index\":3,\"thumbnail\":{\"url\":\"http://store.example.test/p3.png\"}}]}}";

/* A tiny but valid-looking PNG: the signature and enough bytes after it. */
static uint8_t PNG[64] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A, 1, 2, 3};

static struct {
    int  calls;
    char urls[8][200];
    char auth[8][64];     /* the first characters of the Authorization header, if any */
    bool has_auth[8];
    bool job_fails, png_not_png, png_too_big;
} net;

static hal_http_result_t fake_get(void *ctx, const hal_http_req_t *req, hal_http_sink_t sink, void *user)
{
    (void)ctx;
    int i = net.calls < 8 ? net.calls : 7;
    snprintf(net.urls[i], sizeof net.urls[i], "%s", req->url);
    net.has_auth[i] = false;
    for (const char *const *h = req->headers; h != nullptr && *h != nullptr; h++) {
        if (strncmp(*h, "Authorization: Bearer ", 22) == 0) {
            net.has_auth[i] = true;
            snprintf(net.auth[i], sizeof net.auth[i], "%.20s", *h + 22);
        }
        assert(strstr(*h, "Mozilla") == nullptr);   /* an honest client name */
    }
    net.calls++;
    if (strstr(req->url, "/user/task/") != nullptr) {
        if (net.job_fails) {
            return (hal_http_result_t){.err = HAL_HTTP_ERR_STATUS, .status = 403};
        }
        return sink(user, JOB, strlen(JOB)) ? (hal_http_result_t){.err = HAL_HTTP_OK, .status = 200}
                                            : (hal_http_result_t){.err = HAL_HTTP_ERR_ABORTED};
    }
    if (net.png_too_big) {
        static uint8_t big[1024];
        memcpy(big, PNG, 11);
        for (size_t i = 0; i < PLATE_PNG_MAX / sizeof big + 2; i++) {
            if (!sink(user, big, sizeof big)) {
                return (hal_http_result_t){.err = HAL_HTTP_ERR_ABORTED};
            }
        }
        return (hal_http_result_t){.err = HAL_HTTP_OK, .status = 200};
    }
    const char *html = "<html>not a picture, and more than thirty-three bytes long</html>";
    if (net.png_not_png) {
        return sink(user, html, strlen(html)) ? (hal_http_result_t){.err = HAL_HTTP_OK, .status = 200}
                                              : (hal_http_result_t){.err = HAL_HTTP_ERR_ABORTED};
    }
    return sink(user, PNG, sizeof PNG) ? (hal_http_result_t){.err = HAL_HTTP_OK, .status = 200}
                                       : (hal_http_result_t){.err = HAL_HTTP_ERR_ABORTED};
}

static uint32_t fake_now = 1'000;
static uint32_t clk_now(void *ctx)
{
    (void)ctx;
    return fake_now;
}
static int64_t clk_unix(void *ctx)
{
    (void)ctx;
    return 1'700'000'000;   /* before the token's expiry */
}

static int64_t clk_late(void *ctx)
{
    (void)ctx;
    return 1'900'000'000;   /* after it */
}

static const hal_clock_t late_clock = {.now_ms = clk_now, .unix_s = clk_late};
static const hal_clock_t clock_ = {.now_ms = clk_now, .unix_s = clk_unix};
static const hal_http_t http_ = {.get = fake_get};
static hal_sim_kv_t kv;
static store_t store;
static printer_rec_t body;
static plate_pic_t pic;
static plate_fetch_t fetch;
static uint8_t buf_a[PLATE_PNG_MAX], buf_b[PLATE_PNG_MAX];

static void publish_rec(const char *report)
{
    printer_rec_t r;
    if (!store_read(&store, STORE_PRINTER, &r, sizeof r, fake_now, nullptr)) {
        printer_rec_init(&r);
    }
    assert(bambu_report_apply(&r, report, strlen(report)) == BAMBU_REPORT_APPLIED);
    assert(store_publish(&store, STORE_PRINTER, &r, sizeof r, SRC_LIVE, fake_now));
}

static void reset(bool with_creds)
{
    memset(&net, 0, sizeof net);
    hal_sim_kv_open(&kv, nullptr);
    printer_creds_forget(&kv.kv);
    if (with_creds) {
        printer_creds_t c;
        assert(printer_creds_make(&c, TOKEN, SERIAL, PRINTER_REGION_GLOBAL) == PRINTER_CREDS_OK);
        assert(printer_creds_save(&kv.kv, &c));
    }
    store_init(&store, nullptr);
    assert(store_bind(&store, STORE_PRINTER, &body, sizeof body, PRINTER_MAX_AGE_MS));
    plate_pic_init(&pic, buf_a, buf_b);
    plate_fetch_init(&fetch, &http_, &clock_, &kv.kv, &store, &pic);
}

static void test_urls(void)
{
    char u[200];
    assert(plate_task_url(u, sizeof u, PRINTER_REGION_GLOBAL, "12345") > 0);
    assert(strcmp(u, "https://api.bambulab.com/v1/iot-service/api/user/task/12345") == 0);
    assert(plate_task_url(u, sizeof u, PRINTER_REGION_CN, "9") > 0 && strstr(u, "api.bambulab.cn") != nullptr);
    char tiny[20];
    assert(plate_task_url(tiny, sizeof tiny, PRINTER_REGION_GLOBAL, "12345") == 0);

    assert(plate_thumb_url(JOB, sizeof JOB - 1, 1, u, sizeof u) && strcmp(u, "https://store.example.test/p1.png") == 0);
    assert(plate_thumb_url(JOB, sizeof JOB - 1, 2, u, sizeof u) && strstr(u, "?sig=abc") != nullptr);
    assert(!plate_thumb_url(JOB, sizeof JOB - 1, 3, u, sizeof u));     /* not https */
    assert(!plate_thumb_url(JOB, sizeof JOB - 1, 4, u, sizeof u));     /* no such plate */
    assert(!plate_thumb_url(JOB, sizeof JOB - 1, 2, u, 10));           /* does not fit */
    assert(!plate_thumb_url("{}", 2, 1, u, sizeof u));
}

static void test_report_fields(void)
{
    printer_rec_t r;
    printer_rec_init(&r);
    assert(r.task_id[0] == '\0' && r.plate == 0);
    assert(bambu_report_apply(&r, "{\"print\":{\"task_id\":\"555\",\"gcode_file\":\"/data/Metadata/plate_3.gcode\"}}", 76) ==
           BAMBU_REPORT_APPLIED);
    assert(strcmp(r.task_id, "555") == 0 && r.plate == 3);
    const char *a = "{\"print\":{\"plate_idx\":\"2\"}}";
    assert(bambu_report_apply(&r, a, strlen(a)) == BAMBU_REPORT_APPLIED && r.plate == 2);
    const char *b = "{\"print\":{\"task_id\":\"556\"}}";   /* a new job: its plate is not the old one's */
    assert(bambu_report_apply(&r, b, strlen(b)) == BAMBU_REPORT_APPLIED && strcmp(r.task_id, "556") == 0 && r.plate == 0);
    const char *c = "{\"print\":{\"task_id\":\"0\"}}";     /* "0" is a print from the SD card: nothing changes */
    assert(bambu_report_apply(&r, c, strlen(c)) == BAMBU_REPORT_APPLIED && strcmp(r.task_id, "556") == 0);
}

static void test_fetch(void)
{
    /* nothing printing: nothing asked */
    reset(true);
    assert(net_succeeded(plate_fetch_run(&fetch)) && net.calls == 0);

    /* a job without a plate yet waits */
    publish_rec("{\"print\":{\"gcode_state\":\"RUNNING\",\"task_id\":\"555\"}}");
    assert(net_succeeded(plate_fetch_run(&fetch)) && net.calls == 0);

    /* the plate arrives: the job is asked for with the token, the picture without it */
    publish_rec("{\"print\":{\"plate_idx\":\"2\"}}");
    assert(net_succeeded(plate_fetch_run(&fetch)));
    assert(net.calls == 2);
    assert(strcmp(net.urls[0], "https://api.bambulab.com/v1/iot-service/api/user/task/555") == 0);
    assert(net.has_auth[0] && strncmp(net.auth[0], "eyJhbGci", 8) == 0);
    assert(strcmp(net.urls[1], "https://store.example.test/p2.png?sig=abc") == 0);
    assert(!net.has_auth[1]);
    size_t len;
    uint32_t v0;
    const uint8_t *png = plate_pic_get(&pic, &len, &v0);
    assert(png != nullptr && len == sizeof PNG && memcmp(png, PNG, sizeof PNG) == 0 && v0 == 1);

    /* the same job again: nothing more is asked */
    assert(net_succeeded(plate_fetch_run(&fetch)) && net.calls == 2);

    /* a new job: a new picture, in the other buffer */
    publish_rec("{\"print\":{\"task_id\":\"556\",\"plate_idx\":1}}");
    const uint8_t *before = png;
    assert(net_succeeded(plate_fetch_run(&fetch)) && net.calls == 4);
    uint32_t v1;
    png = plate_pic_get(&pic, &len, &v1);
    assert(png != nullptr && png != before && v1 == v0 + 1);

    /* a print from the SD card: the picture goes */
    publish_rec("{\"print\":{\"task_id\":\"0\"}}");
    printer_rec_t r;
    assert(store_read(&store, STORE_PRINTER, &r, sizeof r, fake_now, nullptr));
    r.task_id[0] = '\0';
    assert(store_publish(&store, STORE_PRINTER, &r, sizeof r, SRC_LIVE, fake_now));
    assert(net_succeeded(plate_fetch_run(&fetch)));
    assert(plate_pic_get(&pic, &len, nullptr) == nullptr && len == 0);
}

static void test_failures(void)
{
    /* no printer set up: nothing asked, and nothing to retry */
    reset(false);
    publish_rec("{\"print\":{\"task_id\":\"555\",\"plate_idx\":1}}");
    assert(net_succeeded(plate_fetch_run(&fetch)) && net.calls == 0);

    /* the cloud refuses: the job fails (so the scheduler backs it off) and no picture appears */
    reset(true);
    publish_rec("{\"print\":{\"task_id\":\"555\",\"plate_idx\":1}}");
    net.job_fails = true;
    assert(!net_succeeded(plate_fetch_run(&fetch)));
    size_t len;
    assert(plate_pic_get(&pic, &len, nullptr) == nullptr);
    net.job_fails = false;

    /* a plate the job does not have */
    publish_rec("{\"print\":{\"plate_idx\":9}}");
    assert(!net_succeeded(plate_fetch_run(&fetch)));

    /* something that is not a PNG, and one that is too large, are refused */
    publish_rec("{\"print\":{\"plate_idx\":1}}");
    net.png_not_png = true;
    assert(!net_succeeded(plate_fetch_run(&fetch)) && plate_pic_get(&pic, &len, nullptr) == nullptr);
    net.png_not_png = false;
    net.png_too_big = true;
    assert(!net_succeeded(plate_fetch_run(&fetch)) && plate_pic_get(&pic, &len, nullptr) == nullptr);
    net.png_too_big = false;
    assert(net_succeeded(plate_fetch_run(&fetch)) && plate_pic_get(&pic, &len, nullptr) != nullptr);

    /* a token past its expiry is not sent anywhere */
    reset(true);
    publish_rec("{\"print\":{\"task_id\":\"555\",\"plate_idx\":1}}");
    plate_fetch_t *f2 = &fetch;
    plate_fetch_init(f2, &http_, &late_clock, &kv.kv, &store, &pic);
    assert(net_succeeded(plate_fetch_run(f2)) && net.calls == 0);
}

static void test_put(void)
{
    reset(true);
    size_t len;
    assert(!plate_pic_put(&pic, "1", 1, (const uint8_t *)"not a png at all, certainly not one......", 40));
    assert(plate_pic_put(&pic, "7", 1, PNG, sizeof PNG));
    assert(plate_pic_get(&pic, &len, nullptr) != nullptr && len == sizeof PNG && strcmp(pic.task, "7") == 0);
}

int main(void)
{
    test_urls();
    test_report_fields();
    test_fetch();
    test_failures();
    test_put();
    printf("test_plate_pic OK\n");
    return 0;
}
