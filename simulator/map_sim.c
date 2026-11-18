#include "map_sim.h"

#include <stdio.h>
#include <string.h>

#include <zlib.h>

bool sim_map_inflate(void *user, const uint8_t *z, size_t zlen, uint8_t *out, size_t out_len)
{
    (void)user;
    uLongf got = (uLongf)out_len;
    return uncompress(out, &got, z, (uLong)zlen) == Z_OK && got == out_len;
}

/* The file: a magic number, what the picture shows, then the pixels. */
constexpr uint32_t FILE_MAGIC = 0x50414D46;   /* "FMAP" */

typedef struct {
    uint32_t    magic;
    fmap_meta_t meta;
} file_head_t;

static bool load(void *ctx, fmap_meta_t *meta, uint16_t *image)
{
    FILE *f = fopen(ctx, "rb");
    if (f == nullptr) {
        return false;
    }
    file_head_t head;
    bool ok = fread(&head, sizeof head, 1, f) == 1 && head.magic == FILE_MAGIC &&
              fread(image, sizeof image[0], FMAP_IMAGE_PX, f) == FMAP_IMAGE_PX;
    fclose(f);
    if (ok) {
        *meta = head.meta;
    }
    return ok;
}

static bool save(void *ctx, const fmap_meta_t *meta, const uint16_t *image)
{
    FILE *f = fopen(ctx, "wb");
    if (f == nullptr) {
        return false;
    }
    file_head_t head = {.magic = FILE_MAGIC, .meta = *meta};
    bool ok = fwrite(&head, sizeof head, 1, f) == 1 && fwrite(image, sizeof image[0], FMAP_IMAGE_PX, f) == FMAP_IMAGE_PX;
    return fclose(f) == 0 && ok;
}

fmap_storage_t sim_map_storage(const char *path)
{
    return (fmap_storage_t){.ctx = (void *)path, .load = load, .save = save};
}
