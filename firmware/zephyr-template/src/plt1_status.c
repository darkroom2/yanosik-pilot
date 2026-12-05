#include "plt1_status.h"

#define PLT1_HEADER_SIZE 6U
#define PLT1_STATUS_MIN_SIZE 13U

enum plt1_status_result plt1_status_decode(const uint8_t *data,
                                           size_t data_len,
                                           struct status_cmd *cmd)
{
    if (data == NULL || cmd == NULL) {
        return PLT1_STATUS_INVALID;
    }
    if (data_len < PLT1_HEADER_SIZE ||
        data[0] != 0xFF || data[1] != 0xFF ||
        data[2] != 'P' || data[3] != 'L' ||
        data[4] != 'T' || data[5] != '1') {
        return PLT1_STATUS_NOT_MATCHED;
    }
    if (data_len < PLT1_STATUS_MIN_SIZE) {
        return PLT1_STATUS_INVALID;
    }

    struct status_cmd decoded = {
        .prio = data[6],
        .rgb_mask = data[7],
        .blinks = data[8],
        .beep_freq_hz = (uint16_t)data[9] |
                        ((uint16_t)data[10] << 8),
        .beep_ms = (uint16_t)data[11] |
                   ((uint16_t)data[12] << 8),
    };
    if (decoded.prio > PRIO_HIGH || decoded.rgb_mask > 0x07U ||
        decoded.blinks < 1U || decoded.blinks > 8U ||
        decoded.beep_freq_hz < 1U || decoded.beep_freq_hz > 5000U ||
        decoded.beep_ms < 1U || decoded.beep_ms > 500U) {
        return PLT1_STATUS_INVALID;
    }

    *cmd = decoded;
    return PLT1_STATUS_VALID;
}
