#include "pm/pm_can_motor.h"

#include <string.h>

static pm_can_queue_t *pm_can_queue_for(pm_can_motor_t *can, uint8_t bus)
{
    if (bus == PM_CAN_BUS_1) {
        return &can->queue[0];
    }
    if (bus == PM_CAN_BUS_2) {
        return &can->queue[1];
    }
    return NULL;
}

uint32_t pm_can_slot_id(const pm_can_slot_t *slot)
{
    return (slot == NULL) ? 0u : slot->id;
}

uint8_t pm_can_slot_len(const pm_can_slot_t *slot)
{
    return (slot == NULL) ? 0u : slot->len;
}

const uint8_t *pm_can_slot_data(const pm_can_slot_t *slot)
{
    return (slot == NULL) ? NULL : slot->data;
}

void pm_can_slot_init(pm_can_slot_t *slot, uint32_t id, const uint8_t *data,
                      uint8_t len)
{
    if (slot == NULL) {
        return;
    }
    (void)memset(slot, 0, sizeof(*slot));
    slot->id = id;
    if (len > PM_CAN_FRAME_DATA_MAX) {
        len = PM_CAN_FRAME_DATA_MAX;
    }
    slot->len = len;
    if ((data != NULL) && (len != 0u)) {
        (void)memcpy(slot->data, data, len);
    }
}

void pm_can_motor_init(pm_can_motor_t *can, const pm_hal_t *hal)
{
    if (can == NULL) {
        return;
    }
    (void)memset(can, 0, sizeof(*can));
    can->hal = hal;
}

static bool pm_can_queue_push(pm_can_queue_t *q, const pm_can_slot_t *slot)
{
    if (q->count >= PM_CAN_QUEUE_DEPTH) {
        return false;
    }
    q->slots[q->tail] = *slot;
    q->tail = (uint16_t)((q->tail + 1u) % PM_CAN_QUEUE_DEPTH);
    q->count++;
    q->active = true;
    return true;
}

static bool pm_can_queue_peek(const pm_can_queue_t *q, pm_can_slot_t *slot)
{
    if (q->count == 0u) {
        return false;
    }
    *slot = q->slots[q->head];
    return true;
}

static void pm_can_queue_pop(pm_can_queue_t *q)
{
    if (q->count == 0u) {
        return;
    }
    q->head = (uint16_t)((q->head + 1u) % PM_CAN_QUEUE_DEPTH);
    q->count--;
    if (q->count == 0u) {
        q->active = false;
    }
}

rm_err_t pm_can_motor_flush(pm_can_motor_t *can, uint8_t bus)
{
    pm_can_queue_t *q;
    pm_can_slot_t slot;
    rm_err_t rc;

    if (can == NULL) {
        return RM_ERR_PARAM;
    }
    q = pm_can_queue_for(can, bus);
    if (q == NULL) {
        return RM_ERR_PARAM;
    }
    while (pm_can_queue_peek(q, &slot)) {
        rc = pm_hal_can_send(can->hal, bus, slot.id, slot.data, slot.len);
        if (rc != RM_OK) {
            return rc;
        }
        pm_can_queue_pop(q);
    }
    return RM_OK;
}

rm_err_t pm_can_motor_send(pm_can_motor_t *can, uint8_t bus, uint32_t id,
                           const uint8_t *data, size_t len)
{
    pm_can_queue_t *q;
    pm_can_slot_t slot;
    size_t offset = 0u;


    if ((can == NULL) || ((data == NULL) && (len != 0u))) {
        return RM_ERR_PARAM;
    }
    q = pm_can_queue_for(can, bus);
    if (q == NULL) {
        return RM_ERR_PARAM;
    }
    if (len == 0u) {
        return RM_OK;
    }
    if ((len - 1u) / 8u + 1u > PM_CAN_QUEUE_DEPTH - q->count) {
        return RM_ERR_NOMEM;
    }
    while (offset < len) {
        size_t chunk = len - offset;
        uint8_t chunk_len;

        if (chunk > PM_CAN_FRAME_DATA_MAX) {
            chunk = PM_CAN_FRAME_DATA_MAX;
        }
        chunk_len = (uint8_t)chunk;
        pm_can_slot_init(&slot, id, &data[offset], chunk_len);
        (void)pm_can_queue_push(q, &slot);
        offset += chunk;
    }
    (void)pm_can_motor_flush(can, bus);
    return RM_OK;
}

