# iPod ↔ radio interface: USB and iAP1 (based on the ipod-gadget and ipod sources)

Document for the probe firmware (project stage 2). Everything below is taken from the source code of two projects by Andrew Onyshchuk:

- **ipod-gadget** (Linux kernel module that emulates an iPod over USB), commit [`ece6b7b`](https://github.com/oandrew/ipod-gadget/tree/ece6b7b0b29dacb7be0cf9f6436fc390892969e8) from 14.08.2025;
- **ipod** (a Go program that speaks iAP), commit [`3762132`](https://github.com/oandrew/ipod/tree/3762132cc9ad94c5301dddb9365a923350e0020f) from 03.01.2021.

Both are licensed under MIT ([ipod-gadget/LICENSE](https://github.com/oandrew/ipod-gadget/blob/ece6b7b0b29dacb7be0cf9f6436fc390892969e8/LICENSE), [ipod/LICENSE](https://github.com/oandrew/ipod/blob/3762132cc9ad94c5301dddb9365a923350e0020f/LICENSE)). Descriptor values and command numbers are protocol facts. If we port the code logic, we keep the copyright notice in the files, as MIT requires. The file `doc/apple.cert` from ipod-gadget (Apple certificate) is not copied.

**What is not here.** None of this has been tested on the radio Mini R60. ipod-gadget was tested on an AV receiver ([README](https://github.com/oandrew/ipod-gadget/blob/ece6b7b0b29dacb7be0cf9f6436fc390892969e8/README.md)). Confidence tags:
- **[code]** — this is how it is done in the source code;
- **[dump]** — this is how a real Apple device looks (`lsusb` dump from iPad 4/Mini 1 in the repository);
- **[hypothesis]** — my conclusion, it needs to be checked with the probe.

---

## 1. Device descriptor

Source: [`gadget/ipod.h`](https://github.com/oandrew/ipod-gadget/blob/ece6b7b0b29dacb7be0cf9f6436fc390892969e8/gadget/ipod.h), [`doc/ipod-usb-interface-real.txt`](https://github.com/oandrew/ipod-gadget/blob/ece6b7b0b29dacb7be0cf9f6436fc390892969e8/doc/ipod-usb-interface-real.txt).

| Field. | ipod-gadget [code] | Real iPad [dump] |
|---|---|---|
| bcdUSB | 0x0200 | 2.00 |
| bDeviceClass / SubClass / Protocol | 0 / 0 / 0 | 0 / 0 / 0 |
| bMaxPacketSize0 | from the hardware | 64 |
| idVendor | 0x05AC (Apple) | 0x05AC |
| idProduct | 0x1297 (iPhone 4), changed by a parameter | 0x12AB (iPad 4/Mini 1) |
| bcdDevice | 0x0310 | 4.01 |
| Lines. | Manufacturer and product fields are empty; no serial number | "Apple Inc.", "iPad", serial number |
| bNumConfigurations | 2 | 4 |
| Speed. | Full Speed (`max_speed = USB_SPEED_FULL`) | High Speed |

List of other PID Apple: [`doc/apple-usb.ids`](https://github.com/oandrew/ipod-gadget/blob/ece6b7b0b29dacb7be0cf9f6436fc390892969e8/doc/apple-usb.ids). RP2350 supports only Full Speed, and ipod-gadget also uses Full Speed. **[verified 23.11.2026]** The MINI R60 head unit enumerates the Full Speed device and selects configuration 2, but does not start the iAP dialogue and writes "cable is not supported"; Whether the cause is related to speed is not proven (see `docs/probe-results.md`).

## 2. Configurations

Source: [`gadget/ipod_gadget.c`](https://github.com/oandrew/ipod-gadget/blob/ece6b7b0b29dacb7be0cf9f6436fc390892969e8/gadget/ipod_gadget.c).

| № (bConfigurationValue) | Name | Contents [code] |
|---|---|---|
| 1 | «PTP» | Mass storage (flash drive). Stub: a real iPod has PTP/disk here. |
| 2 | "iPod interface" (real: iConfiguration = "iPod USB Interface" [dump]) | Audio by UAC1 + HID |

- Attributes of both: `0xC0` (self powered, "own power"), MaxPower 500 mA [code and dump].
- The `swap_configs` parameter swaps the configuration numbers ("if the dock sees only mass storage"); the `only_ipod` parameter keeps a single iPod configuration [code]. **[hypothesis]** The radio selects configuration 2 itself on a SET_CONFIGURATION request; In the probe log, we first look at which one.

## 3. Configuration 2: interfaces and endpoints

| Interface. | Alt | Class | Endpoints | Note |
|---|---|---|---|---|
| 0 | 0 | Audio (1) / Control (1) | no | UAC 1.00 header, input 0x0201, output 0x0101 (USB Streaming) |
| 1 | 0 | Audio / Streaming (2) | no | zero band |
| 1 | 1 | Audio / Streaming | 0x81 IN, isochronous, 192 bytes | PCM 16 bit, 2 channels, 9 frequencies: 8000 … 48000 Hz |
| 2 | 0 | HID (3), no subclass | 0x83 IN, interrupt, 64 bytes, bInterval 1 | bcdHID 1.11, one report descriptor |

Endpoint numbers: 0x81 and 0x83 in the dump; in ipod-gadget the kernel assigns the number [code, dump]. For HID, the real device has `wDescriptorLength` = 208, that is, its report descriptor is larger than the ipod-gadget one (96 bytes) [dump].

**There is no OUT endpoint for HID.** The radio passes data to the iPod with a control request SET_REPORT over endpoint zero, and the iPod replies with reports via 0x83 IN [code: `ipod_hid_setup`, `ipod_hid_recv_complete` in [`gadget/ipod_hid.c`](https://github.com/oandrew/ipod-gadget/blob/ece6b7b0b29dacb7be0cf9f6436fc390892969e8/gadget/ipod_hid.c)].

## 4. Control requests handled by ipod-gadget

Source: `ipod_hid_setup` in [`gadget/ipod_hid.c`](https://github.com/oandrew/ipod-gadget/blob/ece6b7b0b29dacb7be0cf9f6436fc390892969e8/gadget/ipod_hid.c).

| bRequest | What it does [code] |
|---|---|
| GET_DESCRIPTOR (0x06) | returns the HID report descriptor |
| GET_REPORT (0x01) | returns zeros of length wLength |
| SET_REPORT (0x09) | receives data: these are packets from the radio |
| SET_IDLE (0x0A) | replies with an empty status |
| 0x40 (Apple vendor-specific) | receives and replies with an empty response. |

The 0x40 request is intercepted by the `ipod_hid_req_match` function, so it reaches the iPod even as a device request rather than an interface request. **[hypothesis]** This is an Apple request about charging current; it is enough to answer it without an error (do not send STALL).

## 5. HID report descriptor (Full Speed, the one in effect in ipod-gadget)

Source: `ipod_hid_report` array in [`gadget/ipod.h`](https://github.com/oandrew/ipod-gadget/blob/ece6b7b0b29dacb7be0cf9f6436fc390892969e8/gadget/ipod.h). The "High Speed" variant with 21 reports is also commented out there; the file [`doc/hid_descriptor.bin`](https://github.com/oandrew/ipod-gadget/blob/ece6b7b0b29dacb7be0cf9f6436fc390892969e8/doc/hid_descriptor.bin) matches it, not the current one.

```
06 00 ff 09 01 a1 01 75 08 26 80 00 15 00 09 01
85 01 95 0c 82 02 01 09 01 85 02 95 0e 82 02 01
09 01 85 03 95 14 82 02 01 09 01 85 04 95 3f 82
02 01 09 01 85 05 95 08 92 02 01 09 01 85 06 95
0a 92 02 01 09 01 85 07 95 0e 92 02 01 09 01 85
08 95 14 92 02 01 09 01 85 09 95 3f 92 02 01 c0
```

Decoding: vendor page 0xFF00, collection "application", byte fields.

| Report ID | Length without ID | Type | Direction |
|---|---|---|---|
| 0x01 | 12 | Input | iPod → radio |
| 0x02 | 14 | Input | iPod → radio |
| 0x03 | 20 | Input | iPod → radio |
| 0x04 | 63 | Input | iPod → radio |
| 0x05 | 8 | Output | radio → iPod |
| 0x06 | 10 | Output | radio → iPod |
| 0x07 | 14 | Output | radio → iPod |
| 0x08 | 20 | Output | radio → iPod |
| 0x09 | 63 | Output | radio → iPod |

Note [code]: In the ipod program, the `DefaultReportDefs` table ([`hid/report_def.go`](https://github.com/oandrew/ipod/blob/3762132cc9ad94c5301dddb9365a923350e0020f/hid/report_def.go)) marks all nine reports as "to the radio". For short packets IDs 1–4 are chosen, but a frame longer than 62 bytes will go out as report 0x09, which the descriptor describes as Output. In the firmware, for replies to the radio we use only IDs 0x01–0x04 and split long frames into parts.

## 6. HID frame and gluing

Source: [`hid/hid.go`](https://github.com/oandrew/ipod/blob/3762132cc9ad94c5301dddb9365a923350e0020f/hid/hid.go), [`hid/report_transport.go`](https://github.com/oandrew/ipod/blob/3762132cc9ad94c5301dddb9365a923350e0020f/hid/report_transport.go).

Report: `[Report ID] [Link control] [data…]`, the data is padded with zeros to the report length.

| Link control | Meaning. |
|---|---|
| 0x00 | one report = the whole frame |
| 0x02 | The first part; more will follow. |
| 0x03 | The middle part (continuation, there will be more) |
| 0x01 | last part |

Payload of one report = report length − 1. A joined frame contains one or more iAP packets (section 7).

## 7. iAP packet

Source: [`packet.go`](https://github.com/oandrew/ipod/blob/3762132cc9ad94c5301dddb9365a923350e0020f/packet.go), [`crc.go`](https://github.com/oandrew/ipod/blob/3762132cc9ad94c5301dddb9365a923350e0020f/crc.go), [`lingo.go`](https://github.com/oandrew/ipod/blob/3762132cc9ad94c5301dddb9365a923350e0020f/lingo.go), [`cmd.go`](https://github.com/oandrew/ipod/blob/3762132cc9ad94c5301dddb9365a923350e0020f/cmd.go).

```
0x55 | LEN | LINGO | CMD | [TRANS_ID 2 bytes] | DATA | CHECKSUM
```

- `0x55` is the start of a packet.
- `LEN` is the length of the payload (LINGO + CMD + TRANS_ID + DATA). If it is more than 255: byte `0x00`, then 2 length bytes (big-endian).
- `LINGO` is a command group, 1 byte. `CMD` is 1 byte, and for Extended Remote (0x04) it is 2 bytes.
- `TRANS_ID` is a transaction number, 2 bytes, present only once transactions are enabled (see below).
- `CHECKSUM` is the sum of all bytes from LEN to the last data byte, taken with a minus sign (low byte). Check: the sum from LEN to CHECKSUM inclusive = 0.

Transactions [code, `CommandSerde.handleCmdID`]: enabled by General command 0x38 (StartIDPS), disabled by General commands 0x00 (RequestIdentify) and 0x13 (IdentifyDeviceLingoes).

Command groups (lingo) [code, `lingo.go`]:

| ID | Group | Why would we? |
|---|---|---|
| 0x00 | General | identification, name, authentication |
| 0x02 | Simple Remote | buttons |
| 0x03 | Display Remote | data for the display |
| 0x04 | Extended Remote | track names, lists, control |
| 0x0A | Digital Audio | USB digital sound (we don't need it, the sound goes to AUX) |

## 8. General lingo (0x00): commands and replies of the ipod program

Source: [`lingo-general/general.go`](https://github.com/oandrew/ipod/blob/3762132cc9ad94c5301dddb9365a923350e0020f/lingo-general/general.go) (numbers), [`lingo-general/handler.go`](https://github.com/oandrew/ipod/blob/3762132cc9ad94c5301dddb9365a923350e0020f/lingo-general/handler.go) (answers). Direction "radio → iPod": requests that the probe must handle.

| Radio request | ID | Response to ipod [code] |
|---|---|---|
| RequestIdentify | 0x00 | (this is an iPod request to the radio) |
| RequestRemoteUIMode | 0x03 | ReturnRemoteUIMode 0x04 |
| EnterRemoteUIMode | 0x05 | ACK 0x02 "wait" (300 ms), then ACK "success" |
| ExitRemoteUIMode | 0x06 | the same |
| RequestiPodName | 0x07 | ReturniPodName 0x08 |
| RequestiPodSoftwareVersion | 0x09 | ReturniPodSoftwareVersion 0x0A |
| RequestiPodSerialNum | 0x0B | ReturniPodSerialNum 0x0C |
| RequestiPodModelNum | 0x0D | ReturniPodModelNum 0x0E: 0x00111349, «MC676» (iPhone 4) |
| RequestLingoProtocolVersion | 0x0F | ReturnLingoProtocolVersion 0x10 |
| RequestTransportMaxPayloadSize | 0x11 | ReturnTransportMaxPayloadSize 0x12 |
| IdentifyDeviceLingoes | 0x13 | ACK "success"; if DeviceID ≠ 0 — GetDevAuthenticationInfo 0x14 |
| RetDevAuthenticationInfo | 0x15 | Gathers radio certificate; AckDevAuthenticationInfo 0x16; GetDevAuthenticationSignature 0x17 |
| RetDevAuthenticationSignature | 0x18 | AckDevAuthenticationStatus 0x19 "passed" (signature not checked) |
| **GetiPodAuthenticationInfo** | 0x1A | **According to the handler code, RetiPodAuthenticationInfo 0x1B (version 1.1, empty certificate), but in fact the reply is not sent:** the structure has no `MarshalBinary`, and the slice field `CertData []byte` is not serialized by `binary.Write` (an error); `Respond` silently ignores it. Result: the ipod program does not reply to 0x1A. |
| AckiPodAuthenticationInfo | 0x1C | nothing |
| **GetiPodAuthenticationSignature** | 0x1D | **RetiPodAuthenticationSignature 0x1E: returns the same challenge instead of a signature** |
| AckiPodAuthenticationStatus | 0x1F | nothing |
| GetiPodOptions | 0x24 | RetiPodOptions 0x25 = 0 |
| GetiPodPreferences | 0x29 | RetiPodPreferences 0x2A |
| SetiPodPreferences | 0x2B | ACK |
| GetUIMode / SetUIMode | 0x35 / 0x37 | RetUIMode 0x36 / ACK |
| StartIDPS | 0x38 | includes transactions; ACK |
| SetFIDTokenValues | 0x39 | RetFIDTokenValueACKs 0x3A |
| EndIDPS | 0x3B | IDPSStatus 0x3C; on "continue" — GetDevAuthenticationInfo 0x14 |
| SetEventNotification | 0x49 | remembers the mask |
| GetiPodOptionsForLingo | 0x4B | RetiPodOptionsForLingo 0x4C |
| GetEventNotification / GetSupportedEventNotification | 0x4D / 0x4F | Ret… 0x4E / 0x51 |

ACK (0x02) format [code]: `Status (1 byte), CmdID (1 byte)`; for "wait", `MaxWait (4 bytes)` is added.

### Order of dialogue (expected)

There are two identification paths, both in the code:
1. **Old flow:** the radio sends IdentifyDeviceLingoes (0x13) with a list of needed groups → ACK → authentication of the radio (0x14 ... 0x19).
2. **IDPS:** StartIDPS (0x38) → SetFIDTokenValues (0x39) → EndIDPS (0x3B) → IDPSStatus → authentication of the radio.

Then, if the radio wants to check the iPod itself: 0x1A → 0x1B → 0x1C → 0x1D → 0x1E → 0x1F.

**The main risk of gate G1.** The ipod reply to 0x1D is a stub without a real Apple signature. The ipod-gadget README states directly that it works only if the host does not check the iPod. If the Mini radio sends 0x1A/0x1D and, after the answer, goes silent or returns an error in 0x1F, then it checks authenticity. We look at exactly this in the probe log.

## 9. Notes for the firmware on TinyUSB (Pico SDK 2.3.1) [hypothesis]

- Two configurations: **verified in code** — `process_set_config` in `lib/tinyusb/src/device/usbd.c` (line 981 in SDK 2.3.1) takes `tud_descriptor_configuration_cb(cfg_num-1)`. So the descriptor with bConfigurationValue = 2 must be at index 1, and `bNumConfigurations = 2` is feasible.
- We make configuration 1 empty or with a single interface without endpoints. We do not emulate a real flash drive.
- UAC1 is not included in TinyUSB: no mention of UAC1 was found in `class/audio/*.h`; the audio class there is UAC2. Audio descriptors are sent as is, as raw bytes; interfaces 0 and 1 are taken over by our class driver (`usbd_app_driver_get_cb`); SET_INTERFACE is answered without error; no sound is transmitted.
- HID also goes through its own driver: the standard HID in TinyUSB waits for reports at the OUT endpoint or via SET_REPORT with one report ID. We need: GET_DESCRIPTOR (reports), SET_REPORT with data received into a buffer, SET_IDLE, GET_REPORT (zeros), Input reports on 0x83.
- Vendor request 0x40 – via `tud_vendor_control_xfer_cb` or in your driver; respond without STALL.
- Log: USB handlers only put bytes into the ring buffer; printing to UART0 is done from the main loop, otherwise the USB timings will drift.

## 10. What to open in the next stage (probe plan)

- Compare with the real descriptors of the iPod (not iPad) in [`doc/ipod-usb-interfaces.txt`](https://github.com/oandrew/ipod-gadget/blob/ece6b7b0b29dacb7be0cf9f6436fc390892969e8/doc/ipod-usb-interfaces.txt) — 453 lines, not yet read.
- Extended Remote (0x04): [`lingo-extremote/extremote.go`](https://github.com/oandrew/ipod/blob/3762132cc9ad94c5301dddb9365a923350e0020f/lingo-extremote/extremote.go) — track names; Needed after G1.
- Trace file format of the ipod program ([`trace/trace.go`](https://github.com/oandrew/ipod/blob/3762132cc9ad94c5301dddb9365a923350e0020f/trace/trace.go)): the probe log can be written in the same format so that the ipod program can parse it on the Mac.
