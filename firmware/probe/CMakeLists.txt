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
    ipod_usb.c
    usb_descriptors.c
)

# Two firmwares from the same code: listen only / reply to General lingo.
foreach(MODE silent respond ident)
    set(T probe_${MODE})
    add_executable(${T} ${PROBE_SOURCES})
    target_include_directories(${T} PRIVATE ${CMAKE_CURRENT_LIST_DIR})
    if(MODE STREQUAL "ident")
        target_compile_definitions(${T} PRIVATE PROBE_RESPOND=1 PROBE_POKE=1)
    elseif(MODE STREQUAL "respond")
        target_compile_definitions(${T} PRIVATE PROBE_RESPOND=1)
    else()
        target_compile_definitions(${T} PRIVATE PROBE_RESPOND=0)
    endif()
    target_compile_definitions(${T} PRIVATE PROBE_UART_BAUD=115200)
    target_compile_options(${T} PRIVATE -Wall -Wextra)
    target_link_libraries(${T} PRIVATE pico_stdlib hardware_uart tinyusb_device)
    # Stdio is not used at all: the log goes directly to UART0 from log.c.
    pico_enable_stdio_uart(${T} 0)
    pico_enable_stdio_usb(${T} 0)
    pico_set_program_name(${T} "iPod probe (${MODE})")
    pico_add_extra_outputs(${T})
endforeach()

# Mode "Y-cable BMW": the Pico is a PL2303 bridge (067B:2303), the iPod over serial iAP.
add_executable(probe_pl2303 main.c console.c log.c iap.c pl2303.c)
target_include_directories(probe_pl2303 PRIVATE ${CMAKE_CURRENT_LIST_DIR})
target_compile_definitions(probe_pl2303 PRIVATE PROBE_RESPOND=1 PROBE_PL2303=1 PROBE_UART_BAUD=115200)
target_compile_options(probe_pl2303 PRIVATE -Wall -Wextra)
target_link_libraries(probe_pl2303 PRIVATE pico_stdlib hardware_uart tinyusb_device)
pico_enable_stdio_uart(probe_pl2303 0)
pico_enable_stdio_usb(probe_pl2303 0)
pico_set_program_name(probe_pl2303 "iPod probe (pl2303)")
pico_add_extra_outputs(probe_pl2303)
