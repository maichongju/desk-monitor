/* The tile reader on files made by a real encoder (PIL: adaptive filters, real deflate), inflated by zlib as the simulator
 * does. Built only where zlib is found; the board's inflate is the ROM's tinfl. The expected value is the CRC-32 of the
 * RGB565 pixels as a trusted decoder gives them. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <zlib.h>

#include "flights/png_tile.h"
#include "data/png_fixture.h"

static bool zlib_inflate(void *user, const uint8_t *z, size_t zlen, uint8_t *out, size_t out_len)
{
    (void)user;
    uLongf got = (uLongf)out_len;
    return uncompress(out, &got, z, (uLong)zlen) == Z_OK && got == out_len;
}

static uint16_t px[256 * 256];
static uint8_t  scratch[PNG_TILE_SCRATCH];

static void check(const uint8_t *png, size_t len, uint32_t want_crc)
{
    static uint8_t copy[16 * 1024];
    assert(len <= sizeof copy);
    memcpy(copy, png, len);
    assert(png_tile_decode(copy, len, px, scratch, sizeof scratch, zlib_inflate, nullptr));
    uint32_t crc = (uint32_t)crc32(0, (const Bytef *)px, sizeof px);   /* little endian, as the board and the PC are */
    if (crc != want_crc) {
        fprintf(stderr, "crc %08x, want %08x\n", crc, want_crc);
    }
    assert(crc == want_crc);
}

int main(void)
{
    check(TILE4, sizeof TILE4, TILE4_CRC);   /* 4-bit palette */
    check(TILE8, sizeof TILE8, TILE8_CRC);   /* 8-bit palette, as OpenStreetMap serves its tiles */
    printf("png_tile_zlib: ok\n");
    return 0;
}
