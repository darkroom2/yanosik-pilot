#ifndef SCAN_SCHEDULE_LOGIC_H
#define SCAN_SCHEDULE_LOGIC_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum scan_stop_action {
    SCAN_STOP_KEEP,
    SCAN_STOP_RESCHEDULE,
};

enum motion_scan_start_action {
    MOTION_SCAN_START_STOP,
    MOTION_SCAN_START_RETRY,
};

enum scan_stop_action scan_window_stop_decide(bool scan_was_active,
                                               bool stop_scheduled);
enum motion_scan_start_action motion_scan_start_decide(
    int result,
    uint8_t retry_count,
    uint8_t retry_limit);

#ifdef __cplusplus
}
#endif

#endif
