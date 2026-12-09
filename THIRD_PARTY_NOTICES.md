# Third-party notices

The code written for this project (iPico) is released under the MIT License, see `LICENSE`.

The firmware image also contains, or is built with, the third-party components listed below. Each component keeps its own license. The full license texts are reproduced in this file, except the FFmpeg license texts, which are in the repository.

## Summary

| Component | What it is used for | Where it is in this repository | License |
|---|---|---|---|
| Raspberry Pi Pico SDK | Build system, board support and libraries | Not vendored. `firmware/hello/pico_sdk_import.cmake` and `firmware/probe/pico_sdk_import.cmake` are copies of the SDK file | BSD 3-Clause |
| TinyUSB | USB device stack (part of the Pico SDK) | Not vendored; comes with the Pico SDK | MIT |
| BTstack | Bluetooth stack (`pico_btstack_*` targets) | Not vendored; comes with the Pico SDK | BlueKitchen license with a non-commercial clause, plus a Raspberry Pi licence for Pico W and Pico 2 W hardware |
| CYW43 driver | Driver for the wireless chip of Pico W and Pico 2 W | Not vendored; comes with the Pico SDK | BSD-like license with a non-commercial clause, plus a Raspberry Pi licence (`LICENSE.RP`) |
| CYW43 Bluetooth firmware | Firmware image loaded into the wireless chip | Not vendored; `cyw43_btfw_43439.h` in the Pico SDK | The firmware directory of the Pico SDK has no licence file; the driver licence files next to it do not mention the firmware image |
| FFmpeg 9.1, AAC decoder | AAC-LC decoding (fixed-point build) | `firmware/probe/aac/ffmpeg/` (copy of FFmpeg source, some files modified) | LGPL-2.1 or later |
| Bluedroid SBC decoder | Part of BTstack (`pico_btstack_sbc_decoder`) | Not vendored; `lib/btstack/3rd-party/bluedroid` in the Pico SDK | Apache-2.0 |
| micro-ecc | Part of BTstack (`pico_btstack_base`) | Not vendored; `lib/btstack/3rd-party/micro-ecc` in the Pico SDK | BSD 2-Clause |
| yxml | Part of BTstack (`pico_btstack_base`) | Not vendored; `lib/btstack/3rd-party/yxml` in the Pico SDK | MIT |
| md5 | Part of BTstack (`pico_btstack_base`) | Not vendored; `lib/btstack/3rd-party/md5` in the Pico SDK | Public domain with BSD-style conditions (as stated in its header) |
| Rijndael | Part of BTstack (`pico_btstack_base`) | Not vendored; `lib/btstack/3rd-party/rijndael` in the Pico SDK | Public domain (as stated in its header) |
| SEGGER RTT printf | Part of BTstack (`pico_btstack_base`); present in the firmware image (linker map) | Not vendored; `lib/btstack/3rd-party/segger-rtt` in the Pico SDK | SEGGER license (text below) |
| ipod-gadget, ipod (Andrew Onyshchuk), espod (Martin ROGER) | Values and behaviour carried over into the iAP and USB code (no copied code lines of substance found; see the section below) | Referenced in comments of `firmware/probe/iap.h`, `iap.c`, `ipod_usb.c`, `usb_descriptors.c`, `ext.h` | MIT |

## Raspberry Pi hardware terms (BTstack and CYW43)

The firmware uses BTstack and the CYW43 driver. Their Raspberry Pi licence files are quoted in the sections below.

- The BTstack `LICENSE.RP` names these products: Pico W, Pico WH, Pico 2 W, Pico 2 WH and RM2.
- The CYW43 driver `LICENSE.RP` grants a licence "to use this software solely with the Licensor's microcontroller chip (RP2040) or any other semiconductor device produced by the Licensor" (quoted as written). The microcontroller of the Pico 2 W is the RP2350. The BTstack `LICENSE.RP` (`src/rp2_common/pico_btstack/LICENSE.RP` in the Pico SDK) names Pico W, Pico WH, Pico 2 W, Pico 2 WH and RM2.

## Pico SDK (BSD 3-Clause)

Copyright 2020 (c) 2020 Raspberry Pi (Trading) Ltd.

Repository: the SDK is not vendored. The two `pico_sdk_import.cmake` files in `firmware/` are copies of the SDK file and carry this notice.

