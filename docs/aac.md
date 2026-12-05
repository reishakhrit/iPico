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

Note (current code, checked 06.12.2026): the default is now AAC on (`PROBE_AAC_DEFAULT 1`, `firmware/probe/a2dp.c` line 74). When the phone offers AAC and AAC has not failed, `a2dp.c` (about lines 292–315) selects it with `a2dp_sink_set_config_mpeg_aac`; after an AAC failure the box uses SBC until reboot or `aac on`. The bullets below describe the state at 7:30 on 03.12.2026 and are kept as history.
- **Decoder port (steps 2–3):** the FFmpeg files are extracted by `tools/aac_extract.py` into `firmware/probe/aac/ffmpeg/` (118 files, 1,6 MB, LGPL 2.1+; a copy edit: the FFTs 8192…131072 and their tables are removed, −258 KB RAM). Stubs `aac_shim.c`, wrapper `aac_dec.c` (runs on a separate static stack of 24 KB: initialization up to ≈14 KB of stack, the main Pico stack 2 KB in SCRATCH_Y), parsing of the A2DP-AAC packing `aac_latm.c`. Test on the Mac: `firmware/probe/aac/test_host.sh` (afconvert → RTP/LATM → our decoder ↔ ffmpeg aac_fixed): **0 LSB deviation, 100 % matches**.
- **Sizes in the firmware (step 5):** flash 709 KB of 4 MB, static RAM 287 KB of 512 KB, dynamically for the decoder ≈160 KB when the AAC stream starts (context 36 KB + stereo element 123 KB).
- **BTstack (step 4):** second AAC endpoint (`aac on|off`, `codec`), `MAX_NR_AVDTP_STREAM_ENDPOINTS 2`, `STAT` metrics for AAC. At that time, AAC **was off** by default (`PROBE_AAC_DEFAULT 0`); the default is now 1 (see the note above).
- **Why the iPhone currently selects SBC (AVDTP trace, `trace on` command):** the **Pico** starts the stream setup, because the audio connection is initiated by our auto-connection (`a2dp_task`). BTstack asks the phone for the list of its endpoints (SBC, two AAC — MPEG-2 AAC LC 44,1 kHz stereo VBR up to 256 kbit/s, and two Apple proprietary codecs) and sets up **the first suitable one — SBC** itself (SetConfiguration on the phone's endpoint 1). The phone offers AAC.
- **Step 6 (implemented later; see the note above):** choosing AAC explicitly when the Pico initiates is in `firmware/probe/a2dp.c`. The text below is the plan as of 7:30.
- **What to do next (step 6, at 7:30):** when the Pico initiates, choose AAC explicitly (handle the capability events `…MPEG_AAC_CAPABILITY` and call `a2dp_sink_set_config_mpeg_aac` for the phone's AAC endpoint), or do not initiate the setup itself; Then measurement by metrics and comparison with SBC; acceptance by the plan's criteria. The fallback option is Helix AAC.

## Results of 03.12.2026 (day, measurements on iron)
- **The FFmpeg decoder works**: the port matches the bitwise reference (0 LSB difference, including on a signal with clicks); CPU load 12–14 % (SBC ≈12 %); decoder memory ≈58 KB heap + 14 KB stack (before the edits 207 KB: extra MDCTs were being built; edits in `tools/aac_extract.py`, `apply_lc_patches`).
- **Cause of the silence**: the iPhone sends `StreamMuxConfig` in every LATM packet (audioMuxVersion=1); the parser in `aac_latm.c` reads the configuration bit by bit and aligns the frame.
- **Bitrate ceiling**: with ACL 255 bytes (`btstack_config.h`), the iPhone fitted the frame to the packet and gave ≈80 kbit/s; ACL 1021 → ≈230 kbit/s (VBR, maximum packet 732 bytes without logging, 581 with the log on the Mac: the log lowers the ceiling). The `bit_rate` field (256000/320000) does not affect the ceiling.
- **CBR**: in the lab `aacvbr 0` gave ≈41 KB/s (≈328 kbit/s), but in the car (the connection is initiated by the phone) the Pico configuration is not applied, and some of the "41 KB/s" measurements could have been SBC after a fallback. Not confirmed.
- **Hanging on the first frame after the start of the stream** (reset by the watchdog timer, tag 0x111 = allocation of a channel element in `aac_shim.c`): reproduced rarely, 5 times; safety net: after a reset, until the power is turned off, the sound goes over SBC. The cause is not found; The next step: tags inside the first decoding and recording of the first bytes of the frame.
- **Console experiments** (not saved after reboot): `aacbr <bit/s>|auto`, `aacvbr 0|1|auto`, `aacfs 44100|48000|auto`, `mark` (tag and reset counter), `aactest`.
- **Drive (AAC, VBR, live log)**: 42 periods with music (10 s each); lost packets 0; pauses >50 ms in total 197, the longest 133 ms; ring underruns during the drive +8; stream 17.9–27.1 KB/s (average 22.4); decoder load 13.6–14.2 %. Pico state: AAC codec, watchdog resets 2, tag 0x111. Gaps between packets of up to ~70 ms with zero losses and rare ring underruns (buffer margin ≈55 ms): next step — a ring buffer of ≈100 ms.

## Results of 03.12.2026 (evening): the cause of discharges found
- **Recorder** (`rec.c`, `rec` command): memory that survives a reset by the watchdog timer; report on the previous launch, time-stamped tags, PC samples every 1 ms, registers at a hardware fault. Enabling `rec on` (saved in the launch script).
- **Cause of the resets**: a hardware bus fault inside `_malloc_r` (address 0x15006) during decoder initialization = heap corruption. The stub `ff_aac_sbr_ctx_close_fixed` called `free(che)`, but FFmpeg itself frees the element (`av_freep` in `aac_decode_close`) → a double free at every stream stop. Confirmed by the ASan test (`aac/test_cycles.sh`: the old stub gives a double-free at `aacdec.c:1240`; on the fixed version, 40 cycles and frame corruption are clean).
- **FIFO queue in front of the ring** (`audio_ring.c`): total margin 150 ms, smooth start/stop (256 frames), ring reset on frequency change, volume rounding; test `tests/test_audio_ring.c`.
- **AMS**: subscription to the list of available commands, and a log of the phone's response to each command (for analyzing play/toggle).
- **AAC matrix with a live log**: VBR/CBR 256000/320000/0 give one range of 20–30 KB/s, packet up to 763 bytes; In two configurations the sound went over SBC (Pico reset). CBR repeated after fixing the heap.
- **Tool**: `tools/blelog_rec.sh` — continuous log recording with timestamps and a supervisor; commands via `logs/rec/cmd.fifo`; loss of the first command after reconnection is fixed in `tools/blelog.py`.

## Final bitrate conclusion (03.12.2026, final day)
- **The phone offers exactly one AAC profile**: MPEG-2 AAC LC, 44,1 kHz, stereo, VBR, up to 256000 bit/s (AVDTP trace in the morning; plus two Apple proprietary codecs, which we do not support). Therefore `aacfs 48000` and `aacobj 2` (MPEG-4 LC) are not applied: the code sets them only if the phone offered them (BR-3 and BR-4: the configuration kept 44100 and type 1). The line `MARK A2DP phone offers AAC` is now written to the log at every connection.
- **AAC bitrate peak is strictly 256 kbit/s**: maximum packet 763–767 bytes − 12 (RTP) − 9 (LATM) − 3 (length) = frame ≤ 743 bytes = 256 kbit/s; steady-state stream on dense material ≈ 230 kbit/s (25–30 KB/s). The same for VBR 0 and 1, at bitrate 256000, 320000, 0. Confirmed by the T5 and BR-2 (live log, continuous recording) matrices.
- **320 kbit/s AAC cannot be obtained from this iPhone over Bluetooth**; the researcher (Haiku) found neither an Apple document nor a confirmed case above 256. On a link above 320, only SBC is possible (≈328 kbit/s, measured 41,5 KB/s). Codec quality is not compared with each other by bitrate; We did not compare them by ear.
- The Spotify Free source at ≤160 kbit/s is already narrower than the AAC 256 link: a higher quality comes from the source (Premium 320 or lossless), not from the Bluetooth bitrate.

## Test status for the evening of 03.12.2026
Most of the test cases run that evening passed. Exceptions: Pause, Play, Toggle and Next work after the AMS command buffer fix, Prev is not confirmed, and one sub-case was not performed; one case was skipped by the owner's decision; one case was reworked: the key report lines are printed at the end, and the recorder sends `rec` after each reconnection.
