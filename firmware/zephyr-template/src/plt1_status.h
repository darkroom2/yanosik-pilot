#ifndef PLT1_STATUS_H
#define PLT1_STATUS_H

#include <stddef.h>
#include <stdint.h>

#include "pilot_events.h"

#ifdef __cplusplus
extern "C" {
#endif

enum plt1_status_result {
    PLT1_STATUS_NOT_MATCHED,
    PLT1_STATUS_INVALID,
    PLT1_STATUS_VALID,
};

enum plt1_status_result plt1_status_decode(const uint8_t *data,
                                           size_t data_len,
                                           struct status_cmd *cmd);

#ifdef __cplusplus
}
#endif

#endif
