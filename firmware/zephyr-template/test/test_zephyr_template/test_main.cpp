#include <errno.h>
#include <stdint.h>

#include <unity.h>

#include "lis2dh_init.h"
#include "motion_retry_logic.h"
#include "plt1_status.h"
#include "scan_schedule_logic.h"
#include "status_led_logic.h"

void setUp(void) {}
void tearDown(void) {}

static void test_decodes_status_frame_and_little_endian_values()
{
    const uint8_t frame[] = {
        0xFF, 0xFF, 'P', 'L', 'T', '1',
        2, 5, 8, 0x88, 0x13, 0xF4, 0x01,
    };
    struct status_cmd cmd = {};

    TEST_ASSERT_EQUAL_INT(PLT1_STATUS_VALID,
                          plt1_status_decode(frame, sizeof(frame), &cmd));
    TEST_ASSERT_EQUAL_UINT8(2, cmd.prio);
    TEST_ASSERT_EQUAL_UINT8(5, cmd.rgb_mask);
    TEST_ASSERT_EQUAL_UINT8(8, cmd.blinks);
    TEST_ASSERT_EQUAL_UINT16(5000, cmd.beep_freq_hz);
    TEST_ASSERT_EQUAL_UINT16(500, cmd.beep_ms);
}

static void test_accepts_status_frame_with_trailing_extension_data()
{
    const uint8_t frame[] = {
        0xFF, 0xFF, 'P', 'L', 'T', '1',
        0, 0, 1, 1, 0, 1, 0, 0xA5,
    };
    struct status_cmd cmd = {};

    TEST_ASSERT_EQUAL_INT(PLT1_STATUS_VALID,
                          plt1_status_decode(frame, sizeof(frame), &cmd));
    TEST_ASSERT_EQUAL_UINT16(1, cmd.beep_freq_hz);
    TEST_ASSERT_EQUAL_UINT16(1, cmd.beep_ms);
}

static void test_accepts_status_frame_with_twenty_byte_payload()
{
    const uint8_t frame[] = {
        0xFF, 0xFF, 'P', 'L', 'T', '1',
        0, 1, 1, 1, 0, 1, 0,
        0xA5, 0x5A, 0x11, 0x22, 0x33, 0x44, 0x55,
    };
    struct status_cmd cmd = {};

    TEST_ASSERT_EQUAL_UINT(20, sizeof(frame));
    TEST_ASSERT_EQUAL_INT(PLT1_STATUS_VALID,
                          plt1_status_decode(frame, sizeof(frame), &cmd));
    TEST_ASSERT_EQUAL_UINT8(1, cmd.rgb_mask);
    TEST_ASSERT_EQUAL_UINT8(1, cmd.blinks);
}

static void test_rejects_status_frame_with_header_only_length()
{
    const uint8_t frame[] = {0xFF, 0xFF, 'P', 'L', 'T', '1'};
    struct status_cmd cmd = {};

    TEST_ASSERT_EQUAL_INT(PLT1_STATUS_INVALID,
                          plt1_status_decode(frame, sizeof(frame), &cmd));
}

static void test_rejects_matching_but_truncated_status_frame()
{
    const uint8_t frame[] = {
        0xFF, 0xFF, 'P', 'L', 'T', '1', 1, 0, 1, 1, 0, 1,
    };
    struct status_cmd cmd = {};

    TEST_ASSERT_EQUAL_INT(PLT1_STATUS_INVALID,
                          plt1_status_decode(frame, sizeof(frame), &cmd));
}

static void test_ignores_other_manufacturer_frames()
{
    const uint8_t frame[] = {
        0x4C, 0x00, 'P', 'L', 'T', '1', 1, 0, 1, 1, 0, 1, 0,
    };
    struct status_cmd cmd = {};

    TEST_ASSERT_EQUAL_INT(PLT1_STATUS_NOT_MATCHED,
                          plt1_status_decode(frame, sizeof(frame), &cmd));
}

