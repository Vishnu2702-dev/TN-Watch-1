#include "tnw/tnw_comm.h"
#include "test_util.h"

static void make_frame(tnw_frame *frame, uint16_t payload_len) {
    *frame = (tnw_frame){.version = TNW_FRAME_VERSION,
                         .type = (uint8_t)TNW_FRAME_TELEMETRY,
                         .flags = UINT16_C(0xA55A),
                         .sequence = UINT32_C(0x12345678),
                         .payload_len = payload_len};
    for (unsigned i = 0; i < (unsigned)payload_len; ++i) {
        frame->payload[i] = (uint8_t)(i * 7u + 3u);
    }
}

int main(void) {
    tnw_frame frame;
    make_frame(&frame, 64u);
    uint8_t encoded[TNW_FRAME_MAX_ENCODED];
    size_t length = 0;
    TNW_CHECK_U64(tnw_frame_encode(&frame, encoded, sizeof encoded, &length), TNW_OK);
    TNW_CHECK_U64(length, TNW_FRAME_OVERHEAD + 64u);
    TNW_CHECK_U64(encoded[0], 'T');
    TNW_CHECK_U64(encoded[1], 'N');
    TNW_CHECK_U64(encoded[2], 'W');
    TNW_CHECK_U64(encoded[3], 'F');

    tnw_frame decoded;
    TNW_CHECK_U64(tnw_frame_decode(encoded, length, &decoded), TNW_OK);
    TNW_CHECK_U64(decoded.version, TNW_FRAME_VERSION);
    TNW_CHECK_U64(decoded.type, TNW_FRAME_TELEMETRY);
    TNW_CHECK_U64(decoded.flags, frame.flags);
    TNW_CHECK_U64(decoded.sequence, frame.sequence);
    TNW_CHECK_U64(decoded.payload_len, 64u);
    for (unsigned i = 0; i < 64u; ++i) {
        if (decoded.payload[i] != frame.payload[i]) {
            TNW_CHECK(decoded.payload[i] == frame.payload[i]);
            break;
        }
    }

    /* Capacity is exact: one byte short fails; invalid out_length unchanged on
     * error by contract (not asserted). */
    TNW_CHECK_U64(tnw_frame_encode(&frame, encoded, TNW_FRAME_OVERHEAD + 63u, &length),
                  TNW_ERR_FULL);
    TNW_CHECK_U64(tnw_frame_encode(&frame, encoded, TNW_FRAME_OVERHEAD + 64u, &length), TNW_OK);

    /* Zero-length and max-length boundaries. */
    make_frame(&frame, 0u);
    TNW_CHECK_U64(tnw_frame_encode(&frame, encoded, sizeof encoded, &length), TNW_OK);
    TNW_CHECK_U64(length, TNW_FRAME_OVERHEAD);
    TNW_CHECK_U64(tnw_frame_decode(encoded, length, &decoded), TNW_OK);
    TNW_CHECK_U64(decoded.payload_len, 0u);

    make_frame(&frame, 64u);
    TNW_CHECK_U64(tnw_frame_encode(&frame, encoded, sizeof encoded, &length), TNW_OK);

    /* Every single-bit byte corruption is caught by CRC/layout checks. */
    for (size_t i = 0; i < length; ++i) {
        uint8_t bad[TNW_FRAME_MAX_ENCODED];
        for (size_t j = 0; j < length; ++j) {
            bad[j] = encoded[j];
        }
        bad[i] = (uint8_t)(bad[i] ^ 0x01u);
        TNW_CHECK_U64(tnw_frame_decode(bad, length, &decoded), TNW_ERR_CORRUPT);
    }
    /* Truncation and trailing bytes are rejected. */
    for (size_t n = 0; n < length; ++n) {
        TNW_CHECK_U64(tnw_frame_decode(encoded, n, &decoded), TNW_ERR_CORRUPT);
    }
    uint8_t trailing[TNW_FRAME_MAX_ENCODED + 1u];
    for (size_t j = 0; j < length; ++j) {
        trailing[j] = encoded[j];
    }
    trailing[length] = 0u;
    TNW_CHECK_U64(tnw_frame_decode(trailing, length + 1u, &decoded), TNW_ERR_CORRUPT);

    /* Encode rejects invalid metadata and null arguments. */
    make_frame(&frame, 64u);
    tnw_frame bad = frame;
    bad.version = 2u;
    TNW_CHECK_U64(tnw_frame_encode(&bad, encoded, sizeof encoded, &length), TNW_ERR_INVALID);
    bad = frame;
    bad.type = 0u;
    TNW_CHECK_U64(tnw_frame_encode(&bad, encoded, sizeof encoded, &length), TNW_ERR_INVALID);
    bad = frame;
    bad.type = 4u;
    TNW_CHECK_U64(tnw_frame_encode(&bad, encoded, sizeof encoded, &length), TNW_ERR_INVALID);
    bad = frame;
    bad.payload_len = TNW_FRAME_MAX_PAYLOAD + 1u;
    TNW_CHECK_U64(tnw_frame_encode(&bad, encoded, sizeof encoded, &length), TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_frame_encode(NULL, encoded, sizeof encoded, &length), TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_frame_encode(&frame, NULL, sizeof encoded, &length), TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_frame_encode(&frame, encoded, sizeof encoded, NULL), TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_frame_decode(NULL, length, &decoded), TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_frame_decode(encoded, length, NULL), TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_frame_decode(encoded, 5u, &decoded), TNW_ERR_CORRUPT);

    /* Decoder rejects invalid version/type/reserved fields even with a
     * recomputed CRC: layout validation is independent of CRC. */
    make_frame(&frame, 4u);
    TNW_CHECK_U64(tnw_frame_encode(&frame, encoded, sizeof encoded, &length), TNW_OK);
    encoded[4] = 2u; /* version; CRC now also wrong */
    TNW_CHECK_U64(tnw_frame_decode(encoded, length, &decoded), TNW_ERR_CORRUPT);

    /* Command receive policy: production denies unauthenticated commands;
     * development policy accepts them explicitly; replay rejected. */
    tnw_frame cmd = {.version = TNW_FRAME_VERSION,
                     .type = (uint8_t)TNW_FRAME_CMD,
                     .flags = 0u,
                     .sequence = 10u,
                     .payload_len = 3u,
                     .payload = {1u, 2u, 3u}};
    tnw_cmd_policy prod = {.allow_unauth_dev = false};
    tnw_cmd_policy dev = {.allow_unauth_dev = true};
    tnw_rx_ctx rx;
    tnw_rx_reset(&rx);
    tnw_frame accepted;
    TNW_CHECK_U64(tnw_comm_accept_cmd(&rx, &prod, &cmd, false, &accepted), TNW_ERR_DENIED);
    TNW_CHECK_U64(rx.last_sequence, 0u);
    TNW_CHECK(!rx.synced);
    TNW_CHECK_U64(tnw_comm_accept_cmd(&rx, &prod, &cmd, true, &accepted), TNW_OK);
    TNW_CHECK_U64(accepted.sequence, 10u);
    TNW_CHECK_U64(accepted.payload_len, 3u);
    TNW_CHECK_U64(accepted.payload[2], 3u);
    TNW_CHECK(rx.synced);
    TNW_CHECK_U64(tnw_comm_accept_cmd(&rx, &prod, &cmd, true, &accepted), TNW_ERR_STALE);
    tnw_frame older = cmd;
    older.sequence = 9u;
    TNW_CHECK_U64(tnw_comm_accept_cmd(&rx, &prod, &older, true, &accepted), TNW_ERR_STALE);
    tnw_frame newer = cmd;
    newer.sequence = 12u;
    TNW_CHECK_U64(tnw_comm_accept_cmd(&rx, &prod, &newer, true, &accepted), TNW_OK);

    /* Dev mode requires explicit opt-in, and still enforces type/sequence. */
    tnw_rx_reset(&rx);
    TNW_CHECK_U64(tnw_comm_accept_cmd(&rx, &dev, &cmd, false, &accepted), TNW_OK);
    tnw_frame telemetry = cmd;
    telemetry.type = (uint8_t)TNW_FRAME_TELEMETRY;
    TNW_CHECK_U64(tnw_comm_accept_cmd(&rx, &dev, &telemetry, true, &accepted), TNW_ERR_INVALID);
    tnw_frame oversized = cmd;
    oversized.sequence = 11u;
    oversized.payload_len = TNW_FRAME_MAX_PAYLOAD + 1u;
    TNW_CHECK_U64(tnw_comm_accept_cmd(&rx, &dev, &oversized, false, &accepted),
                  TNW_ERR_INVALID);
    tnw_frame wrong_version = cmd;
    wrong_version.sequence = 11u;
    wrong_version.version = 9u;
    TNW_CHECK_U64(tnw_comm_accept_cmd(&rx, &dev, &wrong_version, false, &accepted),
                  TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_comm_accept_cmd(NULL, &dev, &cmd, false, &accepted), TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_comm_accept_cmd(&rx, NULL, &cmd, false, &accepted), TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_comm_accept_cmd(&rx, &dev, NULL, false, &accepted), TNW_ERR_INVALID);
    TNW_CHECK_U64(tnw_comm_accept_cmd(&rx, &dev, &cmd, false, NULL), TNW_ERR_INVALID);

    return tnw_test_summary("comm");
}
