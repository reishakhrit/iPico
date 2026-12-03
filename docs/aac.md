# AAC on Pico: decoder FFmpeg (main), Helix AAC (fallback)

Owner's decision of 03.12.2026. The sound source is the iPhone (over Bluetooth it can use only SBC and AAC). Choosing a decoder does not change the quality (all correct decoders give almost the same result); it affects CPU load, memory, the license and the effort of porting.

## Sources
FFmpeg 9.1, `ffmpeg-9.1.tar.xz` (12 557 532 bytes) from https://ffmpeg.org/releases/ffmpeg-9.1.tar.xz, downloaded 03.12.2026 to `third_party/ffmpeg-9.1/` (folder in `.gitignore`). The `.asc` signature was not checked (the key must be imported into the owner's gpg keyring); the file was obtained from the official website over HTTPS. License: LGPL 2.1 or later (`LICENSE.md` in the archive).

## Step 1. Composition and assessment (based on the compilation on a Mac, integer decoder `USE_FIXED=1`)
Host sizes (macOS, -O2, `__TEXT` sections include constant tables); Cortex-M33 code for `-Os` will be more compact.

| FFmpeg file | What it gives | text / data, bytes (host) |
|---|---|---|
| `libavcodec/aac/aacdec_fixed.c` (+ templates `aacdec_*template.c`, `aacdec_fixed_*.h`) | integer core of the AAC-LC decoder | 32 737 / 26 832 |
| `libavcodec/aac/aacdec.c` | General part (block analysis, init) | 34 403 / 912 |
| `libavcodec/aactab.c` | AAC tables (Huffman and others) | 53 008 / 1 400 |
| `libavcodec/aac/aacdec_tab.c` | decoder tables | 10 883 / 49 032 |
| `libavcodec/vlc.c`, `mathtables.c`, `cbrt_data.c`, `kbdwin.c` | VLC, mathematics, windows | 8 102 + 3 737 + 206 + 955 |
| `libavutil/tx.c` + `tx_int32.c` | MDCT (integer) | 10 353 + 60 828 / 8 770 |
| `libavutil/fixed_dsp.c`, `mem.c`, `error.c`, `refstruct.c` | auxiliary | ≈ 12 000 |
| `libavcodec/aacsbr.c` (SBR) | HE-AAC; **we do not need it** (iPhone sends AAC-LC), we replace it with a stub. | 44 870 (not used) |

Size result: ≈ 220 KB on the host without SBR; on Cortex-M I expect 150–200 KB of flash (3,4 MB of 4 MB free, 541 KB used now).
RAM (measured with `sizeof` on the host): `AACDecContext` 36 KB, stereo element `ChannelElement` 123 KB, plus MDCT/windows on the order of 20–30 KB → ≈ 190 KB for stereo (currently 118 KB of 512 KB are used). The plan's initial threshold "> 80 KB RAM — stop" turned out to be too strict relative to the real margin; Decision: continue; check the decoder stack separately.

What remains undefined after compiling these files (≈ 40 symbols) is closed by a thin stub layer: `av_log` and `av_bprint*` (the log is a dummy), `av_frame_unref`, `av_packet_get_side_data`, `av_channel_layout_*`, `ff_get_buffer`, `av_gettime`, `av_get_cpu_flags`; SBR/PS (`ff_aac_sbr_*`, `ff_ps_*`, `ff_psdsp_init`, `ff_sbrdsp_init`) are empty functions; `ff_adts_header_parse`; from the small files: `mpeg4audio.c` (ASC parsing), `reverse.c`, `log2_tab.c`, `mathematics.c` (`av_gcd`, `av_bessel_i0`), `cbrt_tablegen`; `ff_tx_codelet_list_float_c`/`_double_c` codelet lists are empty (we use only int32).

Next steps, as planned (port to the Mac and check against the reference, LATM wrapper, BTstack, firmware, measurement). The fallback option is Helix AAC.

## Status as of 03.12.2026 (7:30), results of steps 2–5
- **Decoder port (steps 2–3):** the FFmpeg files are extracted by `tools/aac_extract.py` into `firmware/probe/aac/ffmpeg/` (118 files, 1,6 MB, LGPL 2.1+; a copy edit: the FFTs 8192…131072 and their tables are removed, −258 KB RAM). Stubs `aac_shim.c`, wrapper `aac_dec.c` (runs on a separate static stack of 24 KB: initialization up to ≈14 KB of stack, the main Pico stack 2 KB in SCRATCH_Y), parsing of the A2DP-AAC packing `aac_latm.c`. Test on the Mac: `firmware/probe/aac/test_host.sh` (afconvert → RTP/LATM → our decoder ↔ ffmpeg aac_fixed): **0 LSB deviation, 100 % matches**.
- **Sizes in the firmware (step 5):** flash 709 KB of 4 MB, static RAM 287 KB of 512 KB, dynamically for the decoder ≈160 KB when the AAC stream starts (context 36 KB + stereo element 123 KB).
- **BTstack (step 4):** second AAC endpoint (`aac on|off`, `codec`), `MAX_NR_AVDTP_STREAM_ENDPOINTS 2`, `STAT` metrics for AAC. By default, AAC **is off** (`PROBE_AAC_DEFAULT 0`).
- **Why the iPhone currently selects SBC (AVDTP trace, `trace on` command):** the **Pico** starts the stream setup, because the audio connection is initiated by our auto-connection (`a2dp_task`). BTstack asks the phone for the list of its endpoints (SBC, two AAC — MPEG-2 AAC LC 44,1 kHz stereo VBR up to 256 kbit/s, and two Apple proprietary codecs) and sets up **the first suitable one — SBC** itself (SetConfiguration on the phone's endpoint 1). The phone offers AAC.
- **What to do next (step 6, not yet done):** when the Pico initiates, choose AAC explicitly (handle the capability events `…MPEG_AAC_CAPABILITY` and call `a2dp_sink_set_config_mpeg_aac` for the phone's AAC endpoint), or do not initiate the setup itself; Then measurement by metrics and comparison with SBC; acceptance by the plan's criteria. The fallback option is Helix AAC.
