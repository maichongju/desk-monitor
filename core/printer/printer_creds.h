/* What the device needs to reach the printer through Bambu Cloud: the account's access token, the user id the broker
 * wants as its user name, the printer's serial number and the region. docs/printer-design.md section 3.
 *
 * The token is a string of 150 to a few hundred characters (an opaque one, or a JWT); a stored text value holds 63, so it is
 * kept in chunks. `user` is empty until the printer link has asked Bambu for the account number. It is a secret:
 * nothing here logs it, and printer_setup_api never returns it. Pure C; storage is hal_kv.
 *
 * The owner changes it from the UI while workers read it, so each load, save and removal is one step under the lock of
 * printer_creds_set_lock() (taken before the storage's own), and a revision number says when the owner changed it. */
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
constexpr size_t PRINTER_NAME_MAX = 24;        /* the printer's name in the Bambu account, cut to fit, with the terminator */
constexpr size_t PRINTER_SERIAL_MASK_MAX = 12; /* "22E8***0001" and the terminator */

typedef enum : uint8_t { PRINTER_REGION_GLOBAL = 0, PRINTER_REGION_CN = 1 } printer_region_t;

typedef struct {
    bool             set;                          /* false: no printer is set up */
    printer_region_t region;
    char             token[PRINTER_TOKEN_MAX + 1];
    char             user[PRINTER_USER_MAX];       /* the MQTT user name, "u_<account number>"; empty until known */
    char             serial[PRINTER_SERIAL_LEN + 1];   /* upper case; empty until the printer is chosen (the link asks Bambu) */
    char             name[PRINTER_NAME_MAX];       /* from the Bambu account; empty until chosen */
    uint32_t         added;                        /* seconds since 1970 when it was set up, 0 = unknown */
    uint32_t         expires;                      /* seconds since 1970 from the token's `exp`, 0 = unknown */
    unsigned         revision;                     /* printer_creds_revision() when this was loaded */
} printer_creds_t;

typedef enum : uint8_t {
    PRINTER_CREDS_OK,
    PRINTER_CREDS_BAD_TOKEN,    /* odd characters, a malformed JWT, too short or too long, or cut off */
    PRINTER_CREDS_BAD_SERIAL,   /* not 15 letters and digits */
    PRINTER_CREDS_BAD_REGION
} printer_creds_result_t;

/* Checks what the owner typed and builds the credentials. The serial may be left empty: the printer link then asks Bambu which
 * printers the account has. The token may carry what a copy from the browser brings along:
 * surrounding spaces or line breaks, quotes, or a "Bearer " prefix. The serial is made upper case (the broker's topics
 * are case sensitive). On any result but OK, `out` is left as it was. */
[[nodiscard]] printer_creds_result_t printer_creds_make(printer_creds_t *out, const char *token, const char *serial,
                                                        int region);

/* The serial as it may be shown: the first four characters, three stars, the last four ("22E8***0001"). Empty when `serial`
 * is empty or too short to hide anything. */
void printer_serial_mask(const char *serial, char out[PRINTER_SERIAL_MASK_MAX]);

/* True when the token's own expiry has passed; `wall_s` is the current time in seconds since 1970, 0 when it is not
 * known (then nothing is called expired). */
[[nodiscard]] bool printer_creds_expired(const printer_creds_t *c, uint32_t wall_s);

/* The lock for the three calls below; set once, before a second task uses them. nullptr = one task. */
void printer_creds_set_lock(const hal_lock_t *lock);

/* Changes with every printer_creds_save() and printer_creds_forget(). Cheap: nothing is read from storage. */
[[nodiscard]] unsigned printer_creds_revision(void);

/* Reads what was saved. `out->set` is false when nothing was saved or what is there is damaged. */
void printer_creds_load(hal_kv_t *kv, printer_creds_t *out);

/* Writes `c` as the owner's new sign-in and makes it durable. False when the storage refuses. */
[[nodiscard]] bool printer_creds_save(hal_kv_t *kv, const printer_creds_t *c);

/* Writes back a loaded `c` with what was found out about it (account number, printer), without a new revision. False,
 * and nothing is written, when the owner saved or removed since it was loaded; also when the storage refuses. */
[[nodiscard]] bool printer_creds_update(hal_kv_t *kv, const printer_creds_t *c);

/* Removes the saved printer: the token is gone and cannot be read back. */
void printer_creds_forget(hal_kv_t *kv);

#ifdef __cplusplus
}
#endif
#endif
