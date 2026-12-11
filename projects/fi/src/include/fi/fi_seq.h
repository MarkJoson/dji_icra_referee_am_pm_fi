#ifndef FI_SEQ_H
#define FI_SEQ_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct fi_seq_table {
    uint16_t seq[34]; /* route base 0..2 plus five-bit attribute */
} fi_seq_table_t;

void fi_seq_init(fi_seq_table_t *table);
/* Route classes and bases from FI 6.0.0.7, 08006524 and 08006fc8. */
uint16_t fi_seq_next(fi_seq_table_t *table, uint8_t type, uint8_t id);
bool fi_seq_take(fi_seq_table_t *table, uint8_t type, uint8_t id, uint16_t *seq);

#ifdef __cplusplus
}
#endif

#endif /* FI_SEQ_H */
