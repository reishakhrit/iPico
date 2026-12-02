cmake_minimum_required(VERSION 3.13)

set(PICO_BOARD pico2_w CACHE STRING "Board type")

# The TinyUSB debug level (output through our log). It must be set before `pico_sdk_init()`.
set(PROBE_TUSB_DEBUG 2 CACHE STRING "TinyUSB debug level (0..3)")
set(LOG ${PROBE_TUSB_DEBUG})

include(pico_sdk_import.cmake)

project(probe C CXX ASM)
set(CMAKE_C_STANDARD 11)

pico_sdk_init()

set(PROBE_SOURCES
    main.c
    console.c
    log.c
    iap.c
    rules.c
    ext.c
    ams.c
    bootcfg.c
    bootcfg_flash.c
    usbmode.c
    ipod_usb.c
    usb_descriptors.c
    pl2303.c
)

# All targets are the same code; they differ only in the defaults at launch.
# (they can be changed with console commands and the launch script in flash).
#   probe_uni — universal: pl2303 mode, responds (main one for experiments)
#   probe_silent — ipod, listen only; probe_respond — ipod, responds
#   probe_ident — ipod, responds and sends RequestIdentify first; probe_pl2303 — pl2303, responds
function(probe_target NAME MODE RESPOND POKE)
    add_executable(${NAME} ${PROBE_SOURCES})
    target_include_directories(${NAME} PRIVATE ${CMAKE_CURRENT_LIST_DIR})
    target_compile_definitions(${NAME} PRIVATE PROBE_MODE=${MODE} PROBE_RESPOND=${RESPOND} PROBE_POKE=${POKE}
        PROBE_NAME="${NAME}" PROBE_UART_BAUD=115200)
    target_compile_options(${NAME} PRIVATE -Wall -Wextra)
    target_link_libraries(${NAME} PRIVATE pico_stdlib hardware_uart hardware_flash tinyusb_device)
    # Stdio is not used at all: the log goes directly to UART0 from log.c.
    pico_enable_stdio_uart(${NAME} 0)
    pico_enable_stdio_usb(${NAME} 0)
    pico_set_program_name(${NAME} "iPod probe (${NAME})")
    pico_add_extra_outputs(${NAME})
endfunction()

probe_target(probe_uni     1 1 0)
probe_target(probe_silent  0 0 0)
probe_target(probe_respond 0 1 0)
probe_target(probe_ident   0 1 1)
probe_target(probe_pl2303  1 1 0)

# Bluetooth in probe_uni: LE (Apple Media Service + a log over the Nordic UART service) and Classic (A2DP → I2S audio only).
# The name over the air and in GATT is set by BT_NAME: it is "MINI iPod" everywhere, so that the iPhone does not get confused.
function(probe_bt NAME BT_NAME)
    target_sources(${NAME} PRIVATE bt.c a2dp.c audio_ring.c audio_out.c)
    target_compile_definitions(${NAME} PRIVATE PROBE_BT=1 CYW43_LWIP=0 PROBE_BT_NAME="${BT_NAME}")  # polling from the main loop, without lwIP
    target_link_libraries(${NAME} PRIVATE pico_cyw43_arch_poll pico_btstack_ble pico_btstack_classic pico_btstack_sbc_decoder
        pico_btstack_cyw43 hardware_pio hardware_dma)
    pico_generate_pio_header(${NAME} ${CMAKE_CURRENT_LIST_DIR}/i2s_out.pio)
    set(GATT_DIR ${CMAKE_CURRENT_BINARY_DIR}/gatt_${NAME})
    configure_file(${CMAKE_CURRENT_LIST_DIR}/bt_profile.gatt.in ${GATT_DIR}/bt_profile.gatt @ONLY)
    pico_btstack_make_gatt_header(${NAME} PRIVATE "${GATT_DIR}/bt_profile.gatt")
endfunction()

probe_bt(probe_uni "MINI iPod")
