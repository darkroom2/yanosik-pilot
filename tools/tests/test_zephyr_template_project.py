from pathlib import Path
import unittest


class ZephyrTemplateProject(unittest.TestCase):
    def setUp(self):
        self.root = Path(__file__).resolve().parents[2]
        self.project = self.root / "firmware" / "zephyr-template"

    def test_cmake_has_generic_project_name_and_template_source(self):
        cmake = (self.project / "zephyr" / "CMakeLists.txt").read_text()

        self.assertIn("project(zephyr_template)", cmake)
        self.assertIn("target_sources(app PRIVATE ../src/main.c)", cmake)
        self.assertNotIn("nrf52_ble", cmake)

    def test_application_uses_led_alias_and_rtt_logging(self):
        main = (self.project / "src" / "main.c").read_text()

        self.assertIn("LOG_MODULE_REGISTER(template, LOG_LEVEL_INF)", main)
        self.assertIn("GPIO_DT_SPEC_GET(DT_ALIAS(led_red), gpios)", main)
        self.assertIn("GPIO_DT_SPEC_GET(DT_ALIAS(led_green), gpios)", main)
        self.assertIn("GPIO_DT_SPEC_GET(DT_ALIAS(led_blue), gpios)", main)
        self.assertIn("GPIO_DT_SPEC_GET(DT_ALIAS(sw0), gpios)", main)
        self.assertIn("GPIO_DT_SPEC_GET(DT_ALIAS(sw1), gpios)", main)
        self.assertIn("board_early_init", main)
        self.assertIn("SYS_INIT(board_early_init, POST_KERNEL", main)
        self.assertIn("SYS_INIT(board_early_init, POST_KERNEL, 0);", main)
        self.assertIn("gpio_is_ready_dt(&led_r)", main)
        self.assertIn("gpio_is_ready_dt(&led_g)", main)
        self.assertIn("gpio_is_ready_dt(&led_b)", main)
        self.assertIn("gpio_is_ready_dt(&btn_plus)", main)
        self.assertIn("gpio_is_ready_dt(&btn_minus)", main)
        self.assertIn("DEVICE_DT_GET(DT_ALIAS(accel0))", main)
        self.assertIn("DEVICE_DT_GET(DT_ALIAS(buzzer_pwm))", main)
        self.assertIn("GPIO_OUTPUT_ACTIVE", main)
        self.assertIn("GPIO_OUTPUT_INACTIVE", main)
        self.assertNotIn("accel_sa0", main)
        self.assertIn("k_msleep(200)", main)
        self.assertIn("sensor_sample_fetch(dev)", main)
        self.assertIn("SENSOR_CHAN_ACCEL_XYZ", main)
        self.assertIn("sensor_value_to_double(&val[0])", main)
        self.assertIn("k_sleep(K_SECONDS(5))", main)
        self.assertNotIn("ble_", main)

    def test_accelerometer_error_blinks_red_without_green_pulse(self):
        main = (self.project / "src" / "main.c").read_text()
        accelerometer_block = main.split("if (!device_is_ready(accel_dev)) {", 1)[1]
        failure_block = accelerometer_block.split("} else {", 1)[0]

        self.assertIn("set_rgb(true, false, false)", failure_block)
        self.assertIn("set_rgb(false, false, false)", failure_block)
        self.assertNotIn("set_rgb(false, true, false)", failure_block)
        self.assertNotIn("gpio_pin_set_dt(&led_g, 1)", failure_block)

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
