#include "rm/proto/transport.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "rm/core/endian.h"
#include "rm/types.h"

rm_err_t rm_transport_init(rm_transport_t *t, const rm_transport_cfg_t *cfg)
{
    if ((t == NULL) || (t->ops == NULL) || (t->ops->init == NULL)) {
        return RM_ERR_PARAM;
    }
    return t->ops->init(t, cfg);
}

rm_err_t rm_transport_send(rm_transport_t *t, const uint8_t *data, size_t len)
{
    if ((t == NULL) || (t->ops == NULL) || (t->ops->send == NULL)) {
        return RM_ERR_PARAM;
    }
    return t->ops->send(t, data, len);
}

size_t rm_transport_read(rm_transport_t *t, uint8_t *buf, size_t cap)
{
    if ((t == NULL) || (t->ops == NULL) || (t->ops->read == NULL)) {
        return 0u;
    }
    return t->ops->read(t, buf, cap);
}

void rm_transport_poll(rm_transport_t *t)
{
    if ((t != NULL) && (t->ops != NULL) && (t->ops->poll != NULL)) {
        t->ops->poll(t);
    }
}

uint32_t rm_transport_take_completed(rm_transport_t *t)
{
    if ((t == NULL) || (t->ops == NULL) ||
        (t->ops->take_completed == NULL)) {
        return 0u;
    }
    return t->ops->take_completed(t);
}

rm_err_t rm_transport_send_tagged(rm_transport_t *t, const uint8_t *data,
                                  size_t len, uint32_t token)
{
    if ((t == NULL) || (t->ops == NULL)) {
        return RM_ERR_PARAM;
    }
    if (t->ops->send_tagged != NULL) {
        return t->ops->send_tagged(t, data, len, token);
    }
    return t->ops->send(t, data, len);
}

bool rm_transport_take_completed_token(rm_transport_t *t, uint32_t *token)
{
    if ((t == NULL) || (token == NULL) || (t->ops == NULL) ||
        (t->ops->take_completed_token == NULL)) {
        return false;
    }
    return t->ops->take_completed_token(t, token);
}

bool rm_transport_has_tokens(const rm_transport_t *t)
{
    return (t != NULL) && (t->ops != NULL) &&
           (t->ops->send_tagged != NULL) &&
           (t->ops->take_completed_token != NULL);
}

void rm_transport_abandon_token(rm_transport_t *t, uint32_t token)
{
    if ((t != NULL) && (t->ops != NULL) &&
        (t->ops->abandon_token != NULL)) {
        t->ops->abandon_token(t, token);
    }
}

static void push_token(uint32_t *ring, size_t *head, size_t *count,
                       uint32_t token)
{
    if (*count >= (size_t)RM_TRANSPORT_COMPLETION_DEPTH) {
        /* Drop the oldest tag; the TX timeout is the fallback for a lost
         * completion. */
        *head = (*head + 1u) % (size_t)RM_TRANSPORT_COMPLETION_DEPTH;
        --*count;
    }
    ring[(*head + *count) % (size_t)RM_TRANSPORT_COMPLETION_DEPTH] = token;
    ++*count;
}

static bool pop_token(const uint32_t *ring, size_t *head, size_t *count,
                      uint32_t *token)
{
    if (*count == 0u) {
        return false;
    }
    *token = ring[*head];
    *head = (*head + 1u) % (size_t)RM_TRANSPORT_COMPLETION_DEPTH;
    --*count;
    return true;
}

/* ------------------------------- mock ----------------------------------- */

static rm_err_t mock_init(rm_transport_t *t, const rm_transport_cfg_t *cfg)
{
    rm_mock_transport_t *mock = (rm_mock_transport_t *)t->impl;

    (void)cfg;
    if (mock == NULL) {
        return RM_ERR_PARAM;
    }
    mock->head = 0u;
    mock->tail = 0u;
    mock->count = 0u;
    mock->sent = 0u;
    mock->overflow = 0u;
    mock->completed = 0u;
    mock->pending_head = 0u;
    mock->pending_count = 0u;
    mock->completed_head = 0u;
    mock->completed_count = 0u;
    return RM_OK;
}

