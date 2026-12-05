from pathlib import Path
import unittest


class ZephyrTemplateProject(unittest.TestCase):
    def setUp(self):
        self.root = Path(__file__).resolve().parents[2]
        self.project = self.root / "firmware" / "zephyr-template"

    def test_cmake_has_generic_project_name_and_template_source(self):
        cmake = (self.project / "zephyr" / "CMakeLists.txt").read_text()

        self.assertIn("project(zephyr_template)", cmake)
        self.assertIn("target_sources(app PRIVATE", cmake)
        self.assertIn("../src/main.c", cmake)
        self.assertNotIn("nrf52_ble", cmake)

    def test_cmake_registers_modular_firmware_sources(self):
        cmake = (self.project / "zephyr" / "CMakeLists.txt").read_text()

        for source in (
            "../src/status_led.c",
            "../src/buttons.c",
            "../src/ble_bthome.c",
            "../src/motion.c",
        ):
            self.assertIn(source, cmake)

    def test_subsystem_modules_exist_and_main_is_orchestration(self):
        required_files = (
            "src/pilot_events.h",
            "src/status_led.c",
            "src/status_led.h",
            "src/buttons.c",
            "src/buttons.h",
            "src/ble_bthome.c",
            "src/ble_bthome.h",
            "src/motion.c",
            "src/motion.h",
        )
        for relative_path in required_files:
            self.assertTrue((self.project / relative_path).is_file())

        main = (self.project / "src" / "main.c").read_text()
        for symbol in (
            "status_led_init",
            "buttons_init",
            "ble_bthome_init",
            "motion_init",
        ):
            self.assertIn(symbol, main)
        for symbol in (
            "btn_debounce_handler",
            "led_step_handler",
            "bthome_burst_handler",
            "init_lis2dh_interrupt",
        ):
            self.assertNotIn(symbol, main)

    def test_application_uses_led_alias_and_rtt_logging(self):
        main = (self.project / "src" / "main.c").read_text()
        status_led = (self.project / "src" / "status_led.c").read_text()
        buttons = (self.project / "src" / "buttons.c").read_text()
        motion = (self.project / "src" / "motion.c").read_text()

        self.assertIn("LOG_MODULE_REGISTER(pilot, LOG_LEVEL_INF)", main)
        self.assertIn("GPIO_DT_SPEC_GET(DT_ALIAS(led_red), gpios)", status_led)
        self.assertIn("GPIO_DT_SPEC_GET(DT_ALIAS(led_green), gpios)", status_led)
        self.assertIn("GPIO_DT_SPEC_GET(DT_ALIAS(led_blue), gpios)", status_led)
        self.assertIn("GPIO_DT_SPEC_GET(DT_ALIAS(sw0), gpios)", buttons)
        self.assertIn("GPIO_DT_SPEC_GET(DT_ALIAS(sw1), gpios)", buttons)
        self.assertIn("board_early_init", main)
        self.assertIn("SYS_INIT(board_early_init, POST_KERNEL", main)
        self.assertIn("SYS_INIT(board_early_init, POST_KERNEL, 0);", main)
        self.assertIn("gpio_is_ready_dt(&led_r)", status_led)
        self.assertIn("gpio_is_ready_dt(&led_g)", status_led)
        self.assertIn("gpio_is_ready_dt(&led_b)", status_led)
        self.assertIn("gpio_is_ready_dt(&btn_plus)", buttons)
        self.assertIn("gpio_is_ready_dt(&btn_minus)", buttons)
        self.assertIn("DEVICE_DT_GET(DT_ALIAS(buzzer_pwm))", status_led)
        self.assertIn("GPIO_OUTPUT_ACTIVE", main)
        self.assertIn("GPIO_OUTPUT_INACTIVE", status_led)
        self.assertNotIn("accel_sa0", main)
        self.assertIn("k_msleep(200)", main)
        self.assertIn("I2C_DT_SPEC_GET(DT_ALIAS(accel0))", motion)
        self.assertIn("init_lis2dh_interrupt", motion)
        self.assertIn("k_sleep(K_FOREVER)", main)
        self.assertIn("bt_enable(NULL)", main)
        self.assertNotIn("#if defined(CONFIG_BT)", main)

    def test_accelerometer_error_blinks_red_without_green_pulse(self):
        motion = (self.project / "src" / "motion.c").read_text()
        failure_block = motion.split("struct status_cmd error_status", 1)[1].split(
            "return -ENODEV;", 1
        )[0]

        self.assertIn("rgb_mask = BIT(0)", failure_block)
        self.assertIn("blinks = 3U", failure_block)
        self.assertIn("trigger_status(&error_status)", failure_block)
        self.assertNotIn("rgb_mask = BIT(1)", failure_block)

    def test_valid_plt1_status_is_logged_and_queued(self):
        ble_bthome = (self.project / "src" / "ble_bthome.c").read_text()
        callback = ble_bthome.split(
            "static bool status_ad_callback",
            1,
        )[1].split(
            "static void device_found",
            1,
        )[0]

        self.assertIn("PLT1_STATUS_INVALID", callback)
        self.assertIn(
            'LOG_WRN("Rejected invalid Home Assistant status frame")',
            callback,
        )
        self.assertIn("status_input_enqueue(&cmd)", callback)
        self.assertIn(
            'LOG_INF("Accepted Home Assistant status frame")',
            callback,
        )
        self.assertIn(
            'LOG_WRN("Status input queue full; frame dropped")',
            callback,
        )
        self.assertIn("k_work_submit(&status_work)", callback)

    def test_configuration_enables_rtt_and_disables_uart_console(self):
        prj_conf = (self.project / "zephyr" / "prj.conf").read_text()

        self.assertIn("CONFIG_SERIAL=n", prj_conf)
        self.assertIn("CONFIG_UART_CONSOLE=n", prj_conf)
        self.assertIn("CONFIG_USE_SEGGER_RTT=y", prj_conf)
        self.assertIn("CONFIG_RTT_CONSOLE=y", prj_conf)
        self.assertIn("CONFIG_LOG_BACKEND_RTT=y", prj_conf)
        self.assertIn("CONFIG_CBPRINTF_FP_SUPPORT=y", prj_conf)
        self.assertIn("CONFIG_NRF_APPROTECT_USE_UICR=y", prj_conf)
        self.assertIn("CONFIG_NRF_APPROTECT_LOCK=n", prj_conf)

    def test_configuration_enables_pilot_hardware_and_power_management(self):
        prj_conf = (self.project / "zephyr" / "prj.conf").read_text()

        self.assertIn("CONFIG_PM=y", prj_conf)
        self.assertIn("CONFIG_PM_DEVICE=y", prj_conf)
        self.assertIn("CONFIG_GPIO=y", prj_conf)
        self.assertIn("CONFIG_CONSOLE=y", prj_conf)
        self.assertIn("CONFIG_I2C=y", prj_conf)
        self.assertNotIn("CONFIG_SENSOR=y", prj_conf)
        self.assertNotIn("CONFIG_LIS2DH=y", prj_conf)
        self.assertNotIn("CONFIG_LIS2DH_TRIGGER_NONE=y", prj_conf)
        self.assertIn("CONFIG_PWM=y", prj_conf)
        self.assertIn("CONFIG_BT=y", prj_conf)
        self.assertIn("CONFIG_BT_BROADCASTER=y", prj_conf)
        self.assertNotIn("CONFIG_BT_PERIPHERAL=y", prj_conf)
        self.assertIn("CONFIG_BT_OBSERVER=y", prj_conf)
        self.assertIn("CONFIG_BT_PRIVACY=n", prj_conf)
        self.assertIn('CONFIG_BT_DEVICE_NAME="nRF52_Pilot"', prj_conf)
        self.assertNotIn("CONFIG_LIS2DH_TRIGGER_GLOBAL_THREAD=y", prj_conf)
        self.assertIn("CONFIG_LOG_BUFFER_SIZE=2048", prj_conf)
        self.assertNotIn("CONFIG_PM_DEVICE_RUNTIME=y", prj_conf)
        self.assertNotIn("CONFIG_BOARD_ENABLE_DCDC=y", prj_conf)
        self.assertNotIn("CONFIG_CLOCK_CONTROL_NRF_K32SRC_XTAL=y", prj_conf)
        self.assertNotIn("CONFIG_CLOCK_CONTROL_NRF_K32SRC_50PPM=y", prj_conf)

    def test_device_tree_overlay_defines_pilot_peripherals(self):
        overlay = self.project / "zephyr" / "app.overlay"

        self.assertTrue(overlay.is_file())
        text = overlay.read_text()
        self.assertIn("led-red = &led_r", text)
        self.assertIn("led-green = &led_g", text)
        self.assertIn("led-blue = &led_b", text)
        self.assertIn("gpio-leds", text)
        self.assertIn("gpio-keys", text)
        self.assertIn("bias-pull-up", text)
        self.assertNotIn("accel-sa0-gpios", text)
        self.assertIn("nordic,invert;", text)
        self.assertIn("led_r: led-r", text)
        self.assertIn("led_g: led-g", text)
        self.assertIn("led_b: led-b", text)
        self.assertIn("button_plus: button-plus", text)
        self.assertIn("button_minus: button-minus", text)
        self.assertNotIn("&spi1 {", text)
        self.assertIn("lis2dh:", text)
        self.assertIn("lis2dh@19", text)
        self.assertIn("reg = <0x19>", text)
        self.assertIn("accel-cs-gpios", text)
        self.assertIn("&pwm0", text)
        self.assertIn("NRF_PSEL(PWM_OUT0, 0, 5)", text)
        self.assertIn("NRF_PSEL(PWM_OUT1, 0, 6)", text)
        self.assertIn("NRF_PSEL(TWIM_SDA, 0, 11)", text)
        self.assertIn("NRF_PSEL(TWIM_SCL, 0, 12)", text)

    def test_project_keeps_post_build_bin_workflow(self):
        platformio = (self.project / "platformio.ini").read_text()

        self.assertIn("framework = zephyr", platformio)
        self.assertIn("post:post_build_bin.py", platformio)
        self.assertTrue((self.project / "post_build_bin.py").is_file())

    def test_application_implements_button_pwm_and_accel_interaction(self):
        buttons = (self.project / "src" / "buttons.c").read_text()
        status_led = (self.project / "src" / "status_led.c").read_text()
        ble = (self.project / "src" / "ble_bthome.c").read_text()
        motion = (self.project / "src" / "motion.c").read_text()
        lis2dh_init = (self.project / "src" / "lis2dh_init.c").read_text()

        self.assertIn("DEBOUNCE_MS", buttons)
        self.assertIn("DOUBLE_CLICK_MS", buttons)
        self.assertIn("LONG_PRESS_MS", buttons)
        self.assertIn("STATUS_QUEUE_SIZE", status_led)
        self.assertIn("BTHOME_BURST_COUNT", ble)
        self.assertIn("BT_DATA_SVC_DATA16", ble)
        self.assertIn("0x3A", ble)
        self.assertIn("lis2dh_configure_wake_on_motion", motion)
        self.assertIn("{0x21, 0x09}", lis2dh_init)
        self.assertIn("{0x32, 0x18}", lis2dh_init)
        self.assertIn("{0x33, 0x02}", lis2dh_init)
        self.assertIn("MOTION_SCAN_COOLDOWN_MS", motion)
        self.assertIn("BT_LE_ADV_PARAM", ble)
        self.assertIn("GPIO_INT_EDGE_BOTH", buttons)
        self.assertIn("K_MSEC(DEBOUNCE_MS)", buttons)
        self.assertIn("K_MSEC(DOUBLE_CLICK_MS)", buttons)
        self.assertIn("K_MSEC(LONG_PRESS_MS)", buttons)
        self.assertIn("BTN_EVT_SINGLE", (self.project / "src" / "pilot_events.h").read_text())
        self.assertIn("BTN_EVT_DOUBLE", (self.project / "src" / "pilot_events.h").read_text())
        self.assertIn("BTN_EVT_LONG", (self.project / "src" / "pilot_events.h").read_text())
        self.assertIn("status_enqueue", status_led)
        self.assertIn("status_dequeue", status_led)
        self.assertIn("trigger_status", status_led)
        self.assertIn("pwm_set(pwm_dev, PWM_CHANNEL, 0U, 0U,", status_led)
        self.assertIn("k_work_init_delayable(&beep_stop_work", status_led)
        self.assertIn("k_work_init_delayable(&led_step_work", status_led)
        self.assertIn("struct status_cmd", (self.project / "src" / "pilot_events.h").read_text())
        self.assertIn("PRIO_HIGH", (self.project / "src" / "pilot_events.h").read_text())

    def test_application_uses_thread_safe_status_queue_and_shared_button_fsm(self):
        status_led = (self.project / "src" / "status_led.c").read_text()
        buttons = (self.project / "src" / "buttons.c").read_text()

        self.assertIn("struct k_spinlock status_lock;", status_led)
        self.assertIn("k_spin_lock(&status_lock", status_led)
        self.assertIn("k_spin_unlock(&status_lock", status_led)
        self.assertIn("btn_debounce_handler", buttons)
        self.assertNotIn("plus_debounce_handler", buttons)
        self.assertNotIn("minus_debounce_handler", buttons)

    def test_bthome_burst_advertises_all_packets_before_stopping(self):
        ble = (self.project / "src" / "ble_bthome.c").read_text()

        bthome_handler = ble.split("static void bthome_burst_handler", 1)[1].split(
            "void ble_bthome_burst_button_event", 1
        )[0]
        self.assertIn("packets >= request.repeat_count", bthome_handler)
        self.assertIn("stop_advertising_locked()", bthome_handler)
        self.assertIn("K_MSEC(interval_ms)", bthome_handler)

        self.assertIn("build_bthome_ad", bthome_handler)
        ble_source = ble
        self.assertIn("svc_data[4] = request->packet_id", ble_source)
        self.assertIn("0x3A", ble_source)
        self.assertIn("request->payload.button.plus ? button_event : 0x00U", ble_source)
        self.assertIn("request->payload.button.plus ? 0x00U : button_event", ble_source)
        self.assertIn("BT_LE_ADV_OPT_USE_IDENTITY", bthome_handler)
        self.assertIn("bthome_packet_id++", ble)

        self.assertIn("svc_data_len = 7U", ble)
        self.assertIn("svc_data_len = 9U", ble)
        self.assertIn("ad[1].data_len = svc_data_len", ble)
        self.assertNotIn("Legacy button layout", ble)
        self.assertNotIn("ble_bthome_burst_accelerometer_event", ble)

    def test_status_scan_commands_use_ring_buffer_and_burst_restart_cancels_stop(self):
        ble = (self.project / "src" / "ble_bthome.c").read_text()

        self.assertIn("STATUS_INPUT_QUEUE_SIZE", ble)
        self.assertIn("status_input_queue", ble)
        self.assertIn("status_input_enqueue", ble)
        self.assertIn("status_input_dequeue", ble)
        self.assertNotIn("pending_status_valid", ble)

        burst = ble.split("static void start_burst", 1)[1].split(
            "static bool status_ad_callback", 1
        )[0]
        self.assertIn("k_work_cancel_delayable(&bthome_burst_stop_work)", burst)
        self.assertIn("k_work_cancel_delayable(&scan_stop_work)", burst)
        self.assertIn("K_MUTEX_DEFINE(radio_mutex)", ble)

    def test_led_cycle_ends_without_unconditional_restart(self):
        status_led = (self.project / "src" / "status_led.c").read_text()
        handler = status_led.split("static void led_step_handler", 1)[1].split(
            "static void trigger_status", 1
        )[0]

        self.assertIn("bool has_next_status", handler)
        self.assertIn("active_blinks == 0U", handler)
        self.assertIn("else if (has_next_status)", handler)
        self.assertNotIn("stop_pwm();\n    set_rgb(false, false, false)", handler)

    def test_status_frame_callback_uses_shared_decoder(self):
        ble = (self.project / "src" / "ble_bthome.c").read_text()

        self.assertIn("plt1_status_decode(data->data, data->data_len, &cmd)", ble)
        self.assertIn("PLT1_STATUS_NOT_MATCHED", ble)
        self.assertIn("PLT1_STATUS_INVALID", ble)

    def test_accel_int1_keeps_no_dts_pull_configuration(self):
        overlay = (self.project / "zephyr" / "app.overlay").read_text()
        motion = (self.project / "src" / "motion.c").read_text()

        self.assertIn("accel-int1-gpios = <&gpio0 3 GPIO_ACTIVE_HIGH>", overlay)
        int1_property = overlay.split("accel-int1-gpios", 1)[1].split(";", 1)[0]
        self.assertNotIn("GPIO_PULL_", int1_property)
        self.assertNotIn("GPIO_PULL_UP", motion)
        self.assertNotIn("GPIO_PULL_DOWN", motion)

    def test_radio_burst_and_scan_state_are_serialized(self):
        ble = (self.project / "src" / "ble_bthome.c").read_text()

        self.assertIn("K_MUTEX_DEFINE(radio_mutex);", ble)
        self.assertIn("burst_active", ble)
        self.assertIn("scan_active", ble)
        self.assertIn("adv_active", ble)
        for handler in (
            "bthome_burst_handler",
            "bthome_burst_stop_handler",
            "scan_stop_handler",
            "scan_window_handler",
            "start_burst",
        ):
            body = ble.split("static void " + handler, 1)[1]
            body = body.split("\n}\n", 1)[0]
            self.assertIn("k_mutex_lock(&radio_mutex, K_FOREVER)", body)

    def test_radio_burst_state_uses_generation_and_mutex(self):
        ble = (self.project / "src" / "ble_bthome.c").read_text()

        for name in (
            "struct bthome_burst_request",
            "bthome_burst_request",
            "bthome_packet_id",
            "bthome_burst_generation",
        ):
            self.assertIn(name, ble)
        self.assertIn("bthome_packet_id++", ble)
        self.assertIn("bthome_burst_generation++", ble)
        self.assertIn("k_mutex_lock(&radio_mutex, K_FOREVER)", ble)

    def test_status_scan_retries_busy_with_short_interval(self):
        ble = (self.project / "src" / "ble_bthome.c").read_text()

        self.assertIn("STATUS_SCAN_RETRY_MS", ble)
        self.assertIn("ret == -EBUSY", ble)
        self.assertIn("K_MSEC(STATUS_SCAN_RETRY_MS)", ble)
        self.assertIn("STATUS_SCAN_INTERVAL", ble)

    def test_status_scan_start_and_motion_extension_are_mutex_serialized(self):
        ble = (self.project / "src" / "ble_bthome.c").read_text()

        self.assertIn("static int start_status_scan_locked(void)", ble)
        self.assertIn("bt_le_scan_start(&scan_param, device_found)", ble)
        self.assertIn("stop_status_scan_locked()", ble)
        motion_scan = ble.split(
            "void ble_bthome_start_status_scan_from_motion", 1
        )[1].split("\n}", 1)[0]
        self.assertIn("k_mutex_lock(&radio_mutex, K_FOREVER)", motion_scan)
        self.assertIn("start_status_scan_locked()", motion_scan)

    def test_burst_radio_stop_retries_are_fast_and_bounded(self):
        ble = (self.project / "src" / "ble_bthome.c").read_text()

        self.assertIn("#define BURST_RADIO_RETRY_MS 15U", ble)
        self.assertIn("#define RADIO_STOP_RETRY_LIMIT 5U", ble)
        burst_handler = ble.split(
            "static void bthome_burst_handler", 1
        )[1].split("\n}\n", 1)[0]
        burst_stop_handler = ble.split(
            "static void bthome_burst_stop_handler", 1
        )[1].split("\n}\n", 1)[0]
        scan_stop_handler = ble.split(
            "static void scan_stop_handler", 1
        )[1].split("\n}\n", 1)[0]

        self.assertIn("radio_stop_retry_exhausted", burst_handler)
        self.assertIn("K_MSEC(BURST_RADIO_RETRY_MS)", burst_handler)
        self.assertIn("radio_stop_retry_exhausted", burst_stop_handler)
        self.assertIn("K_MSEC(BURST_RADIO_RETRY_MS)", burst_stop_handler)
        self.assertIn("radio_stop_retry_exhausted", scan_stop_handler)
        self.assertIn("scan_active = false", scan_stop_handler)
        self.assertIn("scan_state_uncertain", ble)
        self.assertIn("adv_state_uncertain", ble)
        self.assertIn("if (!scan_active && !scan_state_uncertain)", ble)
        self.assertIn("if (!adv_active && !adv_state_uncertain)", ble)

    def test_scan_window_preserves_existing_stop_and_motion_extends_it(self):
        ble = (self.project / "src" / "ble_bthome.c").read_text()
        scan_window = ble.split(
            "static void scan_window_handler", 1
        )[1].split("\n}\n", 1)[0]
        motion_scan = ble.split(
            "void ble_bthome_start_status_scan_from_motion", 1
        )[1].split("\n}\n", 1)[0]

        self.assertIn("scan_stop_scheduled", ble)
        self.assertIn("scan_was_active", scan_window)
        self.assertIn("scan_window_stop_decide", scan_window)
        self.assertIn("SCAN_STOP_RESCHEDULE", scan_window)
        self.assertIn("schedule_scan_stop_locked(STATUS_SCAN_MS)", scan_window)
        self.assertIn("schedule_scan_stop_locked(STATUS_SCAN_MS)", motion_scan)

    def test_int1_retries_stop_after_a_bounded_count_until_next_edge(self):
        motion = (self.project / "src" / "motion.c").read_text()
        handler = motion.split(
            "static void accel_int1_handler", 1
        )[1].split("\n}\n", 1)[0]
        isr = motion.split(
            "static void accel_int1_isr", 1
        )[1].split("\n}\n", 1)[0]

        self.assertIn("#define INT1_RETRY_LIMIT 8U", motion)
        self.assertIn("schedule_int1_retry", handler)
        self.assertIn("schedule_int1_retry", motion.split(
            "static void retry_int1_if_asserted", 1
        )[1].split("\n}\n", 1)[0])
        self.assertIn("int1_edge_generation++", isr)
        self.assertIn("LOG_WRN", motion)
        self.assertIn("int1_edge_generation", motion)
        self.assertIn("int1_edge_generation != captured_generation", motion)
        self.assertIn("k_work_reschedule(&accel_int1_work, K_NO_WAIT)", motion)
        self.assertIn(
            "uint32_t handler_generation = int1_edge_generation", handler
        )
        self.assertIn("retry_int1_if_asserted(handler_generation)", handler)

    def test_main_checks_chip_select_gpio_readiness_before_motion_init(self):
        main = (self.project / "src" / "main.c").read_text()

        self.assertIn(
            "if (!accel_cs_ready || !gpio_is_ready_dt(&accel_cs))", main
        )

    def test_status_priority_does_not_preempt_equal_priority(self):
        status_led = (self.project / "src" / "status_led.c").read_text()
        trigger_status = status_led.split("void trigger_status", 1)[1].split(
            "int status_led_init", 1
        )[0]

        self.assertIn("!active_status_present || cancel_active", trigger_status)
        self.assertIn("status_command_preempts_active", trigger_status)
        self.assertIn("active_status_present", status_led)

    def test_pwm_and_status_queue_error_paths_are_diagnosed(self):
        status_led = (self.project / "src" / "status_led.c").read_text()
        play_beep = status_led.split("static void play_beep", 1)[1].split(
            "static bool status_dequeue", 1
        )[0]
        trigger_status = status_led.split("void trigger_status", 1)[1].split(
            "int status_led_init", 1
        )[0]

        self.assertIn("int ret =", play_beep)
        self.assertIn('LOG_ERR("PWM setup failed:', play_beep)
        self.assertIn("stop_pwm()", play_beep)
        self.assertIn("Status queue full", trigger_status)

    def test_status_led_initializes_work_before_gpio_failure_checks(self):
        status_led = (self.project / "src" / "status_led.c").read_text()
        init = status_led.split("int status_led_init", 1)[1]
        work_init = init.find("k_work_init_delayable(&beep_stop_work")
        gpio_check = init.find("if (!gpio_is_ready_dt(&led_r)")

        self.assertGreaterEqual(work_init, 0)
        self.assertGreaterEqual(gpio_check, 0)
        self.assertLess(work_init, gpio_check)

    def test_configuration_uses_broadcaster_observer_without_peripheral(self):
        prj_conf = (self.project / "zephyr" / "prj.conf").read_text()

        self.assertIn("CONFIG_BT_BROADCASTER=y", prj_conf)
        self.assertIn("CONFIG_BT_OBSERVER=y", prj_conf)
        self.assertNotIn("CONFIG_BT_PERIPHERAL=y", prj_conf)

    def test_project_has_build_upload_script(self):
        script = (self.project / "build_upload.ps1").read_text()
        readme = (self.root / "README.md").read_text()

        self.assertIn('192.168.1.122', script)
        self.assertIn("set_swd?cmd=init", script)
        self.assertIn("set_swd?cmd=erase_all", script)
        self.assertIn("flash_file_direct", script)
        self.assertIn("set_swd?cmd=set_reset", script)
        self.assertIn("uv run python tools/read_rtt_logs.py --host $BaseUrl", script)
        self.assertIn("=== $Title ===", script)
        self.assertIn("ESP32:", script)
        self.assertIn("zephyr.bin", script)
        self.assertIn("Get-FirmwareEnvironments", script)
        self.assertIn("EnvironmentName", script)
        self.assertIn("Dostepne buildy:", script)
        self.assertIn(".\\firmware\\zephyr-template\\build_upload.ps1", readme)

    def test_readme_documents_template_copy_and_flash_workflow(self):
        readme = (self.root / "README.md").read_text()

        self.assertIn("#### `firmware/zephyr-template`", readme)
        self.assertIn("uv run pio run --project-dir firmware\\zephyr-template -e nrf52_dk", readme)
        self.assertIn("firmware/zephyr-template/.pio/build/nrf52_dk/zephyr/zephyr.bin", readme)
