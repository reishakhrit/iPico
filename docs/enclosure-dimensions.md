# Dimensions for the enclosure: Pico 2 W + Pico Audio Pack (PIM544)

Summary for stage J (enclosure). The method and reliability are given for each number. Date: 26.11.2026.

## Pico 2 W - according to datasheet (Figure 3, page 6) - reliably
| Parameter. | Meaning. |
|---|---|
| Board | 51 × 21 × 1 mm |
| Holes. | 4 pcs., Ø2,1 (±0,05) |
| Pin pitch / row spacing | 2,54 mm / 17,78 mm |
| micro-USB | protrudes beyond the top edge of the board |
| antennae | at the lower edge, nothing placed next to it (section 2.2.1, pages 8–10 — not read) |
| Bluetooth | LE and Classic |

## Pico Audio Pack — the manufacturer's drawing "Pins and Dims"
Source: pinout image (link removed) (top and bottom view, sizes marked).

| Parameter. | Meaning. | Method |
|---|---|---|
| Board length | **52,0 mm** | label on the manufacturer's drawing |
| Board width | **24,4 mm** | label on the manufacturer's drawing |
| Contour | rectangle with rounded corners | drawing |
| Overall size with jacks and header | ≈ 53 × 29 × 11 mm | Listing of several retailers ("approx") |
| Protrusion of the jacks beyond the long edge | ≈ 3,1 mm (would give ≈ 27,5 mm instead of 29 mm) | by photo scale, ±3 %, image resolution 600 px; for the enclosure use 29 mm |
| The position of the jacks along the long side | LINE OUT ≈ 20 mm, PHONES ≈ 43 mm from the end where the Pico's USB is | by photo scale, ±0,5 mm |
| Orientation | USB of the Pico and the inscription "i2s headphone line" on one end; the jacks on the side of pins 1–20 | drawing |
| I2S conclusions | DATA GP9 (pin 12), BCK GP10 (14), LRCK GP11 (15), MUTE GP22 (29); power VSYS (39), GND | Manufacturer's schematic PDF, checked |
| Height of the board with the pin header and jacks | ≈ 11 mm | listing ("approx") |
| The height of the "sandwich" with Pico on top | ≈ 15–16 mm | estimate (11 + Pico board 1 + USB/chips 3–4) |

## Owner's assumption and the result of the check
"The audio board PCB = Pico": **not confirmed** — the board is slightly larger than the Pico (52,0 × 24,4 vs 51 × 21 mm), but very close, so a Pico-only enclosure will not fit it as is.

## Not found.
The thickness of the board, the height and exact dimensions of the 3,5 mm jacks (there are no part numbers on the schematic), the position of the board holes, the height of the header, STEP/KiCad. The Fritzing part of the board on the Fritzing forum (login required) contains an outline; I did not open it.

## Sources
Schematic: [shop link removed] · product page: [shop link removed] · [shop link removed] · Pico 2 W datasheet: https://datasheets.raspberrypi.com/picow/pico-2-w-datasheet.pdf

## Supplement 27.11.2026: clarifications on the Printables reference 636010 and on the jacks
Source: [Pico Audio Case](https://www.printables.com/model/636010-pico-audio-case) (eaftechguy, CC BY 4.0). The owner confirmed from the photo that the connectors are flush. The dimensions were taken from the STL mesh (method: vertex coordinates and cross-sections), reliability: good, but without the author's drawing.

| Parameter. | Meaning. | Method |
|---|---|---|
| Enclosure: 3,5 mm jack protrusion beyond the board edge | 3,1 mm | Manufacturer's drawing "Pins and Dims" |
| Round bushing at the end of the jack, length | 1,5 mm | conclusion: reference wall 1,5 mm, bushing flush |
| End of the bushing from the board edge | 4,6 mm (24,4 + 4,6 = 29,0 mm, as in the listings) | conclusion from two sources |
| Hole in the reference wall under the sleeve | round Ø5,5 mm, wall 1,5 mm | STL mesh |
| Spacing between the jacks | 22,0 mm (reference); from the photo it was 22,9 mm | STL mesh; the value 22,0 was taken |
| Internal width of the reference | 27,5 mm = 24,4 + 3,1 | STL mesh |
| Overall size of the reference | 58,5 × 30,5 mm in plan; assembled, about 24 mm in height (lower 18,75 + upper 9,5, with overlap) | STL mesh |
| Reference joint | stepped overlap (1,25 × 1,25 mm) along the perimeter, four L-shaped corner ribs, small stops at the wall; friction fit, no screws | mesh cuts of the reference model |

The absolute position of the jacks along the long side remains an assumption of ±0,5 mm: the reference's origin is unknown; taken from the manufacturer's drawing (20,85 and 42,85 mm from the USB end, step 22,0).
