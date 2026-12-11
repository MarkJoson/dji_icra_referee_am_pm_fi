#include "fi/fi_seq.h"

#include <string.h>

void fi_seq_init(fi_seq_table_t *table)
{
    if (table != NULL) {
        memset(table, 0, sizeof(*table));
    }
}

bool fi_seq_take(fi_seq_table_t *table, uint8_t type, uint8_t id, uint16_t *seq)
{
    unsigned attr = id & 0x1fu;
    unsigned index;
    if (table == NULL || seq == NULL) {
        return false;
    }
    switch (type) {
    case 0x0f: index = attr; break;
    case 0x80: index = 1u + attr; break;
    case 0x81: index = 2u + attr; break;
    case 1:
    case 0xff: index = 2u; break;
    default: return false;
    }
    *seq = table->seq[index]++;
    return true;
}

uint16_t fi_seq_next(fi_seq_table_t *table, uint8_t type, uint8_t id)
{
    uint16_t seq = 0u;
    (void)fi_seq_take(table, type, id, &seq);
    return seq;
}