rm_err_t pm_can_motor_rx(pm_can_motor_t *can, uint8_t bus, uint32_t id,
                         bool extended,
                         const uint8_t *data, uint8_t len)
{
    if ((can == NULL) || (data == NULL) || (len > PM_CAN_FRAME_DATA_MAX)) {
        return RM_ERR_PARAM;
    }
    if (can->rx_cb != NULL && (!extended || !can->standard_rx_only)) {
        can->rx_cb(can->rx_user, bus, id, data, len);
    }
    /* 08025b40 is the CAN2 RX callback. Its event branch checks IDE. */
    if (!extended || (bus != PM_CAN_BUS_2)) {
        return RM_OK;
    }
    can->last_rx_id = id;
    can->last_rx_len = len;
    (void)memcpy(can->last_rx_data, data, len);
    if (can->event_count == PM_CAN_EVENT_DEPTH) {
        return RM_ERR_OVERFLOW;
    }
    uint8_t slot = (uint8_t)((can->event_head + can->event_count) %
                             PM_CAN_EVENT_DEPTH);
    can->events[slot].id = id;
    can->events[slot].len = len;
    (void)memset(can->events[slot].data, 0, sizeof(can->events[slot].data));
    (void)memcpy(can->events[slot].data, data, len);
    ++can->event_count;
    can->rx_event_flags |= 0x20000000u;
    return RM_OK;
}

void pm_can_motor_set_feedback(pm_can_motor_t *can,
                               const uint8_t data[PM_CAN_FEEDBACK_LEN])
{
    if ((can == NULL) || (data == NULL)) {
        return;
    }
    (void)memcpy(can->feedback, data, PM_CAN_FEEDBACK_LEN);
    can->feedback_valid = true;
}

const uint8_t *pm_can_motor_feedback(const pm_can_motor_t *can)
{
    return (can == NULL) ? NULL : can->feedback;
}

bool pm_can_motor_feedback_valid(const pm_can_motor_t *can)
{
    return (can != NULL) && can->feedback_valid;
}

void pm_can_motor_set_rx_callback(pm_can_motor_t *can, pm_can_rx_cb_t cb, void *user)
{
    if (can == NULL) {
        return;
    }
    can->rx_cb = cb;
    can->rx_user = user;
}

uint16_t pm_can_motor_queue_count(const pm_can_motor_t *can, uint8_t bus)
{
    if (can == NULL) {
        return 0u;
    }
    if (bus == PM_CAN_BUS_1) {
        return can->queue[0].count;
    }
    if (bus == PM_CAN_BUS_2) {
        return can->queue[1].count;
    }
    return 0u;
}

bool pm_can_motor_peek_event(const pm_can_motor_t *can, pm_can_event_t *out)
{
    if ((can == NULL) || (out == NULL) || (can->event_count == 0u)) {
        return false;
    }
    *out = can->events[can->event_head];
    return true;
}

bool pm_can_motor_pop_event(pm_can_motor_t *can)
{
    if ((can == NULL) || (can->event_count == 0u)) {
        return false;
    }
    can->event_head = (uint8_t)((can->event_head + 1u) % PM_CAN_EVENT_DEPTH);
    --can->event_count;
    if (can->event_count == 0u) {
        can->rx_event_flags &= ~0x20000000u;
    }
    return true;
}

bool pm_can_motor_take_event(pm_can_motor_t *can, pm_can_event_t *out)
{
    if (!pm_can_motor_peek_event(can, out)) {
        return false;
    }
    return pm_can_motor_pop_event(can);
}
