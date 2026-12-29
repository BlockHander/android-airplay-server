#include "ap2_hap_tlv8.h"

#include <string.h>

int ap2_tlv8_append(uint8_t *out, size_t capacity, size_t *offset,
                    uint8_t type, const uint8_t *data, size_t len) {
    if (!out || !offset) return -1;
    if (len == 0) {
        if (*offset + 2 > capacity) return -1;
        out[(*offset)++] = type;
        out[(*offset)++] = 0;
        return 0;
    }
    if (!data) return -1;

    size_t pos = 0;
    while (pos < len) {
        size_t chunk = len - pos;
        if (chunk > 255) chunk = 255;
        if (*offset + 2 + chunk > capacity) return -1;
        out[(*offset)++] = type;
        out[(*offset)++] = (uint8_t)chunk;
        memcpy(out + *offset, data + pos, chunk);
        *offset += chunk;
        pos += chunk;
    }
    return 0;
}

int ap2_tlv8_append_u8(uint8_t *out, size_t capacity, size_t *offset,
                       uint8_t type, uint8_t value) {
    return ap2_tlv8_append(out, capacity, offset, type, &value, 1);
}

int ap2_tlv8_find(const uint8_t *input, size_t input_len,
                  uint8_t type, uint8_t *out, size_t out_capacity, size_t *out_len) {
    if (!input || !out_len) return -1;

    size_t pos = 0;
    size_t written = 0;
    int found = 0;

    while (pos + 2 <= input_len) {
        uint8_t tag = input[pos];
        uint8_t len = input[pos + 1];
        pos += 2;
        if (pos + len > input_len) return -1;

        if (tag == type) {
            if (found && written == 0) {
                /* Wait for matching consecutive fragments only */
            }
            found = 1;
            if (out) {
                if (written + len > out_capacity) return -1;
                if (len > 0) memcpy(out + written, input + pos, len);
            }
            written += len;
            /* Peek next tag: stop if not a continuation of the same tag */
            if (pos + len < input_len && input[pos + len] != type) {
                break;
            }
        }
        pos += len;
    }

    if (!found) return -1;
    *out_len = written;
    return 0;
}

int ap2_tlv8_find_u8(const uint8_t *input, size_t input_len,
                     uint8_t type, uint8_t *out_value) {
    uint8_t val = 0;
    size_t len = 0;
    if (ap2_tlv8_find(input, input_len, type, &val, 1, &len) != 0 || len != 1) {
        return -1;
    }
    if (out_value) *out_value = val;
    return 0;
}