static rm_err_t mock_send_common(rm_transport_t *t, const uint8_t *data,
                                 size_t len, uint32_t token)
{
    rm_mock_transport_t *mock = (rm_mock_transport_t *)t->impl;
    rm_mock_frame_t *slot;

    if ((mock == NULL) || ((data == NULL) && (len != 0u))) {
        return RM_ERR_PARAM;
    }
    if ((len > (size_t)RM_PROTO_MAX_WIRE_LEN) ||
        (mock->count >= (size_t)RM_MOCK_TRANSPORT_DEPTH)) {
        ++mock->overflow;
        return RM_ERR_OVERFLOW;
    }
    slot = &mock->queue[mock->tail];
    if (len != 0u) {
        memcpy(slot->data, data, len);
    }
    slot->len = len;
    mock->tail = (mock->tail + 1u) % (size_t)RM_MOCK_TRANSPORT_DEPTH;
    ++mock->count;
    ++mock->sent;
    push_token(mock->pending_tokens, &mock->pending_head, &mock->pending_count,
               token);
    return RM_OK;
}

static rm_err_t mock_send(rm_transport_t *t, const uint8_t *data, size_t len)
{
    return mock_send_common(t, data, len, 0u);
}

static rm_err_t mock_send_tagged(rm_transport_t *t, const uint8_t *data,
                                 size_t len, uint32_t token)
{
    return mock_send_common(t, data, len, token);
}

static size_t mock_read(rm_transport_t *t, uint8_t *buf, size_t cap)
{
    rm_mock_transport_t *mock = (rm_mock_transport_t *)t->impl;
    const rm_mock_frame_t *slot;
    size_t len;

    if ((mock == NULL) || (buf == NULL) || (mock->count == 0u)) {
        return 0u;
    }
    slot = &mock->queue[mock->head];
    if (cap < slot->len) {
        return 0u;
    }
    len = slot->len;
    memcpy(buf, slot->data, len);
    mock->head = (mock->head + 1u) % (size_t)RM_MOCK_TRANSPORT_DEPTH;
    --mock->count;
    return len;
}

static void mock_poll(rm_transport_t *t)
{
    (void)t;
}

static uint32_t mock_take_completed(rm_transport_t *t)
{
    rm_mock_transport_t *mock = (rm_mock_transport_t *)t->impl;
    uint32_t n;

    if (mock == NULL) {
        return 0u;
    }
    n = mock->completed;
    mock->completed = 0u;
    return n;
}

static bool mock_take_completed_token(rm_transport_t *t, uint32_t *token)
{
    rm_mock_transport_t *mock = (rm_mock_transport_t *)t->impl;

    if (mock == NULL) {
        return false;
    }
    return pop_token(mock->completed_tokens, &mock->completed_head,
                     &mock->completed_count, token);
}


static const rm_transport_ops_t rm_mock_ops = {
    .init = mock_init,
    .send = mock_send,
    .read = mock_read,
    .poll = mock_poll,
    .take_completed = mock_take_completed,
    .send_tagged = mock_send_tagged,
    .take_completed_token = mock_take_completed_token,
};

void rm_mock_transport_init(rm_mock_transport_t *mock)
{
    if (mock == NULL) {
        return;
    }
    memset(mock, 0, sizeof(*mock));
    mock->base.ops = &rm_mock_ops;
    mock->base.impl = mock;
}

size_t rm_mock_transport_pending(const rm_mock_transport_t *mock)
{
    return (mock == NULL) ? 0u : mock->count;
}

void rm_mock_transport_complete(rm_mock_transport_t *mock, uint32_t count)
{
    uint32_t i;

    if (mock == NULL) {
        return;
    }
    for (i = 0u; i < count; ++i) {
        uint32_t token;

        if (pop_token(mock->pending_tokens, &mock->pending_head,
                      &mock->pending_count, &token)) {
            push_token(mock->completed_tokens, &mock->completed_head,
                       &mock->completed_count, token);
        }
    }
    mock->completed += count;
}

