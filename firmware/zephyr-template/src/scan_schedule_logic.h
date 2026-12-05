#ifndef SCAN_SCHEDULE_LOGIC_H
#define SCAN_SCHEDULE_LOGIC_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

enum scan_stop_action {
    SCAN_STOP_KEEP,
    SCAN_STOP_RESCHEDULE,
};

enum scan_stop_action scan_window_stop_decide(bool scan_was_active,
                                               bool stop_scheduled);

#ifdef __cplusplus
}
#endif

#endif
