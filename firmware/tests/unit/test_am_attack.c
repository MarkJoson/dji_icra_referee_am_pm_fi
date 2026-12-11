#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "am/am_attack.h"
#include "am/am_params.h"
#include "test_am_common.h"

#define BLOCK_SAMPLES 512u
#define BLOCK_WORDS (4u * BLOCK_SAMPLES)

static const uint8_t k_test_uid[AM_PARAMS_UID_SIZE] = {
    0x01u, 0x02u, 0x03u, 0x04u, 0x05u, 0x06u,
    0x07u, 0x08u, 0x09u, 0x0Au, 0x0Bu, 0x0Cu};

typedef struct {
    unsigned count;
    uint16_t last_id;
    uint8_t last_len;
    uint8_t last_data[8];
} event_capture_t;

static void capture_event(void *user, uint16_t can_id, const uint8_t *data,
                          uint8_t len)
{
    event_capture_t *cap = (event_capture_t *)user;

    cap->count++;
    cap->last_id = can_id;
    cap->last_len = len;
    if ((data != NULL) && (len <= sizeof(cap->last_data))) {
        memcpy(cap->last_data, data, len);
    }
}

/* Alternating square wave around a DC level: deterministic max/min without
 * libm.  amp[ch] is the peak deviation from dc. */
static void fill_block(uint16_t *buf, const uint16_t amp[4], uint16_t dc)
{
    uint8_t ch;
    size_t i;

    for (ch = 0u; ch < 4u; ++ch) {
        for (i = 0u; i < BLOCK_SAMPLES; ++i) {
            int32_t v = (int32_t)dc +
                        (((i & 1u) != 0u) ? (int32_t)amp[ch]
                                          : -(int32_t)amp[ch]);
            if (v < 0) {
                v = 0;
            }
            if (v > 0xFFFF) {
                v = 0xFFFF;
            }
            buf[((size_t)ch * BLOCK_SAMPLES) + i] = (uint16_t)v;
        }
    }
}

static rm_err_t prepare(am_params_t *params, am_attack_t *attack,
                        event_capture_t *cap)
{
    rm_err_t err;

    err = am_params_init(params, NULL, k_test_uid);
    if (err != RM_OK) {
        return err;
    }
    err = am_attack_init(attack, NULL, params);
    if (err != RM_OK) {
        return err;
    }
    am_attack_set_event_cb(attack, capture_event, cap);
    return RM_OK;
}

static int test_attack_debounce_triggers(void)
{
    static uint16_t block[BLOCK_WORDS];
    static am_params_t params;
    static am_attack_t attack;
    event_capture_t cap;
    const uint16_t amp[4] = {300u, 5u, 5u, 5u};
    const am_attack_channel_t *ch0;
    uint32_t now = 0u;
    int fails = 0;
    unsigned i;

    memset(&cap, 0, sizeof(cap));
    fails += am_test_check(prepare(&params, &attack, &cap) == RM_OK,
                           "attack prepare");
    fill_block(block, amp, 2048u);

    /* First processed frame establishes the baseline and must not hit. */
    fails += am_test_check(am_attack_on_samples(&attack, block,
                                                BLOCK_SAMPLES, false) == RM_OK,
                           "attack samples ok");
    now += AM_ATTACK_PERIOD_MS;
    fails += am_test_check(am_attack_tick(&attack, now) == RM_OK,
                           "attack baseline tick ok");
    ch0 = am_attack_channel_state(&attack, 0u);
    fails += am_test_check((ch0 != NULL) && (ch0->state == 0u),
                           "baseline frame does not hit");

    /* Six consecutive hits are required to latch. */
    for (i = 1u; i <= 5u; ++i) {
        fails += am_test_check(am_attack_on_samples(&attack, block,
                                                    BLOCK_SAMPLES,
                                                    (i & 1u) != 0u) == RM_OK,
                               "attack reload ok");
        now += AM_ATTACK_PERIOD_MS;
        fails += am_test_check(am_attack_tick(&attack, now) == RM_OK,
                               "attack tick ok");
        ch0 = am_attack_channel_state(&attack, 0u);
        fails += am_test_check((ch0 != NULL) && (ch0->state == 1u),
                               "debounce counting state 1");
        fails += am_test_check(ch0->count == (uint8_t)i,
                               "debounce counter increments");
    }
    fails += am_test_check(cap.count == 0u, "no event before sixth hit");

    fails += am_test_check(am_attack_on_samples(&attack, block,
                                                BLOCK_SAMPLES, false) == RM_OK,
                           "attack sixth reload");
    now += AM_ATTACK_PERIOD_MS;
    fails += am_test_check(am_attack_tick(&attack, now) == RM_OK,
                           "attack sixth tick");
    ch0 = am_attack_channel_state(&attack, 0u);
    fails += am_test_check((ch0 != NULL) && (ch0->state == 2u),
                           "debounce latches state 2");
    fails += am_test_check(ch0->score >= 5.0f, "score reaches threshold");
    fails += am_test_check(cap.count == 1u, "one 0x150 event emitted");
    fails += am_test_check(cap.last_id == AM_CAN_ID_ATTACK,
                           "event id 0x150");
    fails += am_test_check((cap.last_len == 2u) && (cap.last_data[0] == 0u) &&
                               (cap.last_data[1] == 2u),
                           "event payload channel/state");
    fails += am_test_check(am_params_armor_state(&params, 0u) == 2u,
                           "armor state persisted to params");
    fails += am_test_check(am_attack_active_count(&attack) == 1u,
                           "one active channel");
    return fails;
}

