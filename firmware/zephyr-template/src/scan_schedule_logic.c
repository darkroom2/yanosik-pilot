#include "scan_schedule_logic.h"

enum scan_stop_action scan_window_stop_decide(bool scan_was_active,
                                               bool stop_scheduled)
{
    if (scan_was_active && stop_scheduled) {
        return SCAN_STOP_KEEP;
    }
    return SCAN_STOP_RESCHEDULE;
}