void rm_mock_transport_lose_pending(rm_mock_transport_t *mock, uint32_t count)
{
    uint32_t i;

    if (mock == NULL) {
        return;
    }
    for (i = 0u; i < count; ++i) {
        uint32_t token;

        (void)pop_token(mock->pending_tokens, &mock->pending_head,
                        &mock->pending_count, &token);
    }
}

/* ------------------------------ FI CAN ---------------------------------- */

static void fi_can_reset_state(rm_fi_can_transport_t *t)
{
    memset(t->tx, 0, sizeof(t->tx));
    memset(t->tx_token, 0, sizeof(t->tx_token));
    memset(t->tx_last, 0, sizeof(t->tx_last));
    t->tx_count = 0u;
    t->tx_head = 0u;
    memset(t->taken, 0, sizeof(t->taken));
    memset(t->taken_tag, 0, sizeof(t->taken_tag));
    memset(t->taken_token, 0, sizeof(t->taken_token));
    memset(t->taken_last, 0, sizeof(t->taken_last));
    memset(t->taken_used, 0, sizeof(t->taken_used));
    memset(t->msg_token, 0, sizeof(t->msg_token));
    memset(t->msg_remaining, 0, sizeof(t->msg_remaining));
    memset(t->msg_emitted, 0, sizeof(t->msg_emitted));
    /* next_tag deliberately survives reset so a late notification from the
     * previous session cannot alias a tag in the new one. */
    t->completed_head = 0u;
    t->completed_count = 0u;
    t->tx_completed = 0u;
    memset(t->rx_stream, 0, sizeof(t->rx_stream));
    t->rx_len = 0u;
    t->rx_other_id = 0u;
    t->rx_overflow = 0u;
    t->tx_overflow = 0u;
}

static rm_err_t fi_can_init(rm_transport_t *t, const rm_transport_cfg_t *cfg)
{
    rm_fi_can_transport_t *can = (rm_fi_can_transport_t *)t->impl;

    if (can == NULL) {
        return RM_ERR_PARAM;
    }
    if (cfg != NULL) {
        can->rx_id = cfg->rx_id;
        can->tx_id = cfg->tx_id;
    }
    fi_can_reset_state(can);
    return RM_OK;
}

static rm_err_t fi_can_send_common(rm_transport_t *t, const uint8_t *data,
                                   size_t len, uint32_t token)
{
    rm_fi_can_transport_t *can = (rm_fi_can_transport_t *)t->impl;
    size_t off = 0u;
    size_t needed;

    if ((can == NULL) || ((data == NULL) && (len != 0u))) {
        return RM_ERR_PARAM;
    }
    needed = (len + (size_t)RM_CAN_DATA_MAX - 1u) / (size_t)RM_CAN_DATA_MAX;
    if ((can->tx_count + needed) > (size_t)RM_FI_CAN_TX_MAX_FRAMES) {
        ++can->tx_overflow;
        return RM_ERR_OVERFLOW;
    }

    if ((token != 0u) && (needed != 0u)) {
        size_t i;
        size_t slot = (size_t)RM_FI_CAN_TX_MAX_FRAMES;

        for (i = 0u; i < (size_t)RM_FI_CAN_TX_MAX_FRAMES; ++i) {
            if (can->msg_token[i] == 0u) {
                slot = i;
                break;
            }
        }
        if (slot == (size_t)RM_FI_CAN_TX_MAX_FRAMES) {
            slot = 0u; /* all slots leaked: steal the oldest */
        }
        can->msg_token[slot] = token;
        can->msg_remaining[slot] = (uint8_t)needed;
        can->msg_emitted[slot] = 0u;
    }

    while (off < len) {
        size_t chunk = len - off;
        rm_can_frame_t *frame;

        if (chunk > (size_t)RM_CAN_DATA_MAX) {
            chunk = (size_t)RM_CAN_DATA_MAX;
        }
        frame = &can->tx[can->tx_count];
        frame->id = can->tx_id;
        frame->dlc = (uint8_t)chunk;
        memset(frame->data, 0, sizeof(frame->data));
        memcpy(frame->data, &data[off], chunk);
        can->tx_token[can->tx_count] = token;
        /* One completion is emitted only after the final fragment. */
        can->tx_last[can->tx_count] =
            (uint8_t)((off + chunk) >= len ? 1u : 0u);
        ++can->tx_count;
        off += chunk;
    }
    if (needed == 0u) {
        /* A zero-length frame still needs a completion token. */
        push_token(can->completed_tokens, &can->completed_head,
                   &can->completed_count, token);
    }
    return RM_OK;
}

