#include "scan_schedule_logic.h"

#include <errno.h>

enum scan_stop_action scan_window_stop_decide(bool scan_was_active,
                                               bool stop_scheduled)
{
    if (scan_was_active && stop_scheduled) {
        return SCAN_STOP_KEEP;
    }
    return SCAN_STOP_RESCHEDULE;
}

enum motion_scan_start_action motion_scan_start_decide(
    int result,
    uint8_t retry_count,
    uint8_t retry_limit)
{
    if (result == 0) {
        return MOTION_SCAN_START_STOP;
    }
    if (result == -EBUSY && retry_count < retry_limit) {
        return MOTION_SCAN_START_RETRY;
    }
    return MOTION_SCAN_START_STOP;
}
