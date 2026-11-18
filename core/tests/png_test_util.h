/* Test helpers for the PNG tiles: a PNG writer that stores its data uncompressed (zlib "stored" blocks), so a test needs
 * no compressor, and the matching inflate for png_tile_decode. Not the real thing: the real inflates are zlib's
 * (simulator) and the ROM's tinfl (board). Included by test files only. */
#ifndef PNG_TEST_UTIL_H
#define PNG_TEST_UTIL_H

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

/* A chunk, with a zero checksum (the reader does not look at it). Returns its size. */
static size_t put_chunk(uint8_t *out, const char *type, const uint8_t *data, size_t n)
{
    put32(out, (uint32_t)n);
    memcpy(out + 4, type, 4);
    if (n > 0) {
        memcpy(out + 8, data, n);
    }
    put32(out + 8 + n, 0);
    return 12 + n;
}

static uint32_t adler32_of(const uint8_t *d, size_t n)
{
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < n; i++) {
        a = (a + d[i]) % 65521;
        b = (b + a) % 65521;
    }
    return b << 16 | a;
}

/* A zlib stream of stored blocks. Returns its size. */
static size_t zlib_store(uint8_t *out, const uint8_t *data, size_t n)
{
    size_t o = 0, i = 0;
    out[o++] = 0x78;
    out[o++] = 0x01;
    do {
        size_t k = n - i > 65535 ? 65535 : n - i;
        out[o++] = i + k == n ? 1 : 0;
        out[o++] = (uint8_t)(k & 255);
        out[o++] = (uint8_t)(k >> 8);
        out[o++] = (uint8_t)(~k & 255);
        out[o++] = (uint8_t)((~k >> 8) & 255);
        memcpy(out + o, data + i, k);
        o += k;
        i += k;
    } while (i < n);
    put32(out + o, adler32_of(data, n));
    return o + 4;
}

/* The inflate for png_tile_decode: stored blocks only. */
static bool stored_inflate(void *user, const uint8_t *z, size_t zlen, uint8_t *out, size_t out_len)
{
    (void)user;
    size_t p = 2, done = 0;
    for (;;) {
        if (p + 5 > zlen || (z[p] >> 1 & 3) != 0) {
            return false;
        }
        bool last = z[p] & 1;
        size_t k = (size_t)z[p + 1] | (size_t)z[p + 2] << 8;
        p += 5;
        if (p + k > zlen || done + k > out_len) {
            return false;
        }
        memcpy(out + done, z + p, k);
        done += k;
        p += k;
        if (last) {
            break;
        }
    }
    return done == out_len;
}

static int paeth_of(int a, int b, int c)
{
    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

/* The scratch the writer needs: the filtered rows and their zlib stream. */
static uint8_t test_filtered[300 * 1024], test_zlib[320 * 1024];

/* A 256 x 256 PNG. `img` holds the rows as they are in the file, without filter bytes, `row` bytes each, `bpp` bytes per
 * whole pixel (1 for palette and grey). With `mix` the rows use all five filters in turn, else none. The image data is
 * split into `parts` IDAT chunks. `plte` is a 768-byte palette or nullptr. Returns the file's size. */
static size_t make_png(uint8_t *out, int ctype, int depth, const uint8_t *plte, const uint8_t *img, size_t row, size_t bpp,
                       bool mix, int parts)
{
    static const uint8_t SIG[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    size_t raw = 0;
    for (int y = 0; y < 256; y++) {
        int f = mix ? y % 5 : 0;
        test_filtered[raw++] = (uint8_t)f;
        for (size_t x = 0; x < row; x++) {
            int cur = img[(size_t)y * row + x];
            int a = x >= bpp ? img[(size_t)y * row + x - bpp] : 0;
            int b = y > 0 ? img[(size_t)(y - 1) * row + x] : 0;
            int c = y > 0 && x >= bpp ? img[(size_t)(y - 1) * row + x - bpp] : 0;
            int pred = f == 1 ? a : f == 2 ? b : f == 3 ? (a + b) / 2 : f == 4 ? paeth_of(a, b, c) : 0;
            test_filtered[raw++] = (uint8_t)(cur - pred);
        }
    }
    size_t zl = zlib_store(test_zlib, test_filtered, raw);

    size_t o = 0;
    memcpy(out, SIG, 8);
    o += 8;
    uint8_t ihdr[13] = {};
    put32(ihdr, 256);
    put32(ihdr + 4, 256);
    ihdr[8] = (uint8_t)depth;
    ihdr[9] = (uint8_t)ctype;
    o += put_chunk(out + o, "IHDR", ihdr, 13);
    if (plte != nullptr) {
        o += put_chunk(out + o, "PLTE", plte, 768);
    }
    size_t per = (zl + (size_t)parts - 1) / (size_t)parts;
    for (size_t at = 0; at < zl; at += per) {
        o += put_chunk(out + o, "IDAT", test_zlib + at, zl - at < per ? zl - at : per);
    }
    o += put_chunk(out + o, "IEND", nullptr, 0);
    return o;
}

#endif