static void test_rejects_silent_ble_status_frames()
{
    const uint8_t no_frequency[] = {
        0xFF, 0xFF, 'P', 'L', 'T', '1', 1, 0, 1, 0, 0, 1, 0,
    };
    const uint8_t no_duration[] = {
        0xFF, 0xFF, 'P', 'L', 'T', '1', 1, 0, 1, 1, 0, 0, 0,
    };
    struct status_cmd cmd = {};

    TEST_ASSERT_EQUAL_INT(PLT1_STATUS_INVALID,
                          plt1_status_decode(no_frequency,
                                             sizeof(no_frequency), &cmd));
    TEST_ASSERT_EQUAL_INT(PLT1_STATUS_INVALID,
                          plt1_status_decode(no_duration,
                                             sizeof(no_duration), &cmd));
}

static void test_rejects_out_of_range_status_fields()
{
    const uint8_t invalid_frames[][13] = {
        {0xFF, 0xFF, 'P', 'L', 'T', '1', 3, 0, 1, 1, 0, 1, 0},
        {0xFF, 0xFF, 'P', 'L', 'T', '1', 1, 8, 1, 1, 0, 1, 0},
        {0xFF, 0xFF, 'P', 'L', 'T', '1', 1, 0, 0, 1, 0, 1, 0},
        {0xFF, 0xFF, 'P', 'L', 'T', '1', 1, 0, 9, 1, 0, 1, 0},
        {0xFF, 0xFF, 'P', 'L', 'T', '1', 1, 0, 1, 0x89, 0x13, 1, 0},
        {0xFF, 0xFF, 'P', 'L', 'T', '1', 1, 0, 1, 1, 0, 0xF5, 0x01},
    };
    struct status_cmd cmd = {};

    for (const auto &frame : invalid_frames) {
        TEST_ASSERT_EQUAL_INT(PLT1_STATUS_INVALID,
                              plt1_status_decode(frame, sizeof(frame), &cmd));
    }
}

static void test_silent_command_does_not_change_pwm_unless_preempting_tone()
{
    TEST_ASSERT_EQUAL_INT(STATUS_PWM_NO_ACTION,
                          status_pwm_action_for(false, false, 0, 0));
    TEST_ASSERT_EQUAL_INT(STATUS_PWM_NO_ACTION,
                          status_pwm_action_for(true, false, 0, 0));
    TEST_ASSERT_EQUAL_INT(STATUS_PWM_STOP,
                          status_pwm_action_for(true, true, 0, 0));
    TEST_ASSERT_EQUAL_INT(STATUS_PWM_NO_ACTION,
                          status_pwm_action_for(false, true, 440, 50));
    TEST_ASSERT_EQUAL_INT(STATUS_PWM_START,
                          status_pwm_action_for(false, false, 440, 50));
}

static void test_only_higher_priority_status_preempts_active_status()
{
    TEST_ASSERT_FALSE(status_command_preempts_active(false, 3, 0));
    TEST_ASSERT_TRUE(status_command_preempts_active(true, 3, 2));
    TEST_ASSERT_FALSE(status_command_preempts_active(true, 2, 2));
    TEST_ASSERT_FALSE(status_command_preempts_active(true, 1, 2));
}

struct lis2dh_operation {
    bool write;
    uint8_t reg;
    uint8_t value;
};

struct fake_lis2dh_bus {
    mutable struct lis2dh_operation operations[10];
    mutable int calls;
    int fail_call;
};

static int fake_write_reg(const void *context, uint8_t reg, uint8_t value)
{
    const struct fake_lis2dh_bus *bus =
        static_cast<const struct fake_lis2dh_bus *>(context);
    bus->operations[bus->calls] = {true, reg, value};
    bus->calls++;
    return bus->calls == bus->fail_call ? -EIO : 0;
}

