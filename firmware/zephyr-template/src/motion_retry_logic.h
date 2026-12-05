#ifndef MOTION_RETRY_LOGIC_H
#define MOTION_RETRY_LOGIC_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum int1_retry_action {
    INT1_RETRY_DELAYED,
    INT1_RETRY_IMMEDIATE,
    INT1_RETRY_LIMIT_REACHED,
};

struct int1_retry_decision {
    enum int1_retry_action action;
    bool limit_reached;
    uint8_t next_retry_count;
};

struct int1_retry_decision int1_retry_decide(uint8_t retry_count,
                                             uint8_t retry_limit,
                                             bool edge_arrived);

#ifdef __cplusplus
}
#endif

#endif
