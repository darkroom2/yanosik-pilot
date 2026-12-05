cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(zephyr_template)

target_sources(app PRIVATE
    ../src/main.c
    ../src/status_led.c
    ../src/buttons.c
    ../src/ble_bthome.c
    ../src/motion.c
    ../src/plt1_status.c
    ../src/status_led_logic.c
    ../src/lis2dh_init.c
)
