#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/sha256.h"

static void hex(const uint8_t d[SHA256_LEN], char out[65])
{
    for (size_t i = 0; i < SHA256_LEN; i++) {
        snprintf(out + 2 * i, 3, "%02x", d[i]);
    }
}

static void check(const void *data, size_t len, const char *want)
{
    uint8_t d[SHA256_LEN];
    char    h[65];
    sha256(data, len, d);
    hex(d, h);
    if (strcmp(h, want) != 0) {
        printf("len %zu: got %s\n     want %s\n", len, h, want);
    }
    assert(strcmp(h, want) == 0);
}

int main(void)
{
    /* FIPS 180-4 / NIST examples. */
    check(nullptr, 0, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    check("abc", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    const char *two = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    check(two, strlen(two), "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    const char *three = "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu";
    check(three, strlen(three), "cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1");

    /* Padding edges: 55 bytes fits one block, 56 needs two, 64 and 65 cross a block. */
    char buf[1'000'000];
    memset(buf, 'a', sizeof buf);
    check(buf, 55, "9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318");
    check(buf, 56, "b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef7970686ec6738a");
    check(buf, 64, "ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb");
    check(buf, 1'000'000, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");

    puts("sha256 ok");
    return 0;
}
