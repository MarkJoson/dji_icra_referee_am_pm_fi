#ifndef FI_UID_QUEUE_H
#define FI_UID_QUEUE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FI_UID_LEN 8u
#define FI_UID_QUEUE_DEPTH 12u

typedef enum {
    FI_UID_ADDED = 0,
    FI_UID_DUPLICATE = 1,
    FI_UID_FULL = 2
} fi_uid_add_result_t;

/*
 * 12-slot UID queue from FI app_uid_queue (data 0x314, flags 0x374).
 * Slots are consumed in insertion order.  A UID popped and scanned again
 * re-enters at the tail, so two cards that stay present are reported
 * alternately instead of one re-occupying the head slot every scan.
 */
typedef struct {
    uint8_t uid[FI_UID_QUEUE_DEPTH][FI_UID_LEN];
    bool valid[FI_UID_QUEUE_DEPTH];
    uint8_t head;  /* oldest occupied slot */
    uint8_t count; /* occupied slots, oldest at head */
} fi_uid_queue_t;

void fi_uid_queue_init(fi_uid_queue_t *queue);

/* Reference daemon behaviour: duplicates are ignored, full queue is silent. */
fi_uid_add_result_t fi_uid_queue_add(fi_uid_queue_t *queue,
                                     const uint8_t uid[FI_UID_LEN]);

/* Returns false when the queue is empty.  Clears the popped slot. */
bool fi_uid_queue_peek(const fi_uid_queue_t *queue, uint8_t out[FI_UID_LEN]);
bool fi_uid_queue_pop(fi_uid_queue_t *queue, uint8_t out[FI_UID_LEN]);

size_t fi_uid_queue_count(const fi_uid_queue_t *queue);
bool fi_uid_queue_empty(const fi_uid_queue_t *queue);
void fi_uid_queue_clear(fi_uid_queue_t *queue);

#ifdef __cplusplus
}
#endif

#endif /* FI_UID_QUEUE_H */
