#include "flights/png_tile.h"

#include <stdlib.h>
#include <string.h>

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static int paeth(int a, int b, int c)
{
    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

static uint16_t rgb565(int r, int g, int b)
{
    return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

bool png_tile_decode(uint8_t *png, size_t len, uint16_t *out, uint8_t *scratch, size_t scratch_cap, png_inflate_t inflate,
                     void *user)
{
    static const uint8_t SIG[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    if (len < 8 + 25 || memcmp(png, SIG, 8) != 0 || inflate == nullptr) {
        return false;
    }

    /* the chunks: the header, the palette, and the image data, which is joined into one piece in place */
    uint32_t w = 0, h = 0;
    int depth = 0, ctype = -1, interlace = 0;
    uint8_t palette[256][3] = {};
    size_t idat_at = 0, idat_len = 0;
    bool have_ihdr = false, have_idat = false;
    for (size_t i = 8; i + 12 <= len;) {
        uint32_t n = be32(png + i);
        const uint8_t *type = png + i + 4;
        uint8_t *data = png + i + 8;
        if (n > len - i - 12) {
            return false;
        }
        if (memcmp(type, "IHDR", 4) == 0 && n == 13) {
            w = be32(data);
            h = be32(data + 4);
            depth = data[8];
            ctype = data[9];
            interlace = data[12];
            have_ihdr = true;
        } else if (memcmp(type, "PLTE", 4) == 0 && n <= 768) {
            memcpy(palette, data, n);
        } else if (memcmp(type, "IDAT", 4) == 0) {
            if (!have_idat) {
                idat_at = (size_t)(data - png);
                have_idat = true;
            }
            memmove(png + idat_at + idat_len, data, n);   /* the target is never after the source */
            idat_len += n;
        } else if (memcmp(type, "IEND", 4) == 0) {
            break;
        }
        i += 12 + (size_t)n;
    }
    if (!have_ihdr || !have_idat || w != PNG_TILE_SIZE || h != PNG_TILE_SIZE || interlace != 0) {
        return false;
    }
    bool palette_image = ctype == 3;
    if (!((palette_image && (depth == 1 || depth == 2 || depth == 4 || depth == 8)) ||
          (!palette_image && depth == 8 && (ctype == 0 || ctype == 2 || ctype == 6)))) {
        return false;
    }
    int channels = ctype == 2 ? 3 : ctype == 6 ? 4 : 1;   /* grey and palette: one */
    size_t row = ((size_t)w * (size_t)(depth * channels) + 7) / 8;
    size_t raw_len = (row + 1) * h;
    if (raw_len > scratch_cap || !inflate(user, png + idat_at, idat_len, scratch, raw_len)) {
        return false;
    }

    /* undo the row filters in place: each byte is stored as its difference from a guess made from its neighbours */
    size_t bpp = (size_t)(depth * channels) >= 8 ? (size_t)(depth * channels) / 8 : 1;
    for (uint32_t y = 0; y < h; y++) {
        uint8_t *r = scratch + (size_t)y * (row + 1) + 1;
        const uint8_t *up = y > 0 ? r - (row + 1) : nullptr;
        int filter = scratch[(size_t)y * (row + 1)];
        if (filter > 4) {
            return false;
        }
        for (size_t x = 0; x < row; x++) {
            int a = x >= bpp ? r[x - bpp] : 0, b = up != nullptr ? up[x] : 0, c = up != nullptr && x >= bpp ? up[x - bpp] : 0;
            switch (filter) {
            case 1: r[x] = (uint8_t)(r[x] + a); break;
            case 2: r[x] = (uint8_t)(r[x] + b); break;
            case 3: r[x] = (uint8_t)(r[x] + (a + b) / 2); break;
            case 4: r[x] = (uint8_t)(r[x] + paeth(a, b, c)); break;
            default: break;
            }
        }
    }

    for (uint32_t y = 0; y < h; y++) {
        const uint8_t *r = scratch + (size_t)y * (row + 1) + 1;
        for (uint32_t x = 0; x < w; x++) {
            int R, G, B;
            if (palette_image) {
                int per = 8 / depth;
                int idx = (r[x / (uint32_t)per] >> (8 - depth * (int)(x % (uint32_t)per + 1))) & ((1 << depth) - 1);
                R = palette[idx][0];
                G = palette[idx][1];
                B = palette[idx][2];
            } else if (ctype == 0) {
                R = G = B = r[x];
            } else {
                R = r[x * (uint32_t)channels];
                G = r[x * (uint32_t)channels + 1];
                B = r[x * (uint32_t)channels + 2];
            }
            out[(size_t)y * w + x] = rgb565(R, G, B);
        }
    }
    return true;
}
