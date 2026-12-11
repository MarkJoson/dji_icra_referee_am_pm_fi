#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "rm/core/endian.h"

static int check(int cond, const char *name)
{
    if (!cond) {
        printf("FAIL: %s\n", name);
    }
    return cond ? 0 : 1;
}

int main(void)
{
    uint8_t buf[9] = {0};
    int fails = 0;
    float f = 1.5f;
    float g;

    rm_put_be16(&buf[1], 0x1234u);
    fails += check(buf[1] == 0x12u && buf[2] == 0x34u, "be16 store");
    fails += check(rm_get_be16(&buf[1]) == 0x1234u, "be16 load");

    rm_put_le16(&buf[1], 0x1234u);
    fails += check(buf[1] == 0x34u && buf[2] == 0x12u, "le16 store");
    fails += check(rm_get_le16(&buf[1]) == 0x1234u, "le16 load");

    rm_put_be32(&buf[1], 0x12345678u);
    fails += check(rm_get_be32(&buf[1]) == 0x12345678u, "be32");
    rm_put_le32(&buf[1], 0x12345678u);
    fails += check(rm_get_le32(&buf[1]) == 0x12345678u, "le32");

    rm_put_le_f32(&buf[1], f);
    g = rm_get_le_f32(&buf[1]);
    fails += check(memcmp(&f, &g, sizeof(f)) == 0, "le f32");

    printf("endian: %s\n", fails == 0 ? "PASS" : "FAIL");
    return fails == 0 ? 0 : 1;
}
