## platformio.ini

```ini
[env:nrf52_dk]
platform = nordicnrf52
board = nrf52_dk
framework = zephyr

extra_scripts =
    post:post_build_bin.py

```

## src/main.c

```c
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(template, LOG_LEVEL_INF);

static const struct gpio_dt_spec led =
    GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);

int main(void)
{
    LOG_INF("Zephyr template starting");

    if (!gpio_is_ready_dt(&led)) {
        LOG_ERR("LED GPIO device is not ready");
        return 0;
    }

    if (gpio_pin_configure_dt(&led, GPIO_OUTPUT_ACTIVE) != 0) {
        LOG_ERR("LED GPIO configuration failed");
        return 0;
    }

    while (1) {
        gpio_pin_toggle_dt(&led);
        k_sleep(K_SECONDS(1));
    }
}

```

## zephyr/CMakeLists.txt

```text
cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(zephyr_template)

target_sources(app PRIVATE ../src/main.c)

```

## zephyr/prj.conf

```
CONFIG_SERIAL=n
CONFIG_UART_CONSOLE=n

CONFIG_CONSOLE=y
CONFIG_USE_SEGGER_RTT=y
CONFIG_RTT_CONSOLE=y
CONFIG_LOG=y
CONFIG_LOG_BACKEND_RTT=y

CONFIG_NRF_APPROTECT_USE_UICR=y
CONFIG_NRF_APPROTECT_LOCK=n

```
