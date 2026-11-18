/* A small PNG reader for the radar map's tiles (flights_map.h): OpenStreetMap serves 256 x 256 PNG images, and the
 * device turns each into RGB565 pixels. It reads 8-bit RGB, RGBA and grey, and palette images of 1, 2, 4 or 8 bits,
 * not interlaced; anything else is refused. LVGL's own PNG decoder is not used: in the simulator it gave wrong pixels
 * for these palette tiles, and a reader of our own is the same code on every platform and can be tested.
 *
 * The only platform part is the inflate (zlib decompression): the simulator hands in zlib's `uncompress`, the board
 * the ESP32-P4 ROM's `tinfl_decompress` (esp_rom/include/miniz.h, present in the ROM of the chip revision this board
 * has). Pure C, no allocation: the caller gives the scratch memory. */
#ifndef PNG_TILE_H
#define PNG_TILE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

constexpr int    PNG_TILE_SIZE = 256;
constexpr size_t PNG_TILE_SCRATCH = (size_t)PNG_TILE_SIZE * (PNG_TILE_SIZE * 4 + 1);   /* the inflated data of an RGBA tile */

/* Inflates the zlib stream `zdata` (header and checksum included) into `out`, which holds exactly `out_len` bytes; false
 * when the stream is bad or does not give exactly that many. */
typedef bool (*png_inflate_t)(void *user, const uint8_t *zdata, size_t zlen, uint8_t *out, size_t out_len);

/* Decodes the PNG in `png` (`len` bytes) to PNG_TILE_SIZE squared RGB565 pixels in `out`, row by row. `scratch`
 * (`scratch_cap` bytes, at most PNG_TILE_SCRATCH needed) holds the inflated image. `png` is written to: the image
 * data of a file with several IDAT chunks is joined in place. False for a file that is not a tile this reader accepts. */
[[nodiscard]] bool png_tile_decode(uint8_t *png, size_t len, uint16_t *out, uint8_t *scratch, size_t scratch_cap,
                                   png_inflate_t inflate, void *user);

#ifdef __cplusplus
}
#endif
#endif
