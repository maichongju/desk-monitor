#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "flights/png_tile.h"
#include "png_test_util.h"

static uint8_t  file[330 * 1024];
static uint8_t  scratch[PNG_TILE_SCRATCH];
static uint16_t out[256 * 256];
static uint8_t  img[256 * 1024];

static uint16_t rgb565(int r, int g, int b)
{
    return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

static uint8_t PAL[768];

static void make_palette(void)
{
    for (int i = 0; i < 256; i++) {
        PAL[3 * i] = (uint8_t)i;
        PAL[3 * i + 1] = (uint8_t)(255 - i);
        PAL[3 * i + 2] = (uint8_t)((i * 7) & 255);
    }
}

static bool decode(size_t len)
{
    memset(out, 0xAA, sizeof out);
    return png_tile_decode(file, len, out, scratch, sizeof scratch, stored_inflate, nullptr);
}

static void palette8(void)
{
    for (int y = 0; y < 256; y++) {
        for (int x = 0; x < 256; x++) {
            img[y * 256 + x] = (uint8_t)((x + 3 * y) & 255);
        }
    }
    for (int mix = 0; mix <= 1; mix++) {
        for (int parts = 1; parts <= 3; parts += 2) {   /* one IDAT chunk, and three that are joined */
            size_t n = make_png(file, 3, 8, PAL, img, 256, 1, mix, parts);
            assert(decode(n));
            for (int y = 0; y < 256; y++) {
                for (int x = 0; x < 256; x++) {
                    int i = (x + 3 * y) & 255;
                    assert(out[y * 256 + x] == rgb565(PAL[3 * i], PAL[3 * i + 1], PAL[3 * i + 2]));
                }
            }
        }
    }
}

static void packed_palettes(void)
{
    /* 4 bits: two pixels a byte, the left one in the high nibble */
    for (int y = 0; y < 256; y++) {
        for (int x = 0; x < 128; x++) {
            int a = ((2 * x) / 16 + y) & 15, b = ((2 * x + 1) / 16 + y) & 15;
            img[y * 128 + x] = (uint8_t)(a << 4 | b);
        }
    }
    size_t n = make_png(file, 3, 4, PAL, img, 128, 1, true, 1);
    assert(decode(n));
    for (int y = 0; y < 256; y++) {
        for (int x = 0; x < 256; x++) {
            int i = (x / 16 + y) & 15;
            assert(out[y * 256 + x] == rgb565(PAL[3 * i], PAL[3 * i + 1], PAL[3 * i + 2]));
        }
    }
    /* 1 bit: eight pixels a byte, the first in the top bit */
    memset(img, 0, 32 * 256);
    for (int y = 0; y < 256; y++) {
        for (int x = 0; x < 256; x++) {
            if (((x / 8) + y) & 1) {
                img[y * 32 + x / 8] |= (uint8_t)(0x80 >> (x % 8));
            }
        }
    }
    n = make_png(file, 3, 1, PAL, img, 32, 1, true, 2);
    assert(decode(n));
    for (int y = 0; y < 256; y++) {
        for (int x = 0; x < 256; x++) {
            int i = ((x / 8) + y) & 1;
            assert(out[y * 256 + x] == rgb565(PAL[3 * i], PAL[3 * i + 1], PAL[3 * i + 2]));
        }
    }
}

static void colour(void)
{
    /* RGB, RGBA and grey, 8 bits: the filters see whole pixels, so a left neighbour is 3 or 4 bytes away */
    for (int kind = 0; kind < 3; kind++) {
        int ch = kind == 0 ? 3 : kind == 1 ? 4 : 1;
        for (int y = 0; y < 256; y++) {
            for (int x = 0; x < 256; x++) {
                uint8_t *p = img + ((size_t)y * 256 + x) * (size_t)ch;
                if (ch == 1) {
                    p[0] = (uint8_t)((x * 2 + y) & 255);
                } else {
                    p[0] = (uint8_t)x;
                    p[1] = (uint8_t)y;
                    p[2] = (uint8_t)((x * y) & 255);
                    if (ch == 4) {
                        p[3] = 128;
                    }
                }
            }
        }
        size_t n = make_png(file, kind == 0 ? 2 : kind == 1 ? 6 : 0, 8, nullptr, img, 256 * (size_t)ch, (size_t)ch, true, 2);
        assert(decode(n));
        for (int y = 0; y < 256; y++) {
            for (int x = 0; x < 256; x++) {
                uint16_t want = ch == 1 ? rgb565((x * 2 + y) & 255, (x * 2 + y) & 255, (x * 2 + y) & 255)
                                        : rgb565(x, y, (x * y) & 255);
                assert(out[y * 256 + x] == want);
            }
        }
    }
}

static bool always_no(void *user, const uint8_t *z, size_t zl, uint8_t *o, size_t ol)
{
    (void)user;
    (void)z;
    (void)zl;
    (void)o;
    (void)ol;
    return false;
}

static void refusals(void)
{
    for (int y = 0; y < 256; y++) {
        for (int x = 0; x < 256; x++) {
            img[y * 256 + x] = (uint8_t)x;
        }
    }
    size_t n = make_png(file, 3, 8, PAL, img, 256, 1, false, 1);
    assert(decode(n));

    uint8_t good[330 * 1024];
    memcpy(good, file, n);
    const size_t first_filter = 8 + 25 + 780 + 8 + 2 + 5;   /* the first row's filter byte, inside the stored block */

    file[1] = 'X';   /* not a PNG */
    assert(!decode(n));
    memcpy(file, good, n);
    assert(!decode(n / 2));                       /* cut off: a chunk runs past the end */
    assert(!decode(20));                           /* too short to hold a header */
    put32(file + 16, 255);                         /* not 256 wide */
    assert(!decode(n));
    memcpy(file, good, n);
    put32(file + 20, 512);                         /* not 256 high */
    assert(!decode(n));
    memcpy(file, good, n);
    file[28] = 1;                                  /* interlaced */
    assert(!decode(n));
    memcpy(file, good, n);
    file[24] = 16;                                 /* 16 bits a sample */
    assert(!decode(n));
    memcpy(file, good, n);
    file[25] = 4;                                  /* grey with alpha */
    file[24] = 8;
    assert(!decode(n));
    memcpy(file, good, n);
    file[first_filter] = 5;                        /* a filter that does not exist */
    assert(!decode(n));
    memcpy(file, good, n);

    assert(!png_tile_decode(file, n, out, scratch, sizeof scratch, always_no, nullptr));   /* the inflate refuses */
    memcpy(file, good, n);
    assert(!png_tile_decode(file, n, out, scratch, 1000, stored_inflate, nullptr));                       /* scratch too small */
    memcpy(file, good, n);
    assert(!png_tile_decode(file, n, out, scratch, sizeof scratch, nullptr, nullptr));                    /* no inflate */

    /* a file with no image data */
    uint8_t *p = file;
    memcpy(p, good, 8 + 25);
    size_t m = 8 + 25 + put_chunk(p + 8 + 25, "IEND", nullptr, 0);
    assert(!decode(m));
}

int main(void)
{
    make_palette();
    palette8();
    packed_palettes();
    colour();
    refusals();
    printf("png_tile: ok\n");
    return 0;
}