static rm_err_t fi_can_send(rm_transport_t *t, const uint8_t *data, size_t len)
{
    return fi_can_send_common(t, data, len, 0u);
}

static rm_err_t fi_can_send_tagged(rm_transport_t *t, const uint8_t *data,
                                   size_t len, uint32_t token)
{
    return fi_can_send_common(t, data, len, token);
}

static size_t fi_can_read(rm_transport_t *t, uint8_t *buf, size_t cap)
{
    rm_fi_can_transport_t *can = (rm_fi_can_transport_t *)t->impl;
    size_t n;

    if ((can == NULL) || (buf == NULL) || (cap == 0u) || (can->rx_len == 0u)) {
        return 0u;
    }
    n = can->rx_len;
    if (n > cap) {
        n = cap;
    }
    memcpy(buf, can->rx_stream, n);
    if (n < can->rx_len) {
        memmove(can->rx_stream, &can->rx_stream[n], can->rx_len - n);
    }
    can->rx_len -= n;
    return n;
}

static void fi_can_poll(rm_transport_t *t)
{
    (void)t;
}

static uint32_t fi_can_take_completed(rm_transport_t *t)
{
    rm_fi_can_transport_t *can = (rm_fi_can_transport_t *)t->impl;
    uint32_t n;

    if (can == NULL) {
        return 0u;
    }
    n = can->tx_completed;
    can->tx_completed = 0u;
    return n;
}

static bool fi_can_take_completed_token(rm_transport_t *t, uint32_t *token);
static void fi_can_abandon_token(rm_transport_t *t, uint32_t token);

static const rm_transport_ops_t rm_fi_can_ops = {
    .init = fi_can_init,
    .send = fi_can_send,
    .read = fi_can_read,
    .poll = fi_can_poll,
    .take_completed = fi_can_take_completed,
    .send_tagged = fi_can_send_tagged,
    .take_completed_token = fi_can_take_completed_token,
    .abandon_token = fi_can_abandon_token,
};

void rm_fi_can_transport_reset(rm_fi_can_transport_t *t)
{
    if (t != NULL) {
        fi_can_reset_state(t);
    }
}

void rm_fi_can_transport_init(rm_fi_can_transport_t *t,
                              const rm_wire_profile_t *profile, uint32_t rx_id,
                              uint32_t tx_id)
{
    if (t == NULL) {
        return;
    }
    memset(t, 0, sizeof(*t));
    t->base.ops = &rm_fi_can_ops;
    t->base.impl = t;
    t->next_tag = 0x13570000u;
    t->profile = profile;
    t->rx_id = rx_id;
    t->tx_id = tx_id;
}

void rm_fi_can_desc_from_frame(const rm_can_frame_t *frame,
                               uint8_t desc[RM_FI_CAN_DESC_SIZE])
{
    size_t n;

    if ((frame == NULL) || (desc == NULL)) {
        return;
    }
    memset(desc, 0, RM_FI_CAN_DESC_SIZE);
    rm_put_le32(&desc[RM_FI_CAN_DESC_ID_OFF], frame->id);
    desc[RM_FI_CAN_DESC_DLC_OFF] = (uint8_t)(frame->dlc & 0x0Fu);
    n = frame->dlc;
    if (n > (size_t)RM_CAN_DATA_MAX) {
        n = (size_t)RM_CAN_DATA_MAX;
    }
    memcpy(&desc[RM_FI_CAN_DESC_DATA_OFF], frame->data, n);
}

