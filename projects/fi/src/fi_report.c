#include "fi/fi_report.h"

#include <string.h>

void fi_report_init(fi_reporter_t *reporter, fi_uid_queue_t *queue,
                    fi_report_send_fn send, void *send_ctx)
{
    if (reporter == NULL) {
        return;
    }
    reporter->queue = queue;
    reporter->send = send;
    reporter->send_ctx = send_ctx;
}

rm_err_t fi_report_send_uid(fi_reporter_t *reporter,
                            const uint8_t uid[FI_UID_LEN], uint8_t flags)
{
    if ((reporter == NULL) || (reporter->send == NULL) || (uid == NULL)) {
        return RM_ERR_PARAM;
    }
    return reporter->send(reporter->send_ctx, FI_REPORT_UID_CMD, flags, uid,
                          FI_UID_LEN);
}

rm_err_t fi_report_drain(fi_reporter_t *reporter, size_t max, uint8_t flags)
{
    uint8_t uid[FI_UID_LEN];
    size_t sent = 0u;
    rm_err_t err;

    if ((reporter == NULL) || (reporter->queue == NULL)) {
        return RM_ERR_PARAM;
    }

    while ((sent < max) && fi_uid_queue_peek(reporter->queue, uid)) {
        err = fi_report_send_uid(reporter, uid, flags);
        if (err != RM_OK) {
            return err;
        }
        (void)fi_uid_queue_pop(reporter->queue, uid);
        ++sent;
    }
    return RM_OK;
}

rm_err_t fi_report_heartbeat(fi_reporter_t *reporter)
{
    static const uint8_t payload[1] = {0u};

    if ((reporter == NULL) || (reporter->send == NULL)) {
        return RM_ERR_PARAM;
    }
    return reporter->send(reporter->send_ctx, FI_REPORT_HEARTBEAT_CMD, 0u,
                          payload, sizeof(payload));
}
