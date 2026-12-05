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
| CYW43 Bluetooth firmware | Firmware image loaded into the wireless chip | Not vendored; `cyw43_btfw_43439.h` in the Pico SDK | No license text found in the files (not verified) |
| FFmpeg 9.1, AAC decoder | AAC-LC decoding (fixed-point build) | `firmware/probe/aac/ffmpeg/` (copy of FFmpeg source, some files modified) | LGPL-2.1 or later |

## Raspberry Pi hardware terms (BTstack and CYW43)

The firmware uses BTstack and the CYW43 driver. Their Raspberry Pi licence files are quoted in the sections below.

- The BTstack `LICENSE.RP` names these products: Pico W, Pico WH, Pico 2 W, Pico 2 WH and RM2.
- The CYW43 driver `LICENSE.RP` grants a licence "to use this software solely with the Licensor's microcontroller chip (RP2040) or any other semiconductor device produced by the Licensor" (quoted as written). Not verified whether this covers the wireless chip on Pico 2 W. Open question for the owner.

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

Repository: not vendored; `cyw43_btfw_43439.h` is in the Pico SDK (`lib/cyw43-driver/firmware`). No license text was found in the files we checked (`cyw43_btfw_43439.h`, `firmware/README.md`). Its terms are not verified.

## FFmpeg 9.1, AAC decoder (LGPL-2.1 or later)

What is used: the integer (fixed-point) AAC-LC decoder and the FFmpeg helper files it needs, from FFmpeg 9.1. The list of files is produced by `tools/aac_extract.py`.

Repository: the copied and modified FFmpeg files are in `firmware/probe/aac/ffmpeg/`. The license texts are in the same folder: `COPYING.LGPLv2.1` (LGPL 2.1) and `LICENSE.md` (FFmpeg license notice). The FFmpeg notice in `LICENSE.md` says that the GPL applies only to optional parts that are not used here (`--enable-gpl`).

Modifications: some files are modified by `tools/aac_extract.py`. The developer adds change notices to the modified files (open item, not done yet).

Corresponding source: the unmodified FFmpeg 9.1 source is the official archive `ffmpeg-9.1.tar.xz`, from the URL given in `docs/aac.md`. The modified files are the ones in `firmware/probe/aac/ffmpeg/`.

How to rebuild the FFmpeg copy and the firmware:

1. Put `ffmpeg-9.1.tar.xz` into `third_party/ffmpeg-9.1/` (this folder is in `.gitignore`).
2. Extract it there: `tar -xf third_party/ffmpeg-9.1/ffmpeg-9.1.tar.xz -C third_party/ffmpeg-9.1`. The archive's top folder is `ffmpeg-9.1/`, so the sources end up in `third_party/ffmpeg-9.1/ffmpeg-9.1/`.
3. From the repository root, run `python3 tools/aac_extract.py`. It recreates `firmware/probe/aac/ffmpeg/` from those sources and applies the modifications.
4. Build the firmware as described in the README (`source env.sh`, then CMake in `firmware/probe`).

The LGPL 2.1 allows relinking with a modified version of the library: the firmware is built from the static library `ffaac` (in `firmware/probe/CMakeLists.txt`), and the build steps above rebuild it from the repository sources.

## Patent notice

The AAC audio format is covered by patents held by several companies. Depending on the country, a patent licence may be needed for decoding or for distributing products that decode AAC. This project grants no patent licence. Check your own situation before you sell or distribute devices built from this code.
