/* SHA-256 (FIPS 180-4), one shot. Used to keep only a hash of the PC pairing token on the device. */
#ifndef SHA256_H
#define SHA256_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

constexpr size_t SHA256_LEN = 32;

/* Hashes `len` bytes at `data` into `out`. `data` may be nullptr when `len` is 0. */
void sha256(const void *data, size_t len, uint8_t out[SHA256_LEN]);

#ifdef __cplusplus
}
#endif
#endif
