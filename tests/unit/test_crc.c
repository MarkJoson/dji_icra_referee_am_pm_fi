#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "rm/crypto/crc.h"

static int check(int cond, const char *name)
{
    if (!cond) {
        printf("FAIL: %s\n", name);
    }
    return cond ? 0 : 1;
}

int main(void)
{
    static const uint8_t data[] = "123456789";
    uint8_t buf8[16];
    uint8_t buf16[16];
    int fails = 0;

    fails += check(rm_crc8_calc(data, 9u, 0x77u) == 0xFBu, "crc8 vector");
    fails += check(rm_crc16_calc(data, 9u, 0x1862u) == 0xDDEDu,
                   "crc16 vector");

    memcpy(buf8, data, 9u);
    buf8[9] = 0u;
    rm_crc8_append(buf8, 10u);
    fails += check(rm_crc8_verify(buf8, 10u), "crc8 append/verify");
    buf8[9] ^= 0x01u;
    fails += check(!rm_crc8_verify(buf8, 10u), "crc8 reject");

    memcpy(buf16, data, 9u);
    buf16[9] = 0u;
    buf16[10] = 0u;
    rm_crc16_append(buf16, 11u);
    fails += check(rm_crc16_verify(buf16, 11u), "crc16 append/verify");
    buf16[10] ^= 0x01u;
    fails += check(!rm_crc16_verify(buf16, 11u), "crc16 reject");

    fails += check(!rm_crc8_verify(NULL, 10u), "crc8 null");
    fails += check(!rm_crc16_verify(NULL, 10u), "crc16 null");
    fails += check(rm_crc16_calc(NULL, 1u, 0x1862u) == 0xFFFFu,
                   "crc16 null sentinel");

    printf("crc: %s\n", fails == 0 ? "PASS" : "FAIL");
    return fails == 0 ? 0 : 1;
}