Full text (from `LICENSE.TXT` of the Pico SDK):

```text
Copyright 2020 (c) 2020 Raspberry Pi (Trading) Ltd.

Redistribution and use in source and binary forms, with or without modification, are permitted provided that the
following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this list of conditions and the following
   disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the following
   disclaimer in the documentation and/or other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its contributors may be used to endorse or promote products
   derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES,
INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

## TinyUSB (MIT)

Repository: not vendored; the TinyUSB sources are part of the Pico SDK (`lib/tinyusb`), used through `pico_sdk_init` and `tinyusb_device`.

Full text (from `lib/tinyusb/LICENSE` of the Pico SDK):

```text
The MIT License (MIT)

Copyright (c) 2018, hathach (tinyusb.org)

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.

```

## BTstack (BlueKitchen license, with Raspberry Pi terms)

Repository: not vendored; the BTstack sources are part of the Pico SDK (`lib/btstack`, `src/rp2_common/pico_btstack`), used through the `pico_btstack_*` targets in `firmware/probe/CMakeLists.txt`.

Full text of the BTstack license (from `lib/btstack/LICENSE` of the Pico SDK):

```text

Copyright (C) 2009 BlueKitchen GmbH
All rights reserved 

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:

1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.

3. Neither the name of the copyright holders nor the names of
   contributors may be used to endorse or promote products derived
   from this software without specific prior written permission.

4. Any redistribution, use, or modification is done solely for
   personal benefit and not for any commercial purpose or for
   monetary gain.

THIS SOFTWARE IS PROVIDED BY BLUEKITCHEN GMBH AND CONTRIBUTORS
``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS
FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL BLUEKITCHEN 
GMBH OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS
OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED
AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF
THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
SUCH DAMAGE.

Please inquire about commercial licensing options at 
contact@bluekitchen-gmbh.com

```

Full text of the Raspberry Pi licence for BTstack (from `src/rp2_common/pico_btstack/LICENSE.RP` of the Pico SDK):

```text
“BlueKitchen” shall refer to BlueKitchen GmbH.
“Raspberry Pi” shall refer to Raspberry Pi Ltd.
“Product” shall refer to Raspberry Pi hardware products Pico W, Pico WH, Pico 2 W, Pico 2 WH, and RM2.
“Customer” means any purchaser of a Product.
“Customer Products” means products manufactured or distributed by Customers which use or are derived from Products.

Raspberry Pi grants to the Customer a non-exclusive, non-transferable, non-sublicensable, irrevocable, perpetual
and worldwide licence to use, copy, store, develop, modify, and transmit BTstack in order to use BTstack with or
integrate BTstack into Products or Customer Products, and distribute BTstack as part of these Products or
Customer Products or their related documentation or SDKs.

All use of BTstack by the Customer is limited to Products or Customer Products, and the Customer represents and
warrants that all such use shall be in compliance with the terms of this licence and all applicable laws and
regulations, including but not limited to, copyright and other intellectual property laws and privacy regulations.

BlueKitchen retains all rights, title and interest in, to and associated with BTstack and associated websites.
Customer shall not take any action inconsistent with BlueKitchen’s ownership of BTstack, any associated services,
websites and related content.

There are no implied licences under the terms set forth in this licence, and any rights not expressly granted
hereunder are reserved by BlueKitchen.

BTSTACK IS PROVIDED BY RASPBERRY PI "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED TO THE FULLEST EXTENT
PERMISSIBLE UNDER APPLICABLE LAW. IN NO EVENT SHALL RASPBERRY PI OR BLUEKITCHEN BE LIABLE FOR ANY DIRECT, INDIRECT,
INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE
GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
OUT OF THE USE OF BTSTACK, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.


```

## CYW43 driver (BSD-like license, with Raspberry Pi terms)

Repository: not vendored; the driver is part of the Pico SDK (`lib/cyw43-driver`), used through `pico_cyw43_arch_poll` and `pico_btstack_cyw43` in `firmware/probe/CMakeLists.txt`.

Full text of the driver license (from `lib/cyw43-driver/LICENSE` of the Pico SDK):

```text
Copyright (C) 2019-2022 George Robotics Pty Ltd

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice,
   this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.
