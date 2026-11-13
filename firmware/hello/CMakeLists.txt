cmake_minimum_required(VERSION 3.13)

set(PICO_BOARD pico2_w CACHE STRING "Board type")
include(pico_sdk_import.cmake)

project(hello C CXX ASM)
set(CMAKE_C_STANDARD 11)

pico_sdk_init()

add_executable(hello main.c)
target_link_libraries(hello pico_stdlib)

# The log goes only to UART0 (GP0 TX, GP1 RX); the board's USB will be occupied by the radio.
pico_enable_stdio_uart(hello 1)
pico_enable_stdio_usb(hello 0)

pico_add_extra_outputs(hello)
