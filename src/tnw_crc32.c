#include "tnw/tnw_crc32.h"

uint32_t tnw_crc32_update(uint32_t state, const void *data, size_t length) {
    const uint8_t *bytes = (const uint8_t *)data;
    uint32_t crc = state;
    for (size_t i = 0; i < length; ++i) {
        crc ^= bytes[i];
        for (unsigned bit = 0; bit < 8u; ++bit) {
            uint32_t mask = 0u - (crc & 1u);
            crc = (crc >> 1u) ^ (UINT32_C(0xEDB88320) & mask);
        }
    }
    return crc;
}

uint32_t tnw_crc32(const void *data, size_t length) {
    return ~tnw_crc32_update(UINT32_C(0xFFFFFFFF), data, length);
}
