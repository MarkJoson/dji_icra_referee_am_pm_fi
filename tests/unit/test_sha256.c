#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "rm/crypto/sha256.h"

static void hex(const uint8_t *d, char *out)
{
    static const char k[] = "0123456789abcdef";
    size_t i;

    for (i = 0u; i < 32u; ++i) {
        out[i * 2u] = k[d[i] >> 4];
        out[i * 2u + 1u] = k[d[i] & 0x0Fu];
    }
    out[64] = '\0';
}

int main(void)
{
    uint8_t digest[32];
    char text[65];
    int fails = 0;

    rm_sha256("abc", 3u, digest);
    hex(digest, text);
    if (strcmp(text, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") != 0) {
        printf("FAIL: sha256 abc: %s\n", text);
        fails++;
    }

    rm_sha256("", 0u, digest);
    hex(digest, text);
    if (strcmp(text, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855") != 0) {
        printf("FAIL: sha256 empty: %s\n", text);
        fails++;
    }

    printf("sha256: %s\n", fails == 0 ? "PASS" : "FAIL");
    return fails == 0 ? 0 : 1;
}
