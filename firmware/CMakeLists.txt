cmake_minimum_required(VERSION 3.13)

set(PICO_BOARD pico2_w CACHE STRING "Board type")

# The TinyUSB debug level (output through our log). It must be set before `pico_sdk_init()`.
set(PROBE_TUSB_DEBUG 2 CACHE STRING "TinyUSB debug level (0..3)")
set(LOG ${PROBE_TUSB_DEBUG})

include(pico_sdk_import.cmake)

project(ipico C CXX ASM)
set(CMAKE_C_STANDARD 11)

# Build switches (IPICO-130). Build 0.9 is a test build: the makeup gain (vol auto) is off. Change with -DPROBE_MAKEUP_GAIN=1.
set(PROBE_MAKEUP_GAIN 0 CACHE STRING "Makeup gain for vol auto (0 or 1)")
add_compile_definitions(PROBE_MAKEUP_GAIN=${PROBE_MAKEUP_GAIN})

# AVRCP target with absolute volume (IPICO-130): not used for the phone volume (the box steps it with AMS VolUp/VolDown),
# so it is off by default and out of the release image. Switch on with -DPROBE_AVRCP_ABSVOL=1.
set(PROBE_AVRCP_ABSVOL 0 CACHE STRING "AVRCP absolute volume (0 or 1)")
add_compile_definitions(PROBE_AVRCP_ABSVOL=${PROBE_AVRCP_ABSVOL})

pico_sdk_init()

set(PROBE_SOURCES
    main.c
    console/console.c
    console/console_boot.c
    console/console_cmds.c
    console/console_info.c
    log.c
    rec.c
    crashlog.c
    crash_rule.c
    loglevel.c
    iap/iap.c
    iap/iap_general.c
    iap/iap_packet.c
    iap/iap_send.c
    rules.c
    ext/ext.c
    ext/ext_remote.c
    ext/ext_reply.c
    ext/ext_send.c
    ams.c
    bootcfg.c
    bootcfg_flash.c
    usbmode.c
    ipod_usb.c
    usb_descriptors.c
    pl2303/pl2303.c
    pl2303/pl2303_desc.c
    pl2303/pl2303_usb.c
    pl2303/pl2303_vendor.c
    gain.c
    anomaly.c
    logline.c
    vol_ramp.c
    car_order.c
    radio_wait.c
    ancs.c
    abs_volume.c
)

# The only target is `ipico` (the release firmware, the default build: `make` with no target, IPICO-188).
# The defaults at launch (the USB mode, replies) can be changed with console commands and the launch script in flash.
function(probe_target NAME MODE RESPOND POKE)
    add_executable(${NAME} ${PROBE_SOURCES})
    target_include_directories(${NAME} PRIVATE ${CMAKE_CURRENT_LIST_DIR} ${CMAKE_CURRENT_LIST_DIR}/iap ${CMAKE_CURRENT_LIST_DIR}/console ${CMAKE_CURRENT_LIST_DIR}/ext ${CMAKE_CURRENT_LIST_DIR}/pl2303)
    target_compile_definitions(${NAME} PRIVATE PROBE_MODE=${MODE} PROBE_RESPOND=${RESPOND} PROBE_POKE=${POKE}
        PROBE_NAME="${NAME}" PROBE_UART_BAUD=115200)
    target_compile_options(${NAME} PRIVATE -Wall -Wextra)
    target_link_libraries(${NAME} PRIVATE pico_stdlib hardware_uart hardware_flash tinyusb_device)
    # Stdio is not used at all: the log goes directly to UART0 from log.c.
    pico_enable_stdio_uart(${NAME} 0)
    pico_enable_stdio_usb(${NAME} 0)
    pico_set_program_name(${NAME} "iPico")
    pico_add_extra_outputs(${NAME})
endfunction()

probe_target(ipico 1 1 0)

