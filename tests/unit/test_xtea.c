#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "rm/crypto/xtea.h"

static int check(int cond, const char *name)
{
    if (!cond) {
        printf("FAIL: %s\n", name);
    }
    return cond ? 0 : 1;
}

int main(void)
{
    uint32_t block[2] = {0x01234567u, 0x89ABCDEFu};
    const uint32_t key[4] = {0x01234567u, 0x89ABCDEFu, 0x01234567u,
                             0x89ABCDEFu};
    uint8_t key_bytes[16];
    uint8_t iv_bytes[8] = {0xF0u, 0xF1u, 0xF2u, 0xF3u,
                           0xF4u, 0xF5u, 0xF6u, 0xF7u};
    uint8_t plain[21];
    uint8_t cipher[21];
    uint8_t roundtrip[21];
    rm_xtea_ctx_t ctx;
    size_t i;
    int fails = 0;

    rm_xtea_block_encrypt(block, key);
    fails += check(block[0] == 0x50F096ADu, "xtea block v0");
    fails += check(block[1] == 0xF10F1B0Fu, "xtea block v1");

    for (i = 0u; i < 16u; ++i) {
        key_bytes[i] = (uint8_t)(i + 1u);
    }
    for (i = 0u; i < sizeof(plain); ++i) {
        plain[i] = (uint8_t)(i * 7u + 3u);
    }

    rm_xtea_init(&ctx, key_bytes, iv_bytes);
    rm_xtea_cbc_encrypt(&ctx, plain, cipher, sizeof(plain));
    fails += check(memcmp(plain, cipher, sizeof(plain)) != 0,
                   "cbc changes data");
    rm_xtea_cbc_decrypt(&ctx, cipher, roundtrip, sizeof(plain));
    fails += check(memcmp(plain, roundtrip, sizeof(plain)) == 0,
                   "cbc roundtrip");

    printf("xtea: %s\n", fails == 0 ? "PASS" : "FAIL");
    return fails == 0 ? 0 : 1;
}
