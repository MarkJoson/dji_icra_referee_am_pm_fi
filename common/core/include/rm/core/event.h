#ifndef RM_CORE_EVENT_H
#define RM_CORE_EVENT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RM_EVENT_MAX_SUBS 8u
#define RM_EVENT_MAX_WATCH 8u
#define RM_EVENT_QUEUE_DEPTH 16u
#define RM_EVENT_MAX_PAYLOAD 32u

typedef uint32_t rm_event_id_t;
typedef void (*rm_event_cb_t)(rm_event_id_t id, const void *payload, size_t len,
                              void *ctx);

typedef struct {
    rm_event_id_t id;
    uint16_t len;
    uint8_t payload[RM_EVENT_MAX_PAYLOAD];
} rm_event_t;

typedef struct {
    bool used;
    rm_event_id_t watch[RM_EVENT_MAX_WATCH];
    size_t watch_count;
    rm_event_cb_t cb;
    void *ctx;
    rm_event_t queue[RM_EVENT_QUEUE_DEPTH];
    size_t head;
    size_t tail;
    size_t count;
    uint32_t dropped;
} rm_event_sub_t;

typedef struct {
    rm_event_sub_t subs[RM_EVENT_MAX_SUBS];
} rm_event_bus_t;

void rm_event_bus_init(rm_event_bus_t *bus);
int rm_event_subscribe(rm_event_bus_t *bus, rm_event_id_t id, rm_event_cb_t cb,
                       void *ctx);
rm_err_t rm_event_unwatch(rm_event_bus_t *bus, int handle, rm_event_id_t id);
void rm_event_unsubscribe(rm_event_bus_t *bus, int handle);
size_t rm_event_publish(rm_event_bus_t *bus, rm_event_id_t id,
                        const void *payload, size_t len);
size_t rm_event_dispatch(rm_event_bus_t *bus);

#ifdef __cplusplus
}
#endif

#endif /* RM_CORE_EVENT_H */
