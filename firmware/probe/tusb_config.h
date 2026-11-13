// TinyUSB settings for probe: Device mode only, built-in classes turned off
// The interface is served by its own driver (ipod_usb.c).
// The debug level is set from the CMake variable LOG (see CMakeLists.txt); we do not touch it here.
#ifndef TUSB_CONFIG_H
#define TUSB_CONFIG_H

#define CFG_TUSB_RHPORT0_MODE OPT_MODE_DEVICE
#define CFG_TUD_ENDPOINT0_SIZE 64

#define CFG_TUD_CDC 0
#define CFG_TUD_MSC 0
#define CFG_TUD_HID 0
#define CFG_TUD_MIDI 0
#define CFG_TUD_AUDIO 0
#define CFG_TUD_VENDOR 0

// TinyUSB debug output — into our ring buffer, without blocking.
#define CFG_TUSB_DEBUG_PRINTF log_raw_printf

#endif
