#include "fi/fi_uid_queue.h"

#include <string.h>

void fi_uid_queue_init(fi_uid_queue_t *queue)
{
    if (queue == NULL) {
        return;
    }
    memset(queue, 0, sizeof(*queue));
}

fi_uid_add_result_t fi_uid_queue_add(fi_uid_queue_t *queue,
                                     const uint8_t uid[FI_UID_LEN])
{
    size_t i;
    size_t slot;

    if ((queue == NULL) || (uid == NULL)) {
        return FI_UID_FULL;
    }

    for (i = 0u; i < (size_t)queue->count; ++i) {
        slot = ((size_t)queue->head + i) % FI_UID_QUEUE_DEPTH;
        if (memcmp(queue->uid[slot], uid, FI_UID_LEN) == 0) {
            return FI_UID_DUPLICATE;
        }
    }

    if (queue->count >= FI_UID_QUEUE_DEPTH) {
        return FI_UID_FULL;
    }

    slot = ((size_t)queue->head + (size_t)queue->count) %
           FI_UID_QUEUE_DEPTH;
    memcpy(queue->uid[slot], uid, FI_UID_LEN);
    queue->valid[slot] = true;
    ++queue->count;
    return FI_UID_ADDED;
}

bool fi_uid_queue_peek(const fi_uid_queue_t *queue, uint8_t out[FI_UID_LEN])
{
    if ((queue == NULL) || (out == NULL) || (queue->count == 0u)) {
        return false;
    }
    memcpy(out, queue->uid[queue->head], FI_UID_LEN);
    return true;
}

bool fi_uid_queue_pop(fi_uid_queue_t *queue, uint8_t out[FI_UID_LEN])
{
    uint8_t slot;

    if ((queue == NULL) || (out == NULL) || (queue->count == 0u)) {
        return false;
    }

    slot = queue->head;
    memcpy(out, queue->uid[slot], FI_UID_LEN);
    memset(queue->uid[slot], 0, FI_UID_LEN);
    queue->valid[slot] = false;
    queue->head = (uint8_t)(((size_t)slot + 1u) % FI_UID_QUEUE_DEPTH);
    --queue->count;
    return true;
}

size_t fi_uid_queue_count(const fi_uid_queue_t *queue)
{
    return (queue != NULL) ? (size_t)queue->count : 0u;
}

bool fi_uid_queue_empty(const fi_uid_queue_t *queue)
{
    return (queue == NULL) || (queue->count == 0u);
}

void fi_uid_queue_clear(fi_uid_queue_t *queue)
{
    fi_uid_queue_init(queue);
}
