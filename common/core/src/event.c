#include "rm/core/event.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

void rm_event_bus_init(rm_event_bus_t *bus)
{
    memset(bus, 0, sizeof(*bus));
}

static bool watches(const rm_event_sub_t *sub, rm_event_id_t id)
{
    size_t i;

    for (i = 0u; i < sub->watch_count; ++i) {
        if (sub->watch[i] == id) {
            return true;
        }
    }
    return false;
}

int rm_event_subscribe(rm_event_bus_t *bus, rm_event_id_t id, rm_event_cb_t cb,
                       void *ctx)
{
    size_t i;

    for (i = 0u; i < RM_EVENT_MAX_SUBS; ++i) {
        rm_event_sub_t *sub = &bus->subs[i];

        if (!sub->used) {
            sub->used = true;
            sub->watch[0] = id;
            sub->watch_count = 1u;
            sub->cb = cb;
            sub->ctx = ctx;
            sub->head = 0u;
            sub->tail = 0u;
            sub->count = 0u;
            sub->dropped = 0u;
            return (int)i;
        }
    }
    return (int)RM_ERR_NOMEM;
}

rm_err_t rm_event_unwatch(rm_event_bus_t *bus, int handle, rm_event_id_t id)
{
    rm_event_sub_t *sub;
    size_t i;

    if ((handle < 0) || ((size_t)handle >= RM_EVENT_MAX_SUBS)) {
        return RM_ERR_PARAM;
    }
    sub = &bus->subs[handle];
    if (!sub->used) {
        return RM_ERR_STATE;
    }
    for (i = 0u; i < sub->watch_count; ++i) {
        if (sub->watch[i] == id) {
            for (; (i + 1u) < sub->watch_count; ++i) {
                sub->watch[i] = sub->watch[i + 1u];
            }
            sub->watch_count--;
            return RM_OK;
        }
    }
    return RM_ERR_NOT_FOUND;
}

void rm_event_unsubscribe(rm_event_bus_t *bus, int handle)
{
    if ((handle >= 0) && ((size_t)handle < RM_EVENT_MAX_SUBS)) {
        memset(&bus->subs[handle], 0, sizeof(bus->subs[handle]));
    }
}

size_t rm_event_publish(rm_event_bus_t *bus, rm_event_id_t id,
                        const void *payload, size_t len)
{
    size_t delivered = 0u;
    size_t i;

    if (len > RM_EVENT_MAX_PAYLOAD) {
        return 0u;
    }
    for (i = 0u; i < RM_EVENT_MAX_SUBS; ++i) {
        rm_event_sub_t *sub = &bus->subs[i];
        rm_event_t *ev;

        if ((!sub->used) || (!watches(sub, id))) {
            continue;
        }
        if (__atomic_load_n(&sub->count, __ATOMIC_ACQUIRE) >=
            RM_EVENT_QUEUE_DEPTH) {
            sub->dropped++;
            continue;
        }
        ev = &sub->queue[sub->head];
        ev->id = id;
        ev->len = (uint16_t)len;
        if ((payload != NULL) && (len != 0u)) {
            memcpy(ev->payload, payload, len);
        }
        __atomic_store_n(&sub->head,
                         (sub->head + 1u) % RM_EVENT_QUEUE_DEPTH,
                         __ATOMIC_RELEASE);
        (void)__atomic_fetch_add(&sub->count, 1u, __ATOMIC_RELEASE);
        delivered++;
    }
    return delivered;
}

size_t rm_event_dispatch(rm_event_bus_t *bus)
{
    size_t dispatched = 0u;
    size_t i;

    for (i = 0u; i < RM_EVENT_MAX_SUBS; ++i) {
        rm_event_sub_t *sub = &bus->subs[i];

        if (!sub->used) {
            continue;
        }
        while (__atomic_load_n(&sub->count, __ATOMIC_ACQUIRE) != 0u) {
            rm_event_t ev = sub->queue[sub->tail];
            __atomic_store_n(&sub->tail,
                             (sub->tail + 1u) % RM_EVENT_QUEUE_DEPTH,
                             __ATOMIC_RELEASE);
            (void)__atomic_fetch_sub(&sub->count, 1u, __ATOMIC_RELEASE);
            if (sub->cb != NULL) {
                sub->cb(ev.id, ev.payload, (size_t)ev.len, sub->ctx);
            }
            dispatched++;
        }
    }
    return dispatched;
}
