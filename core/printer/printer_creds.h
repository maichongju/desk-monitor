/* What the device needs to reach the printer through Bambu Cloud: the account's access token, the user id the broker
 * wants as its user name, the printer's serial number and the region. docs/printer-design.md section 3.
 *
 * The token is a JWT of a few hundred characters; a stored text value holds 63, so it is kept in chunks. It is a secret:
 * nothing here logs it, and printer_setup_api never returns it. Pure C; storage is hal_kv. */
#ifndef PRINTER_CREDS_H
#define PRINTER_CREDS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hal.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr size_t PRINTER_TOKEN_MIN = 60;       /* shorter than this cannot be a token: it was cut off when copied */
constexpr size_t PRINTER_TOKEN_MAX = 1200;
constexpr size_t PRINTER_SERIAL_LEN = 15;
constexpr size_t PRINTER_USER_MAX = 24;        /* "u_" and the account number, with the terminator */

typedef enum : uint8_t { PRINTER_REGION_GLOBAL = 0, PRINTER_REGION_CN = 1 } printer_region_t;

typedef struct {
    bool             set;                          /* false: no printer is set up */
    printer_region_t region;
    char             token[PRINTER_TOKEN_MAX + 1];
    char             user[PRINTER_USER_MAX];       /* the MQTT user name, "u_<account number>" */
    char             serial[PRINTER_SERIAL_LEN + 1];   /* upper case */
    uint32_t         expires;                      /* seconds since 1970 from the token's `exp`, 0 = unknown */
} printer_creds_t;

typedef enum : uint8_t {
    PRINTER_CREDS_OK,
    PRINTER_CREDS_BAD_TOKEN,    /* not the three dotted parts of a token, too short or too long, or cut off */
    PRINTER_CREDS_NO_USER,      /* a token, but it names no account; the device would have to ask Bambu who it is */
    PRINTER_CREDS_BAD_SERIAL,   /* not 15 letters and digits */
    PRINTER_CREDS_BAD_REGION
} printer_creds_result_t;

/* Checks what the owner typed and builds the credentials. The token may carry what a copy from the browser brings along:
 * surrounding spaces or line breaks, quotes, or a "Bearer " prefix. The serial is made upper case (the broker's topics
 * are case sensitive). On any result but OK, `out` is left as it was. */
[[nodiscard]] printer_creds_result_t printer_creds_make(printer_creds_t *out, const char *token, const char *serial,
                                                        int region);

/* True when the token's own expiry has passed; `wall_s` is the current time in seconds since 1970, 0 when it is not
 * known (then nothing is called expired). */
[[nodiscard]] bool printer_creds_expired(const printer_creds_t *c, uint32_t wall_s);

/* Reads what was saved. `out->set` is false when nothing was saved or what is there is damaged. */
void printer_creds_load(hal_kv_t *kv, printer_creds_t *out);

/* Writes `c` and makes it durable. False when the storage refuses. */
[[nodiscard]] bool printer_creds_save(hal_kv_t *kv, const printer_creds_t *c);

/* Removes the saved printer: the token is gone and cannot be read back. */
void printer_creds_forget(hal_kv_t *kv);

#ifdef __cplusplus
}
#endif
#endif