# AAC-LC decoder: integer decoder from FFmpeg (LGPL 2.1+, license texts in aac/ffmpeg/LICENSE.md), a trimmed-down port; see docs/aac.md
set(AAC_DIR ${CMAKE_CURRENT_LIST_DIR}/aac)
set(AAC_FF ${AAC_DIR}/ffmpeg)
add_library(ffaac STATIC
    ${AAC_DIR}/aac_dec.c ${AAC_DIR}/aac_latm.c ${AAC_DIR}/aac_shim.c
    ${AAC_FF}/libavcodec/aac/aacdec_fixed.c ${AAC_FF}/libavcodec/aac/aacdec.c ${AAC_FF}/libavcodec/aactab.c
    ${AAC_FF}/libavcodec/aac/aacdec_tab.c ${AAC_FF}/libavcodec/cbrt_data.c ${AAC_FF}/libavcodec/cbrt_tablegen_common.c
    ${AAC_FF}/libavcodec/kbdwin.c ${AAC_FF}/libavcodec/mathtables.c ${AAC_FF}/libavcodec/vlc.c
    ${AAC_FF}/libavcodec/mpeg4audio.c ${AAC_FF}/libavcodec/mpeg4audio_sample_rates.c
    ${AAC_FF}/libavutil/tx.c ${AAC_FF}/libavutil/tx_int32.c ${AAC_FF}/libavutil/fixed_dsp.c ${AAC_FF}/libavutil/mem.c
    ${AAC_FF}/libavutil/error.c ${AAC_FF}/libavutil/refstruct.c ${AAC_FF}/libavutil/reverse.c ${AAC_FF}/libavutil/log2_tab.c
    ${AAC_FF}/libavutil/mathematics.c ${AAC_FF}/libavutil/rational.c)
target_include_directories(ffaac PUBLIC ${AAC_DIR})
target_include_directories(ffaac PRIVATE ${AAC_FF})
target_compile_definitions(ffaac PRIVATE HAVE_AV_CONFIG_H USE_FIXED=1)
# int32_t in newlib on ARM is long, while FFmpeg expects int: the size is the same, so these diagnostics for the FFmpeg code are not errors.
target_compile_options(ffaac PRIVATE -w -O2 -Wno-error=incompatible-pointer-types -Wno-error=int-conversion)
target_link_libraries(ffaac PRIVATE pico_stdlib)

# Bluetooth in ipico: LE (Apple Media Service + a log over the Nordic UART service) and Classic (A2DP → I2S audio only).
# The name over the air and in GATT is set by BT_NAME: it is "MINI iPod" everywhere, so that the iPhone does not get confused.
function(probe_bt NAME BT_NAME)
    target_sources(${NAME} PRIVATE bt/bt.c bt/bt_link.c bt/bt_ams.c bt/bt_order.c bt/bt_vr.c bt/bt_nus.c a2dp/a2dp.c a2dp/a2dp_codec.c a2dp/a2dp_media.c a2dp/a2dp_trace.c a2dp/a2dp_avrcp.c
        audio_ring.c audio_out.c)
    target_include_directories(${NAME} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/a2dp ${CMAKE_CURRENT_LIST_DIR}/bt)
    target_compile_definitions(${NAME} PRIVATE PROBE_BT=1 CYW43_LWIP=0 PROBE_BT_NAME="${BT_NAME}")  # polling from the main loop, without lwIP
    target_link_libraries(${NAME} PRIVATE pico_cyw43_arch_poll pico_btstack_ble pico_btstack_classic pico_btstack_sbc_decoder
        pico_btstack_cyw43 hardware_pio hardware_dma ffaac)
    pico_generate_pio_header(${NAME} ${CMAKE_CURRENT_LIST_DIR}/i2s_out.pio)
    set(GATT_DIR ${CMAKE_CURRENT_BINARY_DIR}/gatt_${NAME})
    configure_file(${CMAKE_CURRENT_LIST_DIR}/bt/bt_profile.gatt.in ${GATT_DIR}/bt_profile.gatt @ONLY)
    pico_btstack_make_gatt_header(${NAME} PRIVATE "${GATT_DIR}/bt_profile.gatt")
endfunction()

probe_bt(ipico "MINI iPod")
