#include "tnw/tnw_comm.h"
#include "tnw/tnw_crc32.h"

static void put_u16le(uint8_t *out, uint16_t value) {
    out[0] = (uint8_t)(value & 0xFFu);
    out[1] = (uint8_t)((value >> 8u) & 0xFFu);
}

static void put_u32le(uint8_t *out, uint32_t value) {
    for (unsigned i = 0; i < 4u; ++i) {
        out[i] = (uint8_t)((value >> (8u * i)) & 0xFFu);
    }
}

static uint16_t get_u16le(const uint8_t *in) {
    return (uint16_t)((uint16_t)in[0] | (uint16_t)((uint16_t)in[1] << 8u));
}

static uint32_t get_u32le(const uint8_t *in) {
    uint32_t value = 0u;
    for (unsigned i = 0; i < 4u; ++i) {
        value |= (uint32_t)in[i] << (8u * i);
    }
    return value;
}

static bool valid_frame_type(uint8_t type) {
    return type == (uint8_t)TNW_FRAME_CMD || type == (uint8_t)TNW_FRAME_TELEMETRY ||
           type == (uint8_t)TNW_FRAME_EVENT;
}

tnw_status tnw_frame_encode(const tnw_frame *frame, uint8_t *out, size_t out_capacity,
                            size_t *out_length) {
    if (!frame || !out || !out_length) {
        return TNW_ERR_INVALID;
    }
    if (frame->version != TNW_FRAME_VERSION || !valid_frame_type(frame->type) ||
        frame->payload_len > TNW_FRAME_MAX_PAYLOAD) {
        return TNW_ERR_INVALID;
    }
    size_t total = (size_t)TNW_FRAME_OVERHEAD + (size_t)frame->payload_len;
    if (out_capacity < total) {
        return TNW_ERR_FULL;
    }
    out[0] = (uint8_t)'T';
    out[1] = (uint8_t)'N';
    out[2] = (uint8_t)'W';
    out[3] = (uint8_t)'F';
    out[4] = frame->version;
    out[5] = frame->type;
    put_u16le(&out[6], frame->flags);
    put_u32le(&out[8], frame->sequence);
    put_u16le(&out[12], frame->payload_len);
    put_u16le(&out[14], 0u);
    for (unsigned i = 0; i < (unsigned)frame->payload_len; ++i) {
        out[TNW_FRAME_HEADER_SIZE + i] = frame->payload[i];
    }
    uint32_t crc = tnw_crc32(out, total - TNW_FRAME_CRC_SIZE);
    put_u32le(&out[total - TNW_FRAME_CRC_SIZE], crc);
    *out_length = total;
    return TNW_OK;
}

tnw_status tnw_frame_decode(const uint8_t *in, size_t in_length, tnw_frame *out) {
    if (!in || !out) {
        return TNW_ERR_INVALID;
    }
    if (in_length < TNW_FRAME_OVERHEAD) {
        return TNW_ERR_CORRUPT;
    }
    if (in[0] != (uint8_t)'T' || in[1] != (uint8_t)'N' || in[2] != (uint8_t)'W' ||
        in[3] != (uint8_t)'F' || in[4] != TNW_FRAME_VERSION || get_u16le(&in[14]) != 0u) {
        return TNW_ERR_CORRUPT;
    }
    if (!valid_frame_type(in[5])) {
        return TNW_ERR_CORRUPT;
    }
    uint16_t payload_len = get_u16le(&in[12]);
    if (payload_len > TNW_FRAME_MAX_PAYLOAD) {
        return TNW_ERR_CORRUPT;
    }
    size_t expected = (size_t)TNW_FRAME_OVERHEAD + (size_t)payload_len;
    if (in_length != expected) {
        return TNW_ERR_CORRUPT;
    }
    if (get_u32le(&in[expected - TNW_FRAME_CRC_SIZE]) !=
        tnw_crc32(in, expected - TNW_FRAME_CRC_SIZE)) {
        return TNW_ERR_CORRUPT;
    }
    tnw_frame decoded = {0};
    decoded.version = in[4];
    decoded.type = in[5];
    decoded.flags = get_u16le(&in[6]);
    decoded.sequence = get_u32le(&in[8]);
    decoded.payload_len = payload_len;
    for (unsigned i = 0; i < (unsigned)payload_len; ++i) {
        decoded.payload[i] = in[TNW_FRAME_HEADER_SIZE + i];
    }
    *out = decoded;
    return TNW_OK;
}

void tnw_rx_reset(tnw_rx_ctx *ctx) {
    if (ctx) {
        *ctx = (tnw_rx_ctx){0};
    }
}

tnw_status tnw_comm_accept_cmd(tnw_rx_ctx *ctx, const tnw_cmd_policy *policy,
                               const tnw_frame *frame, bool authenticated, tnw_frame *out) {
    if (!ctx || !policy || !frame || !out) {
        return TNW_ERR_INVALID;
    }
    if (frame->version != TNW_FRAME_VERSION || frame->payload_len > TNW_FRAME_MAX_PAYLOAD ||
        frame->type != (uint8_t)TNW_FRAME_CMD) {
        return TNW_ERR_INVALID;
    }
    if (!authenticated && !policy->allow_unauth_dev) {
        return TNW_ERR_DENIED;
    }
    if (ctx->synced && frame->sequence <= ctx->last_sequence) {
        return TNW_ERR_STALE;
    }
    *out = *frame;
    ctx->last_sequence = frame->sequence;
    ctx->synced = true;
    return TNW_OK;
}
