#ifndef TNW_CRC32_H
#define TNW_CRC32_H
#include <stddef.h>
#include <stdint.h>

/* CRC-32/ISO-HDLC (IEEE 802.3, reflected polynomial 0xEDB88320).  This is a
 * transport/storage integrity check, not a cryptographic authenticator. */
uint32_t tnw_crc32_update(uint32_t state, const void *data, size_t length);
uint32_t tnw_crc32(const void *data, size_t length);
#endif
