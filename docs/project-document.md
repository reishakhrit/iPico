# Project: iPod active controller for Mini Countryman R60

Nov 11, 2026 · @Rodion

## Purpose and requirements

The box replaces the stock BMW Y-cable: it plugs into the USB and AUX sockets of the R60 and gives the radio track names, steering-wheel control and normal sound from the phone.

**Mandatory**

- Track names on the radio display.
- Next, Prev and Play/Pause from the steering wheel and from the head unit itself.
- Good sound through AUX: an analog output from a DAC that we choose ourselves, not the phone's DAC.
- Works with both the iPhone 13 (Lightning) and the iPhone 17 (USB-C) without changing the box.
- Power only from the car's USB socket, without intervening in the wiring.

**Preferably.**

- Music starts by itself after the ignition is switched on and the phone is connected.

**Not doing**

- USB flash drive and old iPod.
- Search for the original Y-cable: the owner checked that it cannot be bought.
- Interfaces via a CD changer (other vendors' products): expensive, not confirmed for R60.

## Background facts

The project rests on these facts. Lines taken from search results without opening the page are marked with "medium" or "low" confidence.

| Fact. | Basis | Confidence. |
| --- | --- | --- |
| The BMW Y-cable splits the 30-pin into USB (control, track lists) and 3,5 mm AUX (analog sound); the iPod itself plays and decodes. | [BMW ST703 training document](https://ia801005.us.archive.org/11/items/BMWTechnicalTrainingDocuments/ST703%20March%202007%20Updates/02_USB-Audio%2520Interface.pdf) and forums | medium |
| On the car side, the USB socket has the GND, D+, D− and VCC lines. | the same BMW document | medium |
| 30-pin pinout: GND — 1, 2, 15, 16; Tx — 12, Rx — 13; 3,3 V — 18; USB 5 V — 23; D+ and D− — 25 and 27; audio: 2 common, 3 right, 4 left | [BMWPyPod](https://www.github.com/00b/BMWPyPod-CircuitPython) (page open) and [a repair guide](https://www.ifixit.com/Document/QfgFUmiicIKjPLAE) | High for audio and power, medium for 25 and 27 |
| With an ordinary iPhone cable (13 and 17), the radio switches to iPod mode but shows "unsupported cable" | owner's observation | high |
| CBT300-BMW (label on the housing: Yatour; seller: an online shop): AUX sound is present; no controls and no names; in iPod mode "Insert USB" | owner's observation | high |
| In the purchased "original" Y-cables, the board has only 2 USB power contacts and 3 audio contacts, with no data lines, so the radio does not see a USB device | opening by the owner | high |
| The radio talks to the iPod over USB-HID using the iAP1 protocol (configuration 2, "iPod USB interface") | descriptions in [a blog post (link removed)] and [ipod-gadget](https://github.com/oandrew/ipod-gadget); not confirmed for the R60 | medium; for R60, low |
| Review of a BMW Lightning Y-cable: it works with the iPod interface of cars from before the CarPlay era; the buyer used it for a Mini Countryman 2009 | listing (link removed) | low |

## Why "phone on USB in the box" was rejected

Such a box must pass the iPhone accessory test (MFi), and it requires an Apple authentication chip and a closed iAP2 specification. Without an Apple license, they cannot be obtained. This is a conclusion drawn from the sources below, not a direct statement by Apple.

- In this scheme, the box would be a USB host for the phone, talk to it over iAP2, pass authentication, take the sound and metadata, and at the same time be a USB "iPod" for the radio.
- The MFi- chip in the cable itself certifies the cable, not the box at its other end. A hub does not solve this problem: the phone has one port, and it cannot be a device for the radio and a host for the DAC at the same time.
- The iAP2 specification (Release R44) is available only under NDA, as described on the [library page](https://github.com/sparkfun/SparkFun_Apple_Accessory_Arduino_Library). The library itself for ESP32 comes without source code, there is nothing about the authentication chip on the page.
- The [ipod-gadget](https://github.com/oandrew/ipod-gadget) project notes that the iPod usually checks the host itself: authentication goes toward the accessory.
- A theoretical bypass, extracting the authentication chip from a donor MFi accessory, is technically and legally questionable; we do not include it in the project.

**Decision:** the phone connects to the box over Bluetooth. Then MFi is not needed, and the box stays independent of the phone's connector.

## Architecture of the box

&#91;embedded content: architecture · 3 blocks in the box, 2 outputs to the head unit\]

The sound comes as a digital stream over Bluetooth, the box's DAC turns it into an analog signal for AUX, and the iPod emulator translates track names and commands between AVRCP and the protocol the radio understands. The box takes 5 V power from the USB socket.

## Choosing a platform

For the first version we take the Raspberry Pi Pico 2 W: one microcontroller has USB-device mode and classic Bluetooth, and the start is instant. Pi Zero 2 W remains the spare option; a retailer does not have it in stock. First we check that the Pico "gets along" with the car (stage 2); we add the DAC and Bluetooth only after that.

| Option | Pros | Cons | Work. |
| --- | --- | --- | --- |
| A. Raspberry Pi Zero 2 W + I2S DAC (fallback) | Classic Bluetooth and USB-gadget on one board; there is [ipod-gadget](https://github.com/oandrew/ipod-gadget) (tested on a Raspberry Pi Zero and an AV receiver, not on a Mini) | Not in stock at a retailer on 13.11.2026; a long boot at each ignition switch-on (estimated, not measured); the SD card must be protected from sudden power loss | Medium: configuration, iAP extension for names and lists |
| B. Raspberry Pi Pico 2 W + I2S DAC (main) | with pin header, in stock at a retailer on 13.11.2026; The CYW43439 radio chip provides [Bluetooth Classic and LE](https://www.raspberrypi.com/news/new-functionality-bluetooth-for-pico-w/); there is a [project of an A2DP receiver with I2S output](https://github.com/lefucjusz/pico-w-a2dp-sink) (for Pico W); Instant start, low consumption | We write the iPod emulation in C ourselves, porting the logic of the [ipod](https://github.com/oandrew/ipod) program (Go); track names over AVRCP on the Pico are not confirmed; the board's USB is busy with the radio, so debugging is done over UART | High: iAP stack, firmware, board |
| C. Ready-made Tune2Air WMA1000 + homemade 30-pin cable with data lines | No code; on two sellers' websites the product is listed as "In Stock" (links removed) | The behavior cannot be changed; power and the accessory identifier are not checked; delivery to the country of use is not stated in the description | Low: cable soldering |

## Electrics and sound

The box takes 5 V from the car's USB socket and outputs line-level sound to AUX through its own DAC.

- **Power.** The BMW document on head units states a USB output limit of 500 mA ([BMW SIB, page from the search results](https://bmwtechinfo.bmwgroup.com/sib_attachments/B65%2009%2016%20Head%20unit%20overview_2_2019.pdf)). For R60 this is not checked, so we plan for a consumption of no more than 200 mA (our margin).
- **Cold start.** The power disappears with the ignition, so the box is re-started each time. Start time affects the choice of platform.
- **Audio.** DAC with output to a 3,5 mm plug (L, R, common). The output level is fixed; the volume is controlled by the car. There will be two volume controls, as with the stock Y-cable (as forum posts say): it is better to keep the volume high on the phone, but without distortion, and to change it in the car. It's a working hypothesis that needs to be tested on a prototype.
- **Interference.** The common ground of USB and AUX may cause background noise. We add a ground-loop isolator on the AUX line only if the noise is heard on the prototype.
- **Connectors on the car side.** Two short cables from the box: a USB-A plug and a 3,5 mm plug, as on the stock Y-cable.

## Acceptance stages and criteria

Five main stages and a sixth optional one; the main stages have gates: we move to the next stage only when the gate condition is met.

1. **Specification without hardware.** Gather from open sources how the radio talks to the iPod: which transport (USB-HID or UART) and which command groups are needed for names and buttons. Result: interface document. **Gate G0:** the R60 transport is confirmed by sources. If not, stage 2 is mandatory.
2. **Radio probe on Pico 2 W (the first step with hardware; the DAC and Bluetooth come after it).** The only reliable way to learn what this radio expects is to see what it asks. Pico 2 W in USB device mode presents itself to the radio as an iPod and only records the requests. The phone is not needed, nothing changes in the car: it is the same USB socket as for any device. Result: a log of the radio's requests (output by UART to a laptop, because the board's USB is occupied by the radio). **Gate G1:** the radio starts the dialogue and does not reject the device. If the radio requires iPod authentication, the project stops and option C remains.
3. **Board and software project.** Platform selection based on the G1 result; schematic, component list, software modules: iAP USB emulator, AVRCP Bluetooth bridge, audio path. **Gate G2:** the owner approves the project.
4. **Prototype on the bench.** Bluetooth (A2DP and AVRCP) and the PCM5102 DAC are added to the prototype. The radio connects to the prototype: names, buttons, sound. **Gate G3:** the criteria below are met.
5. **Installation in the car and operation.** Check the cold start at each ignition switch-on during normal trips.
6. **AAC (optional, after stage 5).** Bluetooth sound with iPhone in the AAC codec instead of SBC. In BTstack there is parsing of AAC parameters during negotiation, but there is no decoder: you need to declare the AAC receive endpoint, unpack the stream (LATM), and connect an open decoder (for example, Helix AAC or faad2), and check that the Pico keeps up in real time. We do this only if the SBC quality in the car is not good enough.

**Acceptance criteria (target values proposed by me, to be confirmed):**

- The radio recognizes the device as an iPod: the iPod menu opens without a message about an unsupported cable.
- The track name appears on the display no later than 3 s after the track changes.
- Next, Prev and Pause from the steering wheel work in 20 attempts out of 20.
- There is no audible crackle or background noise on AUX when the music is paused.
- Music starts no later than 30 s after the ignition is switched on.

## Probe firmware (stage 2)

The first firmware of the Pico only listens: the board presents itself to the radio as an iPod, receives the requests and writes them to the log. Answers are added one at a time, only when the log shows that the radio is waiting for them.

1. **What we take ready-made.** [ipod-gadget](https://github.com/oandrew/ipod-gadget) already has a description of the USB part (the HID interface for iAP), and the [ipod](https://github.com/oandrew/ipod) program in Go parses iAP packets by command groups (folders lingo-general, lingo-simpleremote, lingo-extremote, lingo-dispremote, lingo-audio) and can save a request trace. I did not open the contents of these files: the VID/PID and HID descriptors must be taken from them when writing the firmware.
2. **Step 1: enumeration only.** The Pico connects to the head unit's USB socket as an iPod and does not respond. Check whether the radio switches to iPod mode and sends the first packets.
3. **Step 2: log.** Each received packet is written to UART as time and hexadecimal bytes; The laptop saves the terminal output to a file. The format will be decided when the code is written.
4. **Step 3: minimal replies.** Based on the log, we add replies to requests of the general command group (device identification, name), so that the radio goes further. We take the list from the ipod program and from the log itself.
5. **Does the radio get to the requests for names and lists (extended interface) and does it ask for authentication? The ipod-gadget README mentions the GetDevAuthenticationInfo request: on some devices everything hung after it; the author writes that it eventually worked in his own car, and the brand is not named.

| What you see in the log | Conclusion | Next. |
| --- | --- | --- |
| The radio sends nothing. | The problem is enumeration or descriptors | Change the descriptors according to ipod-gadget |
| The radio sends requests, but goes silent after authentication | The radio checks the iPod: gate G1 is at risk | We decide by log whether it is possible to bypass it; otherwise, variant C. |
| The radio gets as far as names and lists | Gate G1 is passed. | Moving on to stage 3 |

## Enclosure

We make the enclosure after gate G1: at stage 2 a bare board is enough, and the enclosure size depends on the final set of modules (Pico, DAC, power). The owner does not have a 3D printer, so the enclosure is either a bought one with modifications, or printed to order.

**Requirements (proposed by me, need to be confirmed):**

- Fits the Pico 2 W, a PCM5102 DAC and a step-down power converter.
- Two short cables leading out (USB-A and 3,5 mm), secured in the enclosure so that they cannot pull out of the soldered joints.
- Access to the BOOTSEL button and the UART pins for flashing (a removable cover, no glue).
- Material that does not soften from the heat in the cabin (ABS or PETG; PLA gets soft in heat, this is from my own knowledge and has not been tested).
- No conductive parts outside: the board sits in the cabin next to the car's connectors.

| Option | Pros | Cons |
| --- | --- | --- |
| 1. Finished box of ABS + holes | Cheap and fast. | Need a tool for cutouts; a retailer (link removed) has no cases for the Pico (only cases for Arduino UNO, Compute Module 5, etc. were found) |
| 2. Print to order from an STL file | Precise cutouts under our boards, neat view | We need a model file (it can be generated from the board sizes) and a local printing service; I have not yet found a specific service or price. |

The decision is open: option 1 or 2 (the owner chooses after G1).

## Risks and open questions

The main unknown is the radio itself: I did not find a confirmed working solution for the R60 with a donor US/CA head unit.

1. **Transport between the radio and the iPod.** According to the descriptions it is USB-HID, but the [BMWPyPod](https://www.github.com/00b/BMWPyPod-CircuitPython) project for the 6FL option talks to the car over UART. Not clarified for R60. Closed by stages 1–2.
2. **iPod authentication by the radio.** [ipod-gadget](https://github.com/oandrew/ipod-gadget) works only if the host does not check the iPod. It is not known for this radio. Gate G1.
3. **The scope of work on iAP.** Names and lists require an extended iAP interface; it is not mentioned in the ipod-gadget description. I did not find ready, verified code for a car head unit. We will have to write it ourselves: the logic of the ipod program (Go) is ported to C for the Pico.
4. **Donor head unit.** Probably US/CA; the protocol may differ. To be checked at stage 2.
5. **On Pico 2 W, the start is fast (estimated, not measured); the risk remains only for the spare option A on Linux.

**Open questions to the owner**

- Is Bluetooth with the phone acceptable instead of a USB cable?
- We buy the probe: Pico 2 W (a retailer, in stock on 13.11.2026). Owner's decision.