3. Any redistribution, use, or modification in source or binary form is done
   solely for personal benefit and not for any commercial purpose or for
   monetary gain.

THIS SOFTWARE IS PROVIDED BY THE LICENSOR AND COPYRIGHT OWNER "AS IS" AND ANY
EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE LICENSOR OR COPYRIGHT OWNER BE LIABLE FOR
ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

This software is also available for use with Raspberry Pi Ltd semiconductor
devices under different terms (see ./LICENSE.RP).

For commercial licensing options please email contact@georgerobotics.com.au

```

Full text of the Raspberry Pi licence for the driver (from `lib/cyw43-driver/LICENSE.RP` of the Pico SDK):

```text
Copyright (C) 2019-2022 George Robotics Pty Ltd

Raspberry Pi Ltd (Licensor) hereby grants to you a non-exclusive license to
use this software solely with the Licensor's microcontroller chip (RP2040) or
any other semiconductor device produced by the Licensor. No other use is
permitted under the terms of this licence.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. The software can only be used and redistributed in conjunction with RP2040
   or any other semiconductor device produced by the Licensor.
2. Redistributions of source code must retain the above copyright notice,
   this list of conditions and the following disclaimer.
3. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE LICENSOR AND COPYRIGHT OWNER "AS IS" AND ANY
EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE LICENSOR OR COPYRIGHT OWNER BE LIABLE FOR
ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

This software is also available from the copyright owner under different
terms (see ./LICENSE)
```

## CYW43 Bluetooth firmware

Repository: not vendored; `cyw43_btfw_43439.h` is in the Pico SDK (`lib/cyw43-driver/firmware`). The firmware directory (`lib/cyw43-driver/firmware`) has no licence file, and the header `cyw43_btfw_43439.h` and `firmware/README.md` contain no licence text. The driver directory has `LICENSE` and `LICENSE.RP` next to the firmware directory; their text covers the driver code and does not mention the firmware image.

## FFmpeg 9.1, AAC decoder (LGPL-2.1 or later)

What is used: the integer (fixed-point) AAC-LC decoder and the FFmpeg helper files it needs, from FFmpeg 9.1. The list of files is produced by `tools/aac_extract.py`.

Repository: the copied and modified FFmpeg files are in `firmware/probe/aac/ffmpeg/`. The license texts are in the same folder: `COPYING.LGPLv2.1` (LGPL 2.1) and `LICENSE.md` (FFmpeg license notice). The FFmpeg notice in `LICENSE.md` says that the GPL applies only to optional parts that are not used here (`--enable-gpl`).

Modifications: some files are modified by `tools/aac_extract.py`. Each modified file carries a notice of the change at its top (LGPL-2.1 section 2a); the script adds these notices.

Corresponding source: the unmodified FFmpeg 9.1 source is the official archive `ffmpeg-9.1.tar.xz`, from the URL given in `docs/aac.md`. The modified files are the ones in `firmware/probe/aac/ffmpeg/`.

How to rebuild the FFmpeg copy and the firmware:

1. Put `ffmpeg-9.1.tar.xz` into `third_party/ffmpeg-9.1/` (this folder is in `.gitignore`).
2. Extract it there: `tar -xf third_party/ffmpeg-9.1/ffmpeg-9.1.tar.xz -C third_party/ffmpeg-9.1`. The archive's top folder is `ffmpeg-9.1/`, so the sources end up in `third_party/ffmpeg-9.1/ffmpeg-9.1/`.
3. From the repository root, run `python3 tools/aac_extract.py`. It recreates `firmware/probe/aac/ffmpeg/` from those sources and applies the modifications.
4. Build the firmware as described in the README (`source env.sh`, then CMake in `firmware/probe`).

The LGPL 2.1 allows relinking with a modified version of the library: the firmware is built from the static library `ffaac` (in `firmware/probe/CMakeLists.txt`), and the build steps above rebuild it from the repository sources.

## Upstream projects whose values and behaviour are carried over (MIT)

The firmware carries over values and behaviour from the three MIT-licensed projects below. The references in the source files name them. A comparison of `iap.c` and `ipod_usb.c` with the public upstream sources by the developer (2026-12-06) found no copied code lines of substance. Copied values: the device name, the version and the serial value in `iap.c`; the 208-byte high-speed HID report descriptor in `usb_descriptors.c` is byte-identical to the one in the upstream gadget. Whether the iAP logic is a re-implementation or a close translation was not judged.

### oandrew/ipod-gadget

- Copyright (c) 2017 Andrew Onyshchuk
- Where used: `firmware/probe/iap.h` (lines 2-3), `firmware/probe/iap.c` (line 3), `firmware/probe/ipod_usb.c` (lines 3-4), `firmware/probe/usb_descriptors.c` (lines 2-4). Values (USB identifiers, HID report descriptor) and the GET_REPORT and vendor-request behaviour.
- Full text (from the upstream `LICENSE`):

```text
MIT License

