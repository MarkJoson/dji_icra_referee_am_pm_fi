#ifndef RM_CRYPTO_CRC_H
#define RM_CRYPTO_CRC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RM_CRC8_SEED 0x77u
#define RM_CRC16_SEED 0x1862u

uint8_t rm_crc8_calc(const void *data, size_t len, uint8_t seed);
uint16_t rm_crc16_calc(const void *data, size_t len, uint16_t seed);

/* Append/verify match the on-wire convention: CRC8 at buf[len-1],
 * CRC16 little-endian at buf[len-2..len-1]. */
void rm_crc8_append(uint8_t *buf, size_t len);
bool rm_crc8_verify(const uint8_t *buf, size_t len);
void rm_crc16_append(uint8_t *buf, size_t len);
bool rm_crc16_verify(const uint8_t *buf, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* RM_CRYPTO_CRC_H */
