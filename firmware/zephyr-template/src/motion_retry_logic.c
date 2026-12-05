#include "motion_retry_logic.h"

struct int1_retry_decision int1_retry_decide(uint8_t retry_count,
                                             uint8_t retry_limit,
                                             bool edge_arrived)
{
    if (edge_arrived) {
        return (struct int1_retry_decision){
            .action = INT1_RETRY_IMMEDIATE,
            .limit_reached = false,
            .next_retry_count = 0U,
        };
    }
    if (retry_count >= retry_limit) {
        return (struct int1_retry_decision){
            .action = INT1_RETRY_LIMIT_REACHED,
            .limit_reached = true,
            .next_retry_count = retry_count,
        };
    }
    return (struct int1_retry_decision){
        .action = INT1_RETRY_DELAYED,
        .limit_reached = false,
        .next_retry_count = (uint8_t)(retry_count + 1U),
    };
}
