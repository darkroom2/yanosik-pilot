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
        self.assertIn("DEVICE_DT_GET(DT_ALIAS(accel0))", motion)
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
        failure_block = motion.split("if (!device_is_ready(accel_dev))", 1)[1]

        self.assertIn("rgb_mask = BIT(0)", failure_block)
        self.assertIn("blinks = 3U", failure_block)
        self.assertIn("trigger_status(&error_status)", failure_block)
        self.assertNotIn("rgb_mask = BIT(1)", failure_block)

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
        self.assertIn("CONFIG_SENSOR=y", prj_conf)
        self.assertIn("CONFIG_LIS2DH=y", prj_conf)
        self.assertIn("CONFIG_LIS2DH_TRIGGER_NONE=y", prj_conf)
        self.assertIn("CONFIG_PWM=y", prj_conf)
        self.assertIn("CONFIG_BT=y", prj_conf)
        self.assertIn("CONFIG_BT_BROADCASTER=y", prj_conf)
        self.assertNotIn("CONFIG_BT_PERIPHERAL=y", prj_conf)
        self.assertIn("CONFIG_BT_OBSERVER=y", prj_conf)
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

        self.assertIn("DEBOUNCE_MS", buttons)
        self.assertIn("DOUBLE_CLICK_MS", buttons)
        self.assertIn("LONG_PRESS_MS", buttons)
        self.assertIn("STATUS_QUEUE_SIZE", status_led)
        self.assertIn("BTHOME_BURST_COUNT", ble)
        self.assertIn("BT_DATA_SVC_DATA16", ble)
        self.assertIn("0x3A", ble)
        self.assertIn("0x21, 0x09", motion)
        self.assertIn("0x32, 0x18", motion)
        self.assertIn("0x33, 0x02", motion)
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

        self.assertIn("bthome_burst_packets >= BTHOME_BURST_COUNT", ble)
        bthome_handler = ble.split("static void bthome_burst_handler", 1)[1].split(
            "void ble_bthome_burst_button_event", 1
        )[0]
        self.assertIn("if (bthome_burst_packets >= BTHOME_BURST_COUNT)", bthome_handler)
        self.assertIn("bt_le_adv_stop()", bthome_handler)
        self.assertIn("K_MSEC(BTHOME_BURST_MS)", bthome_handler)

    def test_status_scan_commands_use_ring_buffer_and_burst_restart_cancels_stop(self):
        ble = (self.project / "src" / "ble_bthome.c").read_text()

        self.assertIn("STATUS_INPUT_QUEUE_SIZE", ble)
        self.assertIn("status_input_queue", ble)
        self.assertIn("status_input_enqueue", ble)
        self.assertIn("status_input_dequeue", ble)
        self.assertNotIn("pending_status_valid", ble)

        burst = ble.split("void ble_bthome_burst_button_event", 1)[1].split(
            "static bool status_ad_callback", 1
        )[0]
        self.assertIn("k_work_cancel_delayable(&bthome_burst_stop_work)", burst)

    def test_led_cycle_ends_without_unconditional_restart(self):
        status_led = (self.project / "src" / "status_led.c").read_text()
        handler = status_led.split("static void led_step_handler", 1)[1].split(
            "static void trigger_status", 1
        )[0]

        self.assertIn("bool has_next_status", handler)
        self.assertIn("active_blinks == 0U", handler)
        self.assertIn("else if (has_next_status)", handler)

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
        self.assertIn(".\\firmware\\zephyr-template\\build_upload.ps1", readme)

    def test_readme_documents_template_copy_and_flash_workflow(self):
        readme = (self.root / "README.md").read_text()

        self.assertIn("#### `firmware/zephyr-template`", readme)
        self.assertIn("uv run pio run --project-dir firmware\\zephyr-template -e nrf52_dk", readme)
        self.assertIn("firmware/zephyr-template/.pio/build/nrf52_dk/zephyr/zephyr.bin", readme)
