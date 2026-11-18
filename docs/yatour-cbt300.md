# Yatour CBT300-BMW: how it looks over USB (checked on 18.11.2026)

The adapter was bought as a ready-made "Bluetooth for BMW/Mini" solution. In the car (R60): AUX sound is present, there are no controls or track names; in iPod mode the head unit shows "Insert USB". Before returning the device to the seller, it was connected to the Mac (through the owner's hub `214b:7250`; this ID does not belong to the Yatour).

## USB descriptors (ioreg / system_profiler)
| Field. | Meaning. |
|---|---|
| VID:PID | `067b:2303` — Prolific PL2303, USB → UART |
| bcdUSB | 0x0110 (USB 1.1), Full Speed |
| bcdDevice | 0x0300 |
| Device class | 0 (by interface) |
| Lines. | Manufacturer: a chip vendor (see the USB descriptor), product "USB-Serial Controller", no serial number |
| Configurations | 1 |

The Yatour has no other USB devices. **No Apple VID and no HID interface: it does not imitate an iPod over USB.**

macOS connected the built-in driver (`com.apple.DriverKit-AppleUSBSerial`) and created the `/dev/cu.usbserial-14230` port.

## UART polling
| What was done | Speeds, baud | Result |
|---|---|---|
| Listened passively for 4 s | 19200, 57600, 9600, 38400, 115200 | no bytes |
| Sent RequestiPodName over serial iAP `FF 55 02 00 07 F7` and listened for 2 s | the same | no answer |

## Conclusions
- Fact: for the head unit, the Yatour is only a USB-serial PL2303 device. In iPod mode the head unit shows "Insert USB", so it does not count such a device as an iPod.
- Hypothesis (not verified): Yatour’s PL2303 port is for firmware updates or something of its own, not for iAP. The Yatour iPod emulator may respond only after IdentifyDeviceLingoes, or only when powered from the car; this has not been tested.
- For the project: confirms the choice of the probe path — the head unit most likely needs a real USB-HID iPod (as in ipod-gadget), not a serial port.