static int fake_read_reg(const void *context, uint8_t reg, uint8_t *value)
{
    const struct fake_lis2dh_bus *bus =
        static_cast<const struct fake_lis2dh_bus *>(context);
    bus->operations[bus->calls] = {false, reg, 0};
    bus->calls++;
    *value = 0;
    return bus->calls == bus->fail_call ? -EIO : 0;
}

static void test_lis2dh_clears_latches_after_register_configuration()
{
    static const struct lis2dh_operation expected[] = {
        {true, 0x20, 0x57}, {true, 0x21, 0x09},
        {true, 0x22, 0x40}, {true, 0x23, 0x88},
        {true, 0x24, 0x08}, {true, 0x30, 0x2A},
        {true, 0x32, 0x18}, {true, 0x33, 0x02},
        {false, 0x26, 0}, {false, 0x31, 0},
    };
    struct fake_lis2dh_bus bus = {};

    TEST_ASSERT_EQUAL_INT(0, lis2dh_configure_wake_on_motion(
                                 &bus, fake_write_reg, fake_read_reg));
    TEST_ASSERT_EQUAL_INT(10, bus.calls);
    for (int i = 0; i < bus.calls; i++) {
        TEST_ASSERT_EQUAL_INT(expected[i].write, bus.operations[i].write);
        TEST_ASSERT_EQUAL_UINT8(expected[i].reg, bus.operations[i].reg);
        TEST_ASSERT_EQUAL_UINT8(expected[i].value, bus.operations[i].value);
    }
}

static void test_lis2dh_stops_configuration_when_latch_clear_fails()
{
    struct fake_lis2dh_bus bus = {};
    bus.fail_call = 10;

    TEST_ASSERT_EQUAL_INT(-EIO, lis2dh_configure_wake_on_motion(
                                    &bus, fake_write_reg, fake_read_reg));
    TEST_ASSERT_EQUAL_INT(10, bus.calls);
}

static void test_lis2dh_stops_after_register_write_failure()
{
    struct fake_lis2dh_bus bus = {};
    bus.fail_call = 3;

    TEST_ASSERT_EQUAL_INT(-EIO, lis2dh_configure_wake_on_motion(
                                    &bus, fake_write_reg, fake_read_reg));
    TEST_ASSERT_EQUAL_INT(3, bus.calls);
}

static void test_lis2dh_stops_after_first_register_write_failure()
{
    struct fake_lis2dh_bus bus = {};
    bus.fail_call = 1;

    TEST_ASSERT_EQUAL_INT(-EIO, lis2dh_configure_wake_on_motion(
                                    &bus, fake_write_reg, fake_read_reg));
    TEST_ASSERT_EQUAL_INT(1, bus.calls);
    TEST_ASSERT_TRUE(bus.operations[0].write);
    TEST_ASSERT_EQUAL_UINT8(0x20, bus.operations[0].reg);
}

static void test_lis2dh_stops_after_high_pass_filter_read_failure()
{
    struct fake_lis2dh_bus bus = {};
    bus.fail_call = 9;

    TEST_ASSERT_EQUAL_INT(-EIO, lis2dh_configure_wake_on_motion(
                                    &bus, fake_write_reg, fake_read_reg));
    TEST_ASSERT_EQUAL_INT(9, bus.calls);
    TEST_ASSERT_FALSE(bus.operations[8].write);
    TEST_ASSERT_EQUAL_UINT8(0x26, bus.operations[8].reg);
}

static void test_lis2dh_rejects_missing_io_callbacks()
{
    TEST_ASSERT_EQUAL_INT(-EINVAL, lis2dh_configure_wake_on_motion(
                                       nullptr, fake_write_reg, fake_read_reg));
    TEST_ASSERT_EQUAL_INT(-EINVAL, lis2dh_configure_wake_on_motion(
                                       nullptr, nullptr, fake_read_reg));
}

static void test_int1_retry_immediate_after_new_edge()
{
    TEST_ASSERT_EQUAL_INT(INT1_RETRY_IMMEDIATE,
                          int1_retry_decide(7, 8, true).action);
}

