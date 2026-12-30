#ifndef AP2_HAP_TLV8_H
#define AP2_HAP_TLV8_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Standard HAP TLV8 tags (Apple HomeKit Accessory Protocol R2 §4.6). */
enum {
    HAP_TLV_METHOD      = 0x00,
    HAP_TLV_IDENTIFIER  = 0x01,
    HAP_TLV_SALT        = 0x02,
    HAP_TLV_PUBLIC_KEY  = 0x03,
    HAP_TLV_PROOF       = 0x04,
    HAP_TLV_ENCRYPTED   = 0x05,
    HAP_TLV_STATE       = 0x06,
    HAP_TLV_ERROR       = 0x07,
    HAP_TLV_RETRY_DELAY = 0x08,
    HAP_TLV_CERTIFICATE = 0x09,
    HAP_TLV_SIGNATURE   = 0x0A,
    HAP_TLV_PERMISSIONS = 0x0B,
    HAP_TLV_FRAGMENT    = 0x0C,
    HAP_TLV_FRAG_LAST   = 0x0D,
    HAP_TLV_FLAGS       = 0x13,
    HAP_TLV_SEPARATOR   = 0xFF,
};

/* Standard HAP TLV8 error codes. */
enum {
    HAP_ERR_UNKNOWN        = 0x01,
    HAP_ERR_AUTHENTICATION = 0x02,
    HAP_ERR_BACKOFF        = 0x03,
    HAP_ERR_MAX_PEERS      = 0x04,
    HAP_ERR_MAX_TRIES      = 0x05,
    HAP_ERR_UNAVAILABLE    = 0x06,
    HAP_ERR_BUSY           = 0x07,
};

/* Encode a TLV8 item, automatically splitting values > 255 bytes into consecutive frames.
 * Returns 0 on success, -1 if capacity is insufficient. */
int ap2_tlv8_append(uint8_t *out, size_t capacity, size_t *offset,
                    uint8_t type, const uint8_t *data, size_t len);

/* Append a single-byte TLV8 value. */
int ap2_tlv8_append_u8(uint8_t *out, size_t capacity, size_t *offset,
                       uint8_t type, uint8_t value);

/* Find and reassemble a TLV8 item by tag across consecutive fragments.
 * Returns 0 on success (with *out_len set), -1 if not found or buffer too small. */
int ap2_tlv8_find(const uint8_t *input, size_t input_len,
                  uint8_t type, uint8_t *out, size_t out_capacity, size_t *out_len);

/* Convenience helper to read a single-byte TLV8 value. */
int ap2_tlv8_find_u8(const uint8_t *input, size_t input_len,
                     uint8_t type, uint8_t *out_value);

#ifdef __cplusplus
}
#endif

#endif  /* AP2_HAP_TLV8_H */
