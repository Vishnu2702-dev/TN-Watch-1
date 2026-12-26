#ifndef TNW_PAYLOAD_H
#define TNW_PAYLOAD_H
#include "tnw/tnw_types.h"

/* Descriptor-only payload product manager (development model).
 *
 * The payload/PDHU domain owns all image buffers and DMA.  This interface
 * accepts and returns only bounded metadata (ids, sequence, times, lengths,
 * credit/CRC status).  There is deliberately no image-byte pointer or copy
 * API in the OBC-side model.  Exact descriptor encoding, storage geometry,
 * downlink policy and integrity algorithm require approved payload ICDs. */

#define TNW_PAYLOAD_MAX_DESCRIPTORS 16u

typedef enum {
    TNW_INSTRUMENT_LWIR = 0, /* LWIR 8-12 um microbolometer */
    TNW_INSTRUMENT_GNSS_R,   /* GNSS-R L1/L5 reflectometry receiver */
    TNW_INSTRUMENT_VNIR,     /* compact VNIR hyperspectral spectrometer */
    TNW_INSTRUMENT_COUNT
} tnw_instrument;

typedef struct {
    uint32_t max_credits; /* 1..TNW_PAYLOAD_MAX_DESCRIPTORS */
    uint32_t max_outstanding;
    uint64_t max_product_bytes[TNW_INSTRUMENT_COUNT];
    uint64_t acquisition_timeout; /* ticks */
} tnw_payload_policy;

typedef enum {
    TNW_DESC_FREE = 0,
    TNW_DESC_ACQUIRING,
    TNW_DESC_READY,
    TNW_DESC_QUARANTINED
} tnw_payload_state;

typedef struct {
    tnw_payload_state state;
    uint32_t instrument;
    uint32_t mode;
    uint64_t request_id;
    uint64_t descriptor_id;
    uint64_t submitted_time;
    uint64_t capture_time;
    uint64_t completed_time;
    uint64_t sequence;
    uint64_t byte_count;
    bool crc_ok;
} tnw_payload_descriptor;

typedef struct {
    bool initialized;
    tnw_payload_policy policy;
    tnw_payload_descriptor slots[TNW_PAYLOAD_MAX_DESCRIPTORS];
    uint32_t used_credits;
    uint32_t outstanding;
    uint64_t next_descriptor_id;
    uint64_t last_sequence[TNW_INSTRUMENT_COUNT];
    bool have_sequence[TNW_INSTRUMENT_COUNT];
    uint32_t completed_count;
    uint32_t downlinked_count;
    uint32_t quarantined_count;
    uint32_t timeout_count;
} tnw_payload_ctx;

tnw_status tnw_payload_validate_policy(const tnw_payload_policy *policy);
tnw_status tnw_payload_init(tnw_payload_ctx *ctx, const tnw_payload_policy *policy);

/* Submit a capture request.  Requires explicit permit from the mission
 * supervisor (nominal mode, EPS/payload power permit, thermal/storage policy).
 * A duplicate active request_id consumes no credit and returns TNW_ERR_BUSY
 * with the existing descriptor id in *out_descriptor_id. */
tnw_status tnw_payload_submit(tnw_payload_ctx *ctx, uint64_t now, bool permitted,
                              uint64_t request_id, tnw_instrument instrument, uint32_t mode,
                              uint64_t *out_descriptor_id);

/* Report PDHU completion metadata.  Invalid length, CRC, sequence or timing
 * quarantines the descriptor and retains its credit until explicit purge. */
tnw_status tnw_payload_complete(tnw_payload_ctx *ctx, uint64_t descriptor_id, uint64_t sequence,
                                uint64_t byte_count, bool crc_ok, uint64_t capture_time,
                                uint64_t now);

/* Move a READY product to downlinked and release its credit. */
tnw_status tnw_payload_downlink_done(tnw_payload_ctx *ctx, uint64_t descriptor_id);

/* Quarantine ACQUIRING descriptors whose acquisition window expired. */
tnw_status tnw_payload_expire(tnw_payload_ctx *ctx, uint64_t now);

/* Release a QUARANTINED descriptor and its credit after ground/operator purge. */
tnw_status tnw_payload_purge(tnw_payload_ctx *ctx, uint64_t descriptor_id);

const tnw_payload_descriptor *tnw_payload_find(const tnw_payload_ctx *ctx,
                                                uint64_t descriptor_id);
const tnw_payload_descriptor *tnw_payload_find_request(const tnw_payload_ctx *ctx,
                                                       uint64_t request_id);
uint32_t tnw_payload_credits_used(const tnw_payload_ctx *ctx);
uint32_t tnw_payload_quarantine_count(const tnw_payload_ctx *ctx);

#endif