static void test_int1_retry_stops_and_reports_limit()
{
    struct int1_retry_decision decision =
        int1_retry_decide(8, 8, false);

    TEST_ASSERT_EQUAL_INT(INT1_RETRY_LIMIT_REACHED, decision.action);
    TEST_ASSERT_TRUE(decision.limit_reached);
    TEST_ASSERT_EQUAL_UINT8(8, decision.next_retry_count);
}

static void test_int1_retry_advances_without_new_edge()
{
    struct int1_retry_decision decision =
        int1_retry_decide(2, 8, false);

    TEST_ASSERT_EQUAL_INT(INT1_RETRY_DELAYED, decision.action);
    TEST_ASSERT_FALSE(decision.limit_reached);
    TEST_ASSERT_EQUAL_UINT8(3, decision.next_retry_count);
}

static void test_periodic_scan_keeps_existing_stop()
{
    TEST_ASSERT_EQUAL_INT(SCAN_STOP_KEEP,
                          scan_window_stop_decide(true, true));
    TEST_ASSERT_EQUAL_INT(SCAN_STOP_RESCHEDULE,
                          scan_window_stop_decide(true, false));
    TEST_ASSERT_EQUAL_INT(SCAN_STOP_RESCHEDULE,
                          scan_window_stop_decide(false, true));
}

static void test_motion_scan_retries_busy_until_limit()
{
    TEST_ASSERT_EQUAL_INT(MOTION_SCAN_START_RETRY,
                          motion_scan_start_decide(-EBUSY, 0, 10));
    TEST_ASSERT_EQUAL_INT(MOTION_SCAN_START_RETRY,
                          motion_scan_start_decide(-EBUSY, 9, 10));
    TEST_ASSERT_EQUAL_INT(MOTION_SCAN_START_STOP,
                          motion_scan_start_decide(-EBUSY, 10, 10));
}

static void test_motion_scan_stops_on_success_or_other_error()
{
    TEST_ASSERT_EQUAL_INT(MOTION_SCAN_START_STOP,
                          motion_scan_start_decide(0, 7, 10));
    TEST_ASSERT_EQUAL_INT(MOTION_SCAN_START_STOP,
                          motion_scan_start_decide(-EIO, 7, 10));
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_decodes_status_frame_and_little_endian_values);
    RUN_TEST(test_accepts_status_frame_with_trailing_extension_data);
    RUN_TEST(test_accepts_status_frame_with_twenty_byte_payload);
    RUN_TEST(test_rejects_status_frame_with_header_only_length);
    RUN_TEST(test_rejects_matching_but_truncated_status_frame);
    RUN_TEST(test_ignores_other_manufacturer_frames);
    RUN_TEST(test_rejects_silent_ble_status_frames);
    RUN_TEST(test_rejects_out_of_range_status_fields);
    RUN_TEST(test_silent_command_does_not_change_pwm_unless_preempting_tone);
    RUN_TEST(test_only_higher_priority_status_preempts_active_status);
    RUN_TEST(test_lis2dh_clears_latches_after_register_configuration);
    RUN_TEST(test_lis2dh_stops_configuration_when_latch_clear_fails);
    RUN_TEST(test_lis2dh_stops_after_register_write_failure);
    RUN_TEST(test_lis2dh_stops_after_first_register_write_failure);
    RUN_TEST(test_lis2dh_stops_after_high_pass_filter_read_failure);
    RUN_TEST(test_lis2dh_rejects_missing_io_callbacks);
    RUN_TEST(test_int1_retry_immediate_after_new_edge);
    RUN_TEST(test_int1_retry_stops_and_reports_limit);
    RUN_TEST(test_int1_retry_advances_without_new_edge);
    RUN_TEST(test_periodic_scan_keeps_existing_stop);
    RUN_TEST(test_motion_scan_retries_busy_until_limit);
    RUN_TEST(test_motion_scan_stops_on_success_or_other_error);
    return UNITY_END();
}