Copyright (c) 2017 Andrew Onyshchuk

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

### oandrew/ipod

- Copyright (c) 2021 Andrew Onyshchuk
- Where used: named in `docs/iap-interface.md` (lines 1-8, as the source of the iAP packet format and command numbers) and in `firmware/probe/iap.h` (line 3) and `firmware/probe/iap.c` (line 3) as the iAP reference.
- Full text (from the upstream `LICENSE`):

```text
MIT License

Copyright (c) 2021 Andrew Onyshchuk

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

### martinroger/espod

- Copyright (c) 2025 Martin ROGER
- Where used: `firmware/probe/ext.h` (line 3) names it for the response formats; `firmware/probe/ext.c` (lines 11 and 27) refer to its behaviour.
- Full text (from the upstream `LICENSE`):

```text
MIT License

Copyright (c) 2025 Martin ROGER

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## BTstack third-party sources

BTstack (the Bluetooth stack in the Pico SDK) includes the third-party sources below. The list and their licenses are in the upstream file `3rd-party/README.md` of the SDK. The firmware links them through `pico_btstack_base`, which is a dependency of `pico_btstack_ble` and `pico_btstack_classic` (`src/rp2_common/pico_btstack/CMakeLists.txt`, lines 104 and 177), and `firmware/probe/CMakeLists.txt` line 84 links those targets. Checked in the linker map of a build of the current sources (2026-12-06): the Bluedroid SBC decoder (14 objects; the SBC encoder is not present), micro-ecc, yxml, md5, rijndael and SEGGER RTT (`SEGGER_RTT.c` and `SEGGER_RTT_printf.c`) are present in the firmware image.

### Bluedroid SBC decoder (Apache-2.0)

- Where used: `pico_btstack_sbc_decoder` (`src/rp2_common/pico_btstack/CMakeLists.txt`, lines 271-287) builds `src/classic/btstack_sbc_decoder_bluedroid.c` and 14 files in `3rd-party/bluedroid/decoder/srce/`. The firmware links `pico_btstack_sbc_decoder`; the encoder in `3rd-party/bluedroid/encoder/` is not in that target.
- Copyright lines in the source headers (each file also carries the Apache License 2.0 header; checked: all 14 files contain it). The copyright lines that occur in the files (the 2002-2007 line is a string constant in `decoder-private.c`):

```text
Copyright (C) 2014 The Android Open Source Project
Copyright 2002 - 2004 Open Interface North America, Inc. All rights reserved.
Copyright 2003 - 2004 Open Interface North America, Inc. All rights reserved.
Copyright 2002-2007 Open Interface North America, Inc. All rights reserved
Copyright 2006 Open Interface North America, Inc. All rights reserved.
```

- Full text of the Apache License 2.0 (from the upstream license text):

