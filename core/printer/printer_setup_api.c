#include "printer/printer_setup_api.h"

#include <stdio.h>
#include <string.h>

#include "base/json.h"

#define PREFIX "/api/printer/"

static int reply(char *out, size_t cap, int status, const char *body)
{
    snprintf(out, cap, "%s", body);
    return status;
}

static int status_reply(const printer_setup_t *s, bool open, char *out, size_t cap)
{
    char mask[PRINTER_SERIAL_MASK_MAX] = "";
    if (s->creds.set) {
        printer_serial_mask(s->creds.serial, mask);   /* never the whole serial */
    }
    snprintf(out, cap, "{\"set\":%s,\"open\":%s,\"serial\":\"%s\",\"name\":\"%s\",\"region\":\"%s\",\"expires\":%u,\"added\":%u}",
             s->creds.set ? "true" : "false", open ? "true" : "false", mask, s->creds.set ? s->creds.name : "",
             s->creds.region == PRINTER_REGION_CN ? "cn" : "global", s->creds.set ? (unsigned)s->creds.expires : 0u,
             s->creds.set ? (unsigned)s->creds.added : 0u);
    return 200;
}

static int setup_reply(printer_setup_t *s, const char *body, size_t body_len, char *out, size_t cap)
{
    if (body == nullptr || body_len == 0 || body_len > PRINTER_SETUP_API_BODY_MAX) {
        return reply(out, cap, 400, "{\"error\":\"bad_json\"}");
    }
    json_t obj = json_parse(body, body_len);
    if (!json_present(obj) || obj.p[0] != '{') {
        return reply(out, cap, 400, "{\"error\":\"bad_json\"}");
    }
    char code[16] = "", serial[40] = "", region_text[16] = "global";
    static char token[PRINTER_TOKEN_MAX + 64];   /* room for the quotes and a "Bearer " that cleaning removes */
    token[0] = '\0';
    /* a field of the wrong kind reads as missing, and a missing code is a wrong one */
    (void)json_str(json_get(obj, "code"), code, sizeof code);
    (void)json_str(json_get(obj, "token"), token, sizeof token);
    (void)json_str(json_get(obj, "serial"), serial, sizeof serial);
    (void)json_str(json_get(obj, "region"), region_text, sizeof region_text);
    int region = strcmp(region_text, "global") == 0 ? PRINTER_REGION_GLOBAL : strcmp(region_text, "cn") == 0 ? PRINTER_REGION_CN : -1;

    int status = 0;
    switch (printer_setup_submit(s, code, token, serial, region)) {
    case PRINTER_SETUP_OK:
        status = reply(out, cap, 200, "{\"ok\":true}");
        break;
    case PRINTER_SETUP_CLOSED:
        status = reply(out, cap, 403, "{\"error\":\"closed\"}");
        break;
    case PRINTER_SETUP_WRONG_CODE:
        if (printer_setup_is_open(s)) {
            snprintf(out, cap, "{\"error\":\"wrong_code\",\"tries_left\":%d}", s->tries_left);
            status = 403;
        } else {
            status = reply(out, cap, 403, "{\"error\":\"closed\"}");   /* that was the last try */
        }
        break;
    case PRINTER_SETUP_BAD_TOKEN:  status = reply(out, cap, 400, "{\"error\":\"bad_token\"}"); break;
    case PRINTER_SETUP_BAD_SERIAL: status = reply(out, cap, 400, "{\"error\":\"bad_serial\"}"); break;
    case PRINTER_SETUP_BAD_REGION: status = reply(out, cap, 400, "{\"error\":\"bad_region\"}"); break;
    case PRINTER_SETUP_NOT_SAVED:  status = reply(out, cap, 500, "{\"error\":\"not_saved\"}"); break;
    }
    memset(token, 0, sizeof token);   /* the token does not stay in this buffer */
    return status;
}

int printer_setup_api_handle(printer_setup_t *s, const char *method, const char *path, const char *body, size_t body_len,
                             char *out, size_t cap)
{
    if (strncmp(path, PREFIX, strlen(PREFIX)) != 0) {
        return 0;
    }
    char route[40];
    size_t n = strcspn(path + strlen(PREFIX), "?");
    if (n >= sizeof route) {
        return reply(out, cap, 404, "{\"error\":\"not_found\"}");
    }
    memcpy(route, path + strlen(PREFIX), n);
    route[n] = '\0';

    bool get = strcmp(method, "GET") == 0, post = strcmp(method, "POST") == 0;
    if (strcmp(route, "status") == 0) {
        return get ? status_reply(s, printer_setup_is_open(s), out, cap) : reply(out, cap, 405, "{\"error\":\"method_not_allowed\"}");
    }
    if (strcmp(route, "setup") == 0) {
        return post ? setup_reply(s, body, body_len, out, cap) : reply(out, cap, 405, "{\"error\":\"method_not_allowed\"}");
    }
    return reply(out, cap, 404, "{\"error\":\"not_found\"}");
}
