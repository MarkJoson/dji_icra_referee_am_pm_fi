#ifndef PM_CAN_MOTOR_H
#define PM_CAN_MOTOR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "pm/pm_hal.h"
#include "rm/types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PM_CAN_SLOT_BYTES 20u
#define PM_CAN_QUEUE_DEPTH 0x80u
#define PM_CAN_FRAME_DATA_MAX 8u
#define PM_CAN_FEEDBACK_LEN 10u
#define PM_CAN_EVENT_DEPTH 4u

typedef struct pm_can_event {
    uint32_t id;
    uint8_t len;
    uint8_t data[PM_CAN_FRAME_DATA_MAX];
} pm_can_event_t;

/* 20-byte queue slot mirroring the CAN TxMailbox packet built by firmware. */
typedef struct pm_can_slot {
    uint32_t id;          /* +0x00 */
    uint8_t rtr;          /* +0x04 */
    uint8_t ide;          /* +0x05 */
    uint8_t reserved[4];  /* +0x06 */
    uint8_t len;          /* +0x0A */
    uint8_t data[PM_CAN_FRAME_DATA_MAX]; /* +0x0B */
    uint8_t pad;          /* +0x13 */
} pm_can_slot_t;

RM_STATIC_ASSERT(sizeof(pm_can_slot_t) == PM_CAN_SLOT_BYTES,
                 "CAN queue slot must be 20 bytes");

typedef struct pm_can_queue {
    pm_can_slot_t slots[PM_CAN_QUEUE_DEPTH];
    uint16_t head;
    uint16_t tail;
    uint16_t count;
    bool active;
} pm_can_queue_t;

typedef void (*pm_can_rx_cb_t)(void *user, uint8_t bus, uint32_t id,
                               const uint8_t *data, uint8_t len);

typedef struct pm_can_motor {
    const pm_hal_t *hal;
    pm_can_queue_t queue[2]; /* index 0 = CAN1, index 1 = CAN2 */
    uint8_t feedback[PM_CAN_FEEDBACK_LEN];
    bool feedback_valid;
    uint32_t rx_event_flags;
    uint32_t last_rx_id;
    uint8_t last_rx_len;
    uint8_t last_rx_data[PM_CAN_FRAME_DATA_MAX];
    pm_can_event_t events[PM_CAN_EVENT_DEPTH];
    uint8_t event_head;
    uint8_t event_count;
    bool standard_rx_only;
    pm_can_rx_cb_t rx_cb;
    void *rx_user;
} pm_can_motor_t;

void pm_can_motor_init(pm_can_motor_t *can, const pm_hal_t *hal);

/* Split payloads >8 bytes into 8-byte frames, same ID for every frame
 * (matching 08025a2c / 08025874). */
rm_err_t pm_can_motor_send(pm_can_motor_t *can, uint8_t bus, uint32_t id,
                           const uint8_t *data, size_t len);
rm_err_t pm_can_motor_flush(pm_can_motor_t *can, uint8_t bus);
rm_err_t pm_can_motor_rx(pm_can_motor_t *can, uint8_t bus, uint32_t id,
                         bool extended,
                         const uint8_t *data, uint8_t len);

void pm_can_motor_set_feedback(pm_can_motor_t *can, const uint8_t data[PM_CAN_FEEDBACK_LEN]);
const uint8_t *pm_can_motor_feedback(const pm_can_motor_t *can);
bool pm_can_motor_feedback_valid(const pm_can_motor_t *can);
void pm_can_motor_set_rx_callback(pm_can_motor_t *can, pm_can_rx_cb_t cb, void *user);
uint16_t pm_can_motor_queue_count(const pm_can_motor_t *can, uint8_t bus);
bool pm_can_motor_take_event(pm_can_motor_t *can, pm_can_event_t *out);
bool pm_can_motor_peek_event(const pm_can_motor_t *can, pm_can_event_t *out);
bool pm_can_motor_pop_event(pm_can_motor_t *can);

uint32_t pm_can_slot_id(const pm_can_slot_t *slot);
uint8_t pm_can_slot_len(const pm_can_slot_t *slot);
const uint8_t *pm_can_slot_data(const pm_can_slot_t *slot);
void pm_can_slot_init(pm_can_slot_t *slot, uint32_t id, const uint8_t *data,
                      uint8_t len);

#ifdef __cplusplus
}
#endif

#endif /* PM_CAN_MOTOR_H */