```text
                                 Apache License
                           Version 2.0, January 2004
                        http://www.apache.org/licenses/

   TERMS AND CONDITIONS FOR USE, REPRODUCTION, AND DISTRIBUTION

   1. Definitions.

      "License" shall mean the terms and conditions for use, reproduction,
      and distribution as defined by Sections 1 through 9 of this document.

      "Licensor" shall mean the copyright owner or entity authorized by
      the copyright owner that is granting the License.

      "Legal Entity" shall mean the union of the acting entity and all
      other entities that control, are controlled by, or are under common
      control with that entity. For the purposes of this definition,
      "control" means (i) the power, direct or indirect, to cause the
      direction or management of such entity, whether by contract or
      otherwise, or (ii) ownership of fifty percent (50%) or more of the
      outstanding shares, or (iii) beneficial ownership of such entity.

      "You" (or "Your") shall mean an individual or Legal Entity
      exercising permissions granted by this License.

      "Source" form shall mean the preferred form for making modifications,
      including but not limited to software source code, documentation
      source, and configuration files.

      "Object" form shall mean any form resulting from mechanical
      transformation or translation of a Source form, including but
      not limited to compiled object code, generated documentation,
      and conversions to other media types.

      "Work" shall mean the work of authorship, whether in Source or
      Object form, made available under the License, as indicated by a
      copyright notice that is included in or attached to the work
      (an example is provided in the Appendix below).

      "Derivative Works" shall mean any work, whether in Source or Object
      form, that is based on (or derived from) the Work and for which the
      editorial revisions, annotations, elaborations, or other modifications
      represent, as a whole, an original work of authorship. For the purposes
      of this License, Derivative Works shall not include works that remain
      separable from, or merely link (or bind by name) to the interfaces of,
      the Work and Derivative Works thereof.

      "Contribution" shall mean any work of authorship, including
      the original version of the Work and any modifications or additions
      to that Work or Derivative Works thereof, that is intentionally
      submitted to Licensor for inclusion in the Work by the copyright owner
      or by an individual or Legal Entity authorized to submit on behalf of
      the copyright owner. For the purposes of this definition, "submitted"
      means any form of electronic, verbal, or written communication sent
      to the Licensor or its representatives, including but not limited to
      communication on electronic mailing lists, source code control systems,
      and issue tracking systems that are managed by, or on behalf of, the
      Licensor for the purpose of discussing and improving the Work, but
      excluding communication that is conspicuously marked or otherwise
      designated in writing by the copyright owner as "Not a Contribution."

      "Contributor" shall mean Licensor and any individual or Legal Entity
      on behalf of whom a Contribution has been received by Licensor and
      subsequently incorporated within the Work.

   2. Grant of Copyright License. Subject to the terms and conditions of
      this License, each Contributor hereby grants to You a perpetual,
      worldwide, non-exclusive, no-charge, royalty-free, irrevocable
      copyright license to reproduce, prepare Derivative Works of,
      publicly display, publicly perform, sublicense, and distribute the
      Work and such Derivative Works in Source or Object form.

   3. Grant of Patent License. Subject to the terms and conditions of
      this License, each Contributor hereby grants to You a perpetual,
      worldwide, non-exclusive, no-charge, royalty-free, irrevocable
      (except as stated in this section) patent license to make, have made,
      use, offer to sell, sell, import, and otherwise transfer the Work,
      where such license applies only to those patent claims licensable
      by such Contributor that are necessarily infringed by their
      Contribution(s) alone or by combination of their Contribution(s)
      with the Work to which such Contribution(s) was submitted. If You
      institute patent litigation against any entity (including a
      cross-claim or counterclaim in a lawsuit) alleging that the Work
      or a Contribution incorporated within the Work constitutes direct
      or contributory patent infringement, then any patent licenses
      granted to You under this License for that Work shall terminate
      as of the date such litigation is filed.

   4. Redistribution. You may reproduce and distribute copies of the
      Work or Derivative Works thereof in any medium, with or without
      modifications, and in Source or Object form, provided that You
      meet the following conditions:

      (a) You must give any other recipients of the Work or
          Derivative Works a copy of this License; and

      (b) You must cause any modified files to carry prominent notices
          stating that You changed the files; and

      (c) You must retain, in the Source form of any Derivative Works
          that You distribute, all copyright, patent, trademark, and
          attribution notices from the Source form of the Work,
          excluding those notices that do not pertain to any part of
          the Derivative Works; and

      (d) If the Work includes a "NOTICE" text file as part of its
          distribution, then any Derivative Works that You distribute must
          include a readable copy of the attribution notices contained
          within such NOTICE file, excluding those notices that do not
          pertain to any part of the Derivative Works, in at least one
          of the following places: within a NOTICE text file distributed
          as part of the Derivative Works; within the Source form or
          documentation, if provided along with the Derivative Works; or,
          within a display generated by the Derivative Works, if and
          wherever such third-party notices normally appear. The contents
          of the NOTICE file are for informational purposes only and
          do not modify the License. You may add Your own attribution
          notices within Derivative Works that You distribute, alongside
          or as an addendum to the NOTICE text from the Work, provided
          that such additional attribution notices cannot be construed
          as modifying the License.

      You may add Your own copyright statement to Your modifications and
      may provide additional or different license terms and conditions
      for use, reproduction, or distribution of Your modifications, or
      for any such Derivative Works as a whole, provided Your use,
      reproduction, and distribution of the Work otherwise complies with
      the conditions stated in this License.

   5. Submission of Contributions. Unless You explicitly state otherwise,
      any Contribution intentionally submitted for inclusion in the Work
      by You to the Licensor shall be under the terms and conditions of
      this License, without any additional terms or conditions.
      Notwithstanding the above, nothing herein shall supersede or modify
      the terms of any separate license agreement you may have executed
      with Licensor regarding such Contributions.

   6. Trademarks. This License does not grant permission to use the trade
      names, trademarks, service marks, or product names of the Licensor,
      except as required for reasonable and customary use in describing the
      origin of the Work and reproducing the content of the NOTICE file.

   7. Disclaimer of Warranty. Unless required by applicable law or
      agreed to in writing, Licensor provides the Work (and each
      Contributor provides its Contributions) on an "AS IS" BASIS,
      WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or
      implied, including, without limitation, any warranties or conditions
      of TITLE, NON-INFRINGEMENT, MERCHANTABILITY, or FITNESS FOR A
      PARTICULAR PURPOSE. You are solely responsible for determining the
      appropriateness of using or redistributing the Work and assume any
      risks associated with Your exercise of permissions under this License.

   8. Limitation of Liability. In no event and under no legal theory,
      whether in tort (including negligence), contract, or otherwise,
      unless required by applicable law (such as deliberate and grossly
      negligent acts) or agreed to in writing, shall any Contributor be
      liable to You for damages, including any direct, indirect, special,
      incidental, or consequential damages of any character arising as a
      result of this License or out of the use or inability to use the
      Work (including but not limited to damages for loss of goodwill,
      work stoppage, computer failure or malfunction, or any and all
      other commercial damages or losses), even if such Contributor
      has been advised of the possibility of such damages.

   9. Accepting Warranty or Additional Liability. While redistributing
      the Work or Derivative Works thereof, You may choose to offer,
      and charge a fee for, acceptance of support, warranty, indemnity,
      or other liability obligations and/or rights consistent with this
      License. However, in accepting such obligations, You may act only
      on Your own behalf and on Your sole responsibility, not on behalf
      of any other Contributor, and only if You agree to indemnify,
      defend, and hold each Contributor harmless for any liability
      incurred by, or claims asserted against, such Contributor by reason
      of your accepting any such warranty or additional liability.

   END OF TERMS AND CONDITIONS

   APPENDIX: How to apply the Apache License to your work.

      To apply the Apache License to your work, attach the following
      boilerplate notice, with the fields enclosed by brackets "[]"
      replaced with your own identifying information. (Don't include
      the brackets!)  The text should be enclosed in the appropriate
      comment syntax for the file format. We also recommend that a
      file or class name and description of purpose be included on the
      same "printed page" as the copyright notice for easier
      identification within third-party archives.

   Copyright [yyyy] [name of copyright owner]

   Licensed under the Apache License, Version 2.0 (the "License");
   you may not use this file except in compliance with the License.
   You may obtain a copy of the License at

       http://www.apache.org/licenses/LICENSE-2.0

   Unless required by applicable law or agreed to in writing, software
   distributed under the License is distributed on an "AS IS" BASIS,
   WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
   See the License for the specific language governing permissions and
   limitations under the License.


```