rm_err_t rm_fi_can_desc_to_frame(const uint8_t desc[RM_FI_CAN_DESC_SIZE],
                                 rm_can_frame_t *frame)
{
    uint8_t dlc;

    if ((desc == NULL) || (frame == NULL)) {
        return RM_ERR_PARAM;
    }
    dlc = (uint8_t)(desc[RM_FI_CAN_DESC_DLC_OFF] & 0x0Fu);
    if (dlc > (uint8_t)RM_CAN_DATA_MAX) {
        return RM_ERR_PARAM;
    }
    memset(frame, 0, sizeof(*frame));
    frame->id = rm_get_le32(&desc[RM_FI_CAN_DESC_ID_OFF]);
    frame->dlc = dlc;
    memcpy(frame->data, &desc[RM_FI_CAN_DESC_DATA_OFF], (size_t)dlc);
    return RM_OK;
}

rm_err_t rm_fi_can_transport_take(rm_fi_can_transport_t *t,
                                  rm_can_frame_t *frame)
{
    size_t slot;

    if ((t == NULL) || (frame == NULL)) {
        return RM_ERR_PARAM;
    }
    if ((t->tx_head >= t->tx_count) || (t->tx_count == 0u)) {
        return RM_ERR_NOT_FOUND;
    }
    for (slot = 0u; slot < (size_t)RM_FI_CAN_TX_MAX_FRAMES; ++slot) {
        if (t->taken_used[slot] == 0u) {
            break;
        }
    }
    if (slot == (size_t)RM_FI_CAN_TX_MAX_FRAMES) {
        return RM_ERR_BUSY; /* completions are not being reaped */
    }
    *frame = t->tx[t->tx_head];
    /* Remember the tag/position of the fragment now handed to the HAL. */
    t->taken[slot] = *frame;
    t->taken_token[slot] = t->tx_token[t->tx_head];
    t->taken_last[slot] = t->tx_last[t->tx_head];
    t->taken_used[slot] = 1u;
    t->taken_tag[slot] = ++t->next_tag;
    if (t->taken_tag[slot] == 0u) {
        t->taken_tag[slot] = ++t->next_tag;
    }
    frame->tag = t->taken_tag[slot];

    if (t->tx_head + 1u < t->tx_count) {
        memmove(&t->tx[t->tx_head], &t->tx[t->tx_head + 1u],
                (t->tx_count - t->tx_head - 1u) * sizeof(t->tx[0]));
        memmove(&t->tx_token[t->tx_head], &t->tx_token[t->tx_head + 1u],
                (t->tx_count - t->tx_head - 1u) * sizeof(t->tx_token[0]));
        memmove(&t->tx_last[t->tx_head], &t->tx_last[t->tx_head + 1u],
                (t->tx_count - t->tx_head - 1u) * sizeof(t->tx_last[0]));
    }
    --t->tx_count;
    if (t->tx_head >= t->tx_count) {
        t->tx_head = 0u;
    }
    return RM_OK;
}

static void fi_can_msg_complete(rm_fi_can_transport_t *can, uint32_t token)
{
    size_t i;

    if ((can == NULL) || (token == 0u)) {
        return;
    }
    for (i = 0u; i < (size_t)RM_FI_CAN_TX_MAX_FRAMES; ++i) {
        if ((can->msg_token[i] == token) && (can->msg_emitted[i] == 0u)) {
            if (can->msg_remaining[i] > 0u) {
                --can->msg_remaining[i];
            }
            if (can->msg_remaining[i] == 0u) {
                push_token(can->completed_tokens, &can->completed_head,
                           &can->completed_count, token);
                can->msg_emitted[i] = 1u;
                can->msg_token[i] = 0u;
            }
            return;
        }
    }
}

