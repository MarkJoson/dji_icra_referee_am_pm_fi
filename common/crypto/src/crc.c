#include "rm/crypto/crc.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "crc_tables.h"

uint8_t rm_crc8_calc(const void *data, size_t len, uint8_t seed)
{
    const uint8_t *p = (const uint8_t *)data;
    uint8_t crc = seed;

    if (p == NULL) {
        return 0u;
    }
    while (len-- != 0u) {
        crc = k_rm_crc8_table[(uint8_t)(*p ^ crc)];
        ++p;
    }
    return crc;
}

uint16_t rm_crc16_calc(const void *data, size_t len, uint16_t seed)
{
    const uint8_t *p = (const uint8_t *)data;
    uint16_t crc = seed;

    if (p == NULL) {
        return 0xFFFFu;
    }
    while (len-- != 0u) {
        crc = (uint16_t)(k_rm_crc16_table[(uint8_t)(*p ^ (uint8_t)crc)] ^
                         (uint16_t)(crc >> 8));
        ++p;
    }
    return crc;
}

void rm_crc8_append(uint8_t *buf, size_t len)
{
    if ((buf == NULL) || (len <= 2u)) {
        return;
    }
    buf[len - 1u] = rm_crc8_calc(buf, len - 1u, (uint8_t)RM_CRC8_SEED);
}

bool rm_crc8_verify(const uint8_t *buf, size_t len)
{
    if ((buf == NULL) || (len <= 2u)) {
        return false;
    }
    return buf[len - 1u] == rm_crc8_calc(buf, len - 1u, (uint8_t)RM_CRC8_SEED);
}

void rm_crc16_append(uint8_t *buf, size_t len)
{
    uint16_t crc;

    if ((buf == NULL) || (len <= 2u)) {
        return;
    }
    crc = rm_crc16_calc(buf, len - 2u, (uint16_t)RM_CRC16_SEED);
    buf[len - 2u] = (uint8_t)(crc & 0xFFu);
    buf[len - 1u] = (uint8_t)(crc >> 8);
}

bool rm_crc16_verify(const uint8_t *buf, size_t len)
{
    uint16_t crc;

    if ((buf == NULL) || (len <= 2u)) {
        return false;
    }
    crc = rm_crc16_calc(buf, len - 2u, (uint16_t)RM_CRC16_SEED);
    return (buf[len - 2u] == (uint8_t)(crc & 0xFFu)) &&
           (buf[len - 1u] == (uint8_t)(crc >> 8));
}