### micro-ecc (BSD 2-Clause)

- Where used: `3rd-party/micro-ecc/uECC.c` in `pico_btstack_base` (`CMakeLists.txt` line 30).
- Full text (from `3rd-party/micro-ecc/LICENSE.txt`):

```text
Copyright (c) 2014, Kenneth MacKay
All rights reserved.

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:
 * Redistributions of source code must retain the above copyright notice, this
   list of conditions and the following disclaimer.
 * Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

```

### yxml (MIT)

- Where used: `3rd-party/yxml/yxml.c` in `pico_btstack_base` (`CMakeLists.txt` line 60).
- Full text (from `3rd-party/yxml/COPYING`):

```text
Copyright (c) 2013-2014 Yoran Heling

Permission is hereby granted, free of charge, to any person obtaining
a copy of this software and associated documentation files (the
"Software"), to deal in the Software without restriction, including
without limitation the rights to use, copy, modify, merge, publish,
distribute, sublicense, and/or sell copies of the Software, and to
permit persons to whom the Software is furnished to do so, subject to
the following conditions:

The above copyright notice and this permission notice shall be included
in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
```

### md5 (public domain, with BSD-style conditions)

- Where used: `3rd-party/md5/md5.c` in `pico_btstack_base` (`CMakeLists.txt` line 59).
- Notice (the comment at the top of `md5.c`, verbatim):

