#include "tnw/tnw_payload.h"
#include "test_util.h"

static void make_policy(tnw_payload_policy *p) {
    *p = (tnw_payload_policy){.max_credits = 3u,
                              .max_outstanding = 2u,
                              .max_product_bytes = {1000u, 2000u, 4000u},
                              .acquisition_timeout = 100u};
}

int main(void) {
    tnw_payload_policy policy;
    make_policy(&policy);
    TNW_CHECK_U64(tnw_payload_validate_policy(&policy), TNW_OK);

    tnw_payload_policy bad = policy;
    bad.max_credits = 0u;
    TNW_CHECK_U64(tnw_payload_validate_policy(&bad), TNW_ERR_RANGE);
    bad = policy;
    bad.max_credits = TNW_PAYLOAD_MAX_DESCRIPTORS + 1u;
    TNW_CHECK_U64(tnw_payload_validate_policy(&bad), TNW_ERR_RANGE);
    bad = policy;
    bad.max_outstanding = 0u;
    TNW_CHECK_U64(tnw_payload_validate_policy(&bad), TNW_ERR_RANGE);
    bad = policy;
    bad.max_outstanding = bad.max_credits + 1u;
    TNW_CHECK_U64(tnw_payload_validate_policy(&bad), TNW_ERR_RANGE);
    bad = policy;
    bad.max_product_bytes[TNW_INSTRUMENT_LWIR] = 0u;
    TNW_CHECK_U64(tnw_payload_validate_policy(&bad), TNW_ERR_RANGE);
    bad = policy;
    bad.acquisition_timeout = 0u;
    TNW_CHECK_U64(tnw_payload_validate_policy(&bad), TNW_ERR_RANGE);
    TNW_CHECK_U64(tnw_payload_validate_policy(NULL), TNW_ERR_INVALID);

    tnw_payload_ctx ctx;
    uint64_t desc = 0;
    TNW_CHECK_U64(tnw_payload_init(NULL, &policy), TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_payload_init(&ctx, &bad), TNW_ERR_RANGE);
    TNW_CHECK_U64(tnw_payload_init(&ctx, &policy), TNW_OK);

    /* Permission and argument gates never consume a credit. */
    TNW_CHECK_U64(tnw_payload_submit(&ctx, 10u, false, 1u, TNW_INSTRUMENT_LWIR, 1u, &desc),
                  TNW_ERR_DENIED);
    TNW_CHECK_U64(tnw_payload_credits_used(&ctx), 0u);
    TNW_CHECK_U64(tnw_payload_submit(&ctx, 10u, true, 0u, TNW_INSTRUMENT_LWIR, 1u, &desc),
                  TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_payload_submit(&ctx, 10u, true, 1u, TNW_INSTRUMENT_COUNT, 1u, &desc),
                  TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_payload_submit(&ctx, 10u, true, 1u, TNW_INSTRUMENT_LWIR, 1u, NULL),
                  TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_payload_credits_used(&ctx), 0u);

    /* Submit and idempotent duplicate request. */
    TNW_CHECK_U64(tnw_payload_submit(&ctx, 10u, true, 1u, TNW_INSTRUMENT_LWIR, 7u, &desc),
                  TNW_OK);
    TNW_CHECK_U64(desc, 1u);
    TNW_CHECK_U64(tnw_payload_credits_used(&ctx), 1u);
    const tnw_payload_descriptor *d = tnw_payload_find(&ctx, desc);
    TNW_CHECK(d != NULL);
    if (d != NULL) {
        TNW_CHECK_U64(d->state, TNW_DESC_ACQUIRING);
        TNW_CHECK_U64(d->instrument, TNW_INSTRUMENT_LWIR);
        TNW_CHECK_U64(d->mode, 7u);
        TNW_CHECK_U64(d->request_id, 1u);
        TNW_CHECK_U64(d->submitted_time, 10u);
    }
    uint64_t duplicate = 999u;
    TNW_CHECK_U64(tnw_payload_submit(&ctx, 11u, true, 1u, TNW_INSTRUMENT_LWIR, 7u, &duplicate),
                  TNW_ERR_BUSY);
    TNW_CHECK_U64(duplicate, 1u);
    TNW_CHECK_U64(tnw_payload_credits_used(&ctx), 1u);
    TNW_CHECK(tnw_payload_find_request(&ctx, 1u) == d);
    TNW_CHECK(tnw_payload_find_request(&ctx, 99u) == NULL);

    /* Outstanding and credit limits. */
    uint64_t desc2 = 0;
    TNW_CHECK_U64(tnw_payload_submit(&ctx, 12u, true, 2u, TNW_INSTRUMENT_GNSS_R, 2u, &desc2),
                  TNW_OK);
    TNW_CHECK_U64(desc2, 2u);
    TNW_CHECK_U64(tnw_payload_submit(&ctx, 13u, true, 3u, TNW_INSTRUMENT_VNIR, 3u, &desc),
                  TNW_ERR_FULL);
    TNW_CHECK_U64(tnw_payload_credits_used(&ctx), 2u);

    /* CRC failure quarantines and retains credit until explicit purge. */
    TNW_CHECK_U64(tnw_payload_complete(&ctx, 1u, 1u, 100u, false, 20u, 30u), TNW_ERR_CORRUPT);
    d = tnw_payload_find(&ctx, 1u);
    TNW_CHECK(d != NULL);
    if (d != NULL) {
        TNW_CHECK_U64(d->state, TNW_DESC_QUARANTINED);
    }
    TNW_CHECK_U64(tnw_payload_credits_used(&ctx), 2u);
    TNW_CHECK_U64(tnw_payload_quarantine_count(&ctx), 1u);
    TNW_CHECK_U64(tnw_payload_downlink_done(&ctx, 1u), TNW_ERR_STATE);
    /* Purge only valid for QUARANTINED; frees slot and credit. */
    TNW_CHECK_U64(tnw_payload_purge(&ctx, 1u), TNW_OK);
    TNW_CHECK_U64(tnw_payload_credits_used(&ctx), 1u);
    TNW_CHECK(tnw_payload_find(&ctx, 1u) == NULL);
    TNW_CHECK_U64(tnw_payload_purge(&ctx, 1u), TNW_ERR_STALE);
    TNW_CHECK_U64(tnw_payload_purge(&ctx, 2u), TNW_ERR_STATE);

    /* Successful completion, duplicate completion, downlink release. */
    TNW_CHECK_U64(tnw_payload_complete(&ctx, 2u, 4u, 1500u, true, 20u, 30u), TNW_OK);
    d = tnw_payload_find(&ctx, 2u);
    TNW_CHECK(d != NULL);
    if (d != NULL) {
        TNW_CHECK_U64(d->state, TNW_DESC_READY);
        TNW_CHECK_U64(d->sequence, 4u);
        TNW_CHECK_U64(d->byte_count, 1500u);
        TNW_CHECK_U64(d->capture_time, 20u);
        TNW_CHECK_U64(d->completed_time, 30u);
        TNW_CHECK(d->crc_ok);
    }
    TNW_CHECK_U64(tnw_payload_complete(&ctx, 2u, 5u, 1500u, true, 20u, 31u), TNW_ERR_STATE);
    TNW_CHECK_U64(tnw_payload_credits_used(&ctx), 1u);
    TNW_CHECK_U64(tnw_payload_downlink_done(&ctx, 2u), TNW_OK);
    TNW_CHECK_U64(tnw_payload_credits_used(&ctx), 0u);
    TNW_CHECK(tnw_payload_find(&ctx, 2u) == NULL);
    TNW_CHECK_U64(tnw_payload_downlink_done(&ctx, 2u), TNW_ERR_STALE);

    /* Sequence zero, stale sequence, oversized/zero length and inconsistent
     * capture time each quarantine the product. */
    TNW_CHECK_U64(tnw_payload_init(&ctx, &policy), TNW_OK);
    uint64_t d0 = 0;
    TNW_CHECK_U64(tnw_payload_submit(&ctx, 100u, true, 10u, TNW_INSTRUMENT_GNSS_R, 1u, &d0),
                  TNW_OK);
    TNW_CHECK_U64(tnw_payload_complete(&ctx, d0, 0u, 100u, true, 110u, 120u), TNW_ERR_CORRUPT);
    TNW_CHECK_U64(tnw_payload_purge(&ctx, d0), TNW_OK);

    TNW_CHECK_U64(tnw_payload_submit(&ctx, 100u, true, 11u, TNW_INSTRUMENT_GNSS_R, 1u, &d0),
                  TNW_OK);
    TNW_CHECK_U64(tnw_payload_complete(&ctx, d0, 5u, 100u, true, 110u, 120u), TNW_OK);
    TNW_CHECK_U64(tnw_payload_downlink_done(&ctx, d0), TNW_OK);
    TNW_CHECK_U64(tnw_payload_submit(&ctx, 130u, true, 12u, TNW_INSTRUMENT_GNSS_R, 1u, &d0),
                  TNW_OK);
    TNW_CHECK_U64(tnw_payload_complete(&ctx, d0, 5u, 100u, true, 140u, 150u), TNW_ERR_STALE);
    TNW_CHECK_U64(tnw_payload_purge(&ctx, d0), TNW_OK);

    TNW_CHECK_U64(tnw_payload_submit(&ctx, 130u, true, 13u, TNW_INSTRUMENT_LWIR, 1u, &d0),
                  TNW_OK);
    TNW_CHECK_U64(tnw_payload_complete(&ctx, d0, 6u, 1001u, true, 140u, 150u), TNW_ERR_RANGE);
    TNW_CHECK_U64(tnw_payload_purge(&ctx, d0), TNW_OK);
    TNW_CHECK_U64(tnw_payload_submit(&ctx, 130u, true, 14u, TNW_INSTRUMENT_LWIR, 1u, &d0),
                  TNW_OK);
    TNW_CHECK_U64(tnw_payload_complete(&ctx, d0, 6u, 0u, true, 140u, 150u), TNW_ERR_RANGE);
    TNW_CHECK_U64(tnw_payload_purge(&ctx, d0), TNW_OK);
    TNW_CHECK_U64(tnw_payload_submit(&ctx, 130u, true, 15u, TNW_INSTRUMENT_LWIR, 1u, &d0),
                  TNW_OK);
    TNW_CHECK_U64(tnw_payload_complete(&ctx, d0, 6u, 10u, true, 150u, 140u), TNW_ERR_RANGE);
    TNW_CHECK_U64(tnw_payload_purge(&ctx, d0), TNW_OK);
    TNW_CHECK_U64(tnw_payload_submit(&ctx, 130u, true, 16u, TNW_INSTRUMENT_LWIR, 1u, &d0),
                  TNW_OK);
    TNW_CHECK_U64(tnw_payload_complete(&ctx, d0, 6u, 10u, true, 129u, 140u), TNW_ERR_RANGE);
    TNW_CHECK_U64(tnw_payload_purge(&ctx, d0), TNW_OK);

    /* Timeout quarantines only expired ACQUIRING descriptors. */
    TNW_CHECK_U64(tnw_payload_init(&ctx, &policy), TNW_OK);
    uint64_t a = 0;
    uint64_t b = 0;
    TNW_CHECK_U64(tnw_payload_submit(&ctx, 100u, true, 20u, TNW_INSTRUMENT_LWIR, 1u, &a),
                  TNW_OK);
    TNW_CHECK_U64(tnw_payload_submit(&ctx, 150u, true, 21u, TNW_INSTRUMENT_GNSS_R, 1u, &b),
                  TNW_OK);
    TNW_CHECK_U64(tnw_payload_expire(&ctx, 199u), TNW_OK);
    TNW_CHECK_U64(tnw_payload_find(&ctx, a)->state, TNW_DESC_ACQUIRING);
    TNW_CHECK_U64(tnw_payload_expire(&ctx, 200u), TNW_OK);
    TNW_CHECK_U64(tnw_payload_find(&ctx, a)->state, TNW_DESC_QUARANTINED);
    TNW_CHECK_U64(tnw_payload_find(&ctx, b)->state, TNW_DESC_ACQUIRING);
    TNW_CHECK_U64(tnw_payload_quarantine_count(&ctx), 1u);
    TNW_CHECK_U64(tnw_payload_complete(&ctx, a, 1u, 10u, true, 110u, 201u), TNW_ERR_STATE);
    TNW_CHECK_U64(tnw_payload_purge(&ctx, a), TNW_OK);
    TNW_CHECK_U64(tnw_payload_complete(&ctx, b, 7u, 10u, true, 160u, 201u), TNW_OK);
    TNW_CHECK_U64(tnw_payload_credits_used(&ctx), 1u);

    /* Credit exhaustion: two READY products plus one ACQUIRING fill all three
     * credits, blocking a fourth even though outstanding limit permits it. */
    TNW_CHECK_U64(tnw_payload_init(&ctx, &policy), TNW_OK);
    uint64_t p[3] = {0, 0, 0};
    TNW_CHECK_U64(tnw_payload_submit(&ctx, 10u, true, 30u, TNW_INSTRUMENT_LWIR, 1u, &p[0]),
                  TNW_OK);
    TNW_CHECK_U64(tnw_payload_submit(&ctx, 10u, true, 31u, TNW_INSTRUMENT_LWIR, 1u, &p[1]),
                  TNW_OK);
    TNW_CHECK_U64(tnw_payload_complete(&ctx, p[0], 1u, 10u, true, 11u, 12u), TNW_OK);
    TNW_CHECK_U64(tnw_payload_complete(&ctx, p[1], 2u, 10u, true, 11u, 12u), TNW_OK);
    TNW_CHECK_U64(tnw_payload_submit(&ctx, 13u, true, 32u, TNW_INSTRUMENT_LWIR, 1u, &p[2]),
                  TNW_OK);
    uint64_t p3 = 0;
    TNW_CHECK_U64(tnw_payload_submit(&ctx, 13u, true, 33u, TNW_INSTRUMENT_LWIR, 1u, &p3),
                  TNW_ERR_FULL);
    TNW_CHECK_U64(tnw_payload_credits_used(&ctx), 3u);

    TNW_CHECK_U64(tnw_payload_init(NULL, &policy), TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_payload_complete(&ctx, 0u, 1u, 1u, true, 1u, 1u), TNW_ERR_STALE);
    TNW_CHECK_U64(tnw_payload_expire(NULL, 1u), TNW_ERR_INVALID);

    return tnw_test_summary("payload");
}