void rm_fi_can_transport_complete(rm_fi_can_transport_t *t, uint32_t count)
{
    uint32_t i;
    size_t slot;

    if (t == NULL) {
        return;
    }
    for (i = 0u; i < count; ++i) {
        for (slot = 0u; slot < (size_t)RM_FI_CAN_TX_MAX_FRAMES; ++slot) {
            if (t->taken_used[slot] != 0u) {
                break;
            }
        }
        if (slot == (size_t)RM_FI_CAN_TX_MAX_FRAMES) {
            break;
        }
        fi_can_msg_complete(t, t->taken_token[slot]);
        t->taken_used[slot] = 0u;
    }
    t->tx_completed += count;
}

rm_err_t rm_fi_can_transport_complete_frame(rm_fi_can_transport_t *t,
                                            uint32_t tag)
{
    size_t slot;

    if ((t == NULL) || (tag == 0u)) {
        return RM_ERR_PARAM;
    }
    for (slot = 0u; slot < (size_t)RM_FI_CAN_TX_MAX_FRAMES; ++slot) {
        if ((t->taken_used[slot] != 0u) && (t->taken_tag[slot] == tag)) {
            break;
        }
    }
    if (slot == (size_t)RM_FI_CAN_TX_MAX_FRAMES) {
        return RM_ERR_NOT_FOUND; /* duplicate or late notification */
    }
    fi_can_msg_complete(t, t->taken_token[slot]);
    t->taken_used[slot] = 0u;
    ++t->tx_completed;
    return RM_OK;
}

static bool fi_can_take_completed_token(rm_transport_t *t, uint32_t *token)
{
    rm_fi_can_transport_t *can = (rm_fi_can_transport_t *)t->impl;

    if (can == NULL) {
        return false;
    }
    return pop_token(can->completed_tokens, &can->completed_head,
                     &can->completed_count, token);
}

static void fi_can_abandon_token(rm_transport_t *t, uint32_t token)
{
    rm_fi_can_transport_t *can = (rm_fi_can_transport_t *)t->impl;
    size_t i;

    if ((can == NULL) || (token == 0u)) {
        return;
    }
    for (i = 0u; i < (size_t)RM_FI_CAN_TX_MAX_FRAMES; ++i) {
        if ((can->taken_used[i] != 0u) &&
            (can->taken_token[i] == token)) {
            can->taken_used[i] = 0u;
        }
        if (can->msg_token[i] == token) {
            can->msg_token[i] = 0u;
        }
    }
    /* Also drop fragments that were queued for the HAL but not yet taken. */
    {
        size_t write = 0u;
        size_t read;

        for (read = 0u; read < can->tx_count; ++read) {
            if (can->tx_token[read] == token) {
                continue;
            }
            if (write != read) {
                can->tx[write] = can->tx[read];
                can->tx_token[write] = can->tx_token[read];
                can->tx_last[write] = can->tx_last[read];
            }
            ++write;
        }
        can->tx_count = write;
        can->tx_head = 0u;
    }
}

rm_err_t rm_fi_can_transport_receive(rm_fi_can_transport_t *t,
                                     const uint8_t desc[RM_FI_CAN_DESC_SIZE])
{
    rm_can_frame_t frame;
    rm_err_t rc;

    if (t == NULL) {
        return RM_ERR_PARAM;
    }
    rc = rm_fi_can_desc_to_frame(desc, &frame);
    if (rc != RM_OK) {
        return rc;
    }
    if (frame.id != t->rx_id) {
        ++t->rx_other_id;
        return RM_ERR_NOT_FOUND;
    }
    if ((t->rx_len + (size_t)frame.dlc) > (size_t)RM_FI_CAN_RX_STREAM_LEN) {
        ++t->rx_overflow;
        return RM_ERR_OVERFLOW;
    }
    memcpy(&t->rx_stream[t->rx_len], frame.data, (size_t)frame.dlc);
    t->rx_len += (size_t)frame.dlc;
    return RM_OK;
}
