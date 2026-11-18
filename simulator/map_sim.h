/* Simulator side of the radar map (core/flights/flights_map.h): the inflate for the PNG tiles, and a file that keeps the
 * finished picture between runs. The board has its own decoder and its own place for the picture. */
#ifndef MAP_SIM_H
#define MAP_SIM_H

#include <stddef.h>
#include <stdint.h>

#include "flights/flights_map.h"

/* png_inflate_t: zlib's uncompress. The tiles are read by core/flights/png_tile.c; the board uses the ROM's tinfl instead. */
bool sim_map_inflate(void *user, const uint8_t *z, size_t zlen, uint8_t *out, size_t out_len);

/* fmap_storage_t that reads and writes `path` (kept by the caller, it must outlive the storage). */
fmap_storage_t sim_map_storage(const char *path);

#endif