```text
/*
 * This is an OpenSSL-compatible implementation of the RSA Data Security, Inc.
 * MD5 Message-Digest Algorithm (RFC 1321).
 *
 * Homepage:
 * http://openwall.info/wiki/people/solar/software/public-domain-source-code/md5
 *
 * Author:
 * Alexander Peslyak, better known as Solar Designer <solar at openwall.com>
 *
 * This software was written by Alexander Peslyak in 2001.  No copyright is
 * claimed, and the software is hereby placed in the public domain.
 * In case this attempt to disclaim copyright and place the software in the
 * public domain is deemed null and void, then the software is
 * Copyright (c) 2001 Alexander Peslyak and it is hereby released to the
 * general public under the following terms:
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted.
 *
 * There's ABSOLUTELY NO WARRANTY, express or implied.
 *
 * (This is a heavily cut-down "BSD license".)
 *
 * This differs from Colin Plumb's older public domain implementation in that
 * no exactly 32-bit integer data type is required (any 32-bit or wider
 * unsigned integer data type will do), there's no compile-time endianness
 * configuration, and the function prototypes match OpenSSL's.  No code from
 * Colin Plumb's implementation has been reused; this comment merely compares
 * the properties of the two independent implementations.
 *
 * The primary goals of this implementation are portability and ease of use.
 * It is meant to be fast, but not as fast as possible.  Some known
 * optimizations are not included to reduce source code size and avoid
 * compile-time configuration.
 */
```

### Rijndael (public domain)

- Where used: `3rd-party/rijndael/rijndael.c` in `pico_btstack_base` (`CMakeLists.txt` line 31).
- Notice (the header of `rijndael.c`, verbatim):

```text
//=============================== RIJNDAEL.C   ===============================
// from http://www.efgh.com/software/rijndael.htm,
// License: Public Domain, 
// Author:  Philip J. Erdelsky
```

### SEGGER RTT

- Where used: `3rd-party/segger-rtt/SEGGER_RTT_printf.c` is listed in `pico_btstack_base` (`CMakeLists.txt` line 32). `SEGGER_RTT.c` is added unless the RTT stdio option `PICO_STDIO_RTT` is enabled (lines 66-67); `firmware/probe/CMakeLists.txt` does not enable it, so both files are compiled in. The linker map of a build of the current sources shows `SEGGER_RTT.c` and `SEGGER_RTT_printf.c` present in the firmware image.
- Full text (from `3rd-party/segger-rtt/License.txt`):

```text
Important - Read carefully:

SEGGER RTT - Real Time Transfer for embedded targets

All rights reserved.

SEGGER strongly recommends to not make any changes
to or modify the source code of this software in order to stay
compatible with the RTT protocol and J-Link.

Redistribution and use in source and binary forms, with or
without modification, are permitted provided that the following
conditions are met:

o Redistributions of source code must retain the above copyright
  notice, this list of conditions and the following disclaimer.

o Redistributions in binary form must reproduce the above
  copyright notice, this list of conditions and the following
  disclaimer in the documentation and/or other materials provided
  with the distribution.

o Neither the name of SEGGER Microcontroller GmbH
  nor the names of its contributors may be used to endorse or
  promote products derived from this software without specific
  prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND
CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES,
INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL SEGGER Microcontroller BE LIABLE FOR
ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT
OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS;
OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE
USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH
DAMAGE.


(c) 2014 - 2016  SEGGER Microcontroller GmbH
www.segger.com
```