static int test_attack_release_transitions(void)
{
    static uint16_t block[BLOCK_WORDS];
    static uint16_t quiet[BLOCK_WORDS];
    static am_params_t params;
    static am_attack_t attack;
    event_capture_t cap;
    const uint16_t loud[4] = {300u, 5u, 5u, 5u};
    const uint16_t flat[4] = {0u, 0u, 0u, 0u};
    const am_attack_channel_t *ch0;
    uint32_t now = 0u;
    int fails = 0;
    unsigned i;

    memset(&cap, 0, sizeof(cap));
    fails += am_test_check(prepare(&params, &attack, &cap) == RM_OK,
                           "release prepare");
    fill_block(block, loud, 2048u);
    fill_block(quiet, flat, 2048u);

    (void)am_attack_on_samples(&attack, block, BLOCK_SAMPLES, false);
    now += AM_ATTACK_PERIOD_MS;
    (void)am_attack_tick(&attack, now);

    for (i = 0u; i < 3u; ++i) {
        (void)am_attack_on_samples(&attack, block, BLOCK_SAMPLES, false);
        now += AM_ATTACK_PERIOD_MS;
        (void)am_attack_tick(&attack, now);
    }
    ch0 = am_attack_channel_state(&attack, 0u);
    fails += am_test_check((ch0 != NULL) && (ch0->state == 1u) &&
                               (ch0->count == 3u),
                           "three hits keep state 1");
    fails += am_test_check(am_attack_active_count(&attack) == 1u,
                           "active count 1 before release");

    for (i = 0u; i < 3u; ++i) {
        (void)am_attack_on_samples(&attack, quiet, BLOCK_SAMPLES, false);
        now += AM_ATTACK_PERIOD_MS;
        (void)am_attack_tick(&attack, now);
        ch0 = am_attack_channel_state(&attack, 0u);
        fails += am_test_check(ch0->count == (uint8_t)(2u - i),
                               "release steps down");
    }
    ch0 = am_attack_channel_state(&attack, 0u);
    fails += am_test_check((ch0->state == 0u) && (ch0->count == 0u),
                           "release reaches idle");
    fails += am_test_check(am_attack_active_count(&attack) == 0u,
                           "active count drained");
    fails += am_test_check(cap.count == 0u, "no event without latch");
    return fails;
}

static int test_attack_variance_baseline(void)
{
    static uint16_t block[BLOCK_WORDS];
    static am_params_t params;
    static am_attack_t attack;
    event_capture_t cap;
    const uint16_t idle[4] = {0u, 0u, 0u, 0u};
    uint32_t now = 0u;
    int fails = 0;
    unsigned i;
    bool baseline_updated = false;

    memset(&cap, 0, sizeof(cap));
    fails += am_test_check(prepare(&params, &attack, &cap) == RM_OK,
                           "variance prepare");
    fill_block(block, idle, 2048u);
    (void)am_attack_on_samples(&attack, block, BLOCK_SAMPLES, false);
    now += AM_ATTACK_PERIOD_MS;
    (void)am_attack_tick(&attack, now);

    fill_block(block, idle, 3700u);
    for (i = 0u; i < 11u; ++i) {
        (void)am_attack_on_samples(&attack, block, BLOCK_SAMPLES, false);
        now += AM_ATTACK_PERIOD_MS;
        (void)am_attack_tick(&attack, now);
    }
    for (i = 0u; i < 4u; ++i) {
        const am_attack_channel_t *c = am_attack_channel_state(&attack,
                                                               (uint8_t)i);
        if ((c != NULL) && (c->baseline == 3700u)) {
            baseline_updated = true;
        }
    }
    fails += am_test_check(baseline_updated,
                           "quiet mean drift updates baseline");
    return fails;
}

static int test_attack_sample_validation(void)
{
    static uint16_t block[BLOCK_WORDS];
    static am_params_t params;
    static am_attack_t attack;
    event_capture_t cap;
    const uint16_t amp[4] = {10u, 10u, 10u, 10u};
    int fails = 0;

    memset(&cap, 0, sizeof(cap));
    fails += am_test_check(prepare(&params, &attack, &cap) == RM_OK,
                           "validation prepare");
    fill_block(block, amp, 2048u);
    fails += am_test_check(am_attack_on_samples(&attack, NULL,
                                                BLOCK_SAMPLES, false) ==
                               RM_ERR_PARAM,
                           "reject null sample block");
    fails += am_test_check(am_attack_on_samples(&attack, block, 0u, false) ==
                               RM_ERR_LEN,
                           "reject zero samples");
    fails += am_test_check(am_attack_on_samples(&attack, block, 513u, false) ==
                               RM_ERR_LEN,
                           "reject more than 512 samples");
    fails += am_test_check(am_attack_on_samples(&attack, block, 256u, true) ==
                               RM_OK,
                           "accept half block");
    fails += am_test_check(am_attack_on_samples(&attack, block, 256u, false) ==
                               RM_OK,
                           "accept full block");
    fails += am_test_check(am_attack_tick(&attack, 500u) == RM_OK,
                           "tick after samples");
    return fails;
}

AM_TEST_CASE(test_attack_debounce_triggers);
AM_TEST_CASE(test_attack_release_transitions);
AM_TEST_CASE(test_attack_variance_baseline);
AM_TEST_CASE(test_attack_sample_validation);
