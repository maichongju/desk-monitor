/* Pairing a PC agent with the device (protocol/README.md, "Pairing"). The owner opens a pairing window on the device,
 * which shows a 6-digit code for two minutes. The agent sends that code; if it is right the device makes a random
 * token, hands it over once, and keeps only a hash of it. From then on the agent proves itself with the token.
 *
 * The code only authorises a pairing, it is not the token: six digits would be guessed offline in seconds, so the
 * device itself judges each try and closes the window after three wrong ones. Pure C; storage is hal_kv. One PC can
 * be paired at a time: pairing again replaces the token. */
#ifndef PAIRING_H
#define PAIRING_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hal.h"

#ifdef __cplusplus
extern "C" {
#endif

constexpr size_t   PAIRING_CODE_LEN = 6;            /* digits */
constexpr uint32_t PAIRING_WINDOW_MS = 120'000;     /* how long a code works */
constexpr int      PAIRING_TRIES = 3;               /* wrong codes before the window closes */
constexpr size_t   PAIRING_TOKEN_LEN = 32;          /* hex characters: 128 random bits */
constexpr size_t   PAIRING_PC_MAX = 32;             /* a PC name with its terminator */

typedef enum : uint8_t {
    PAIRING_OK,
    PAIRING_WRONG,    /* the code did not match; the window may still be open */
    PAIRING_CLOSED    /* no window is open (never opened, timed out, or used up its tries) */
} pairing_result_t;

/* Why the last window closed, for the screen that showed it. */
typedef enum : uint8_t {
    PAIRING_ENDED_CLOSED,   /* never opened, or closed by the owner */
    PAIRING_ENDED_TIME,     /* its two minutes are over */
    PAIRING_ENDED_TRIES,    /* too many wrong codes */
    PAIRING_ENDED_PAIRED
} pairing_ended_t;

typedef struct {
    hal_kv_t           *kv;       /* where the token hash and the PC name live */
    const hal_clock_t  *clock;
    const hal_random_t *random;
} pairing_cfg_t;

typedef struct {
    pairing_cfg_t cfg;
    bool          open;
    char          code[PAIRING_CODE_LEN + 1];
    uint32_t      opened_ms;
    int           tries_left;
    pairing_ended_t ended;                       /* meaningful while no window is open */
    char          hash[PAIRING_TOKEN_LEN + 1];   /* hex of the first 16 bytes of SHA-256(token); empty = not paired */
    char          pc[PAIRING_PC_MAX];            /* name of the paired PC, for the screen */
    uint32_t      revision;                      /* changes whenever what the screen shows changes */
} pairing_t;

/* Loads the stored pairing, if any. */
void pairing_init(pairing_t *p, const pairing_cfg_t *cfg);

/* Opens the window with a fresh code (a window already open gets a new code and full tries). False when the platform
 * has no random numbers. */
[[nodiscard]] bool pairing_open(pairing_t *p);
void               pairing_close(pairing_t *p);

/* True while a code can be redeemed. Time is checked here, so call it from the screen's refresh. */
bool pairing_is_open(pairing_t *p);
/* Seconds the code still works, 0 when closed. */
uint32_t pairing_seconds_left(pairing_t *p);
/* The code to show, or "" when closed. */
const char *pairing_code(pairing_t *p);

/* Tries `code` for the PC called `pc`. On PAIRING_OK the new token (PAIRING_TOKEN_LEN characters) is written to
 * `token` (`cap` must be at least PAIRING_TOKEN_LEN + 1), the window closes, and the PC is paired. `self` is a
 * pairing_t*; the signature is the one pclink calls. */
pairing_result_t pairing_redeem(void *self, const char *code, const char *pc, char *token, size_t cap);

/* True when `token` is the paired PC's token. Same shape pclink calls. */
bool pairing_verify(void *self, const char *token);

bool        pairing_paired(const pairing_t *p);
const char *pairing_pc(const pairing_t *p);   /* "" when not paired */
/* Removes the pairing: the stored token stops working. */
void pairing_forget(pairing_t *p);

#ifdef __cplusplus
}
#endif
#endif
