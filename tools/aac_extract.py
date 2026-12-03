#!/usr/bin/env python3
"""Copies from the FFmpeg sources (third_party/ffmpeg-9.1/ffmpeg-9.1) into firmware/probe/aac/ffmpeg/ only what is needed
to the integer AAC-LC decoder: list of .c files and transitive #include \"...\" (headers). The LGPL 2.1+ license is copied alongside.
Launch from the root of the project: python3 tools/aac_extract.py
"""
import os, re, shutil, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "third_party", "ffmpeg-9.1", "ffmpeg-9.1")
DST = os.path.join(ROOT, "firmware", "probe", "aac", "ffmpeg")

C_FILES = """libavcodec/aac/aacdec_fixed.c libavcodec/aac/aacdec.c libavcodec/aactab.c libavcodec/aac/aacdec_tab.c
libavcodec/cbrt_data.c libavcodec/cbrt_tablegen_common.c libavcodec/kbdwin.c libavcodec/mathtables.c libavcodec/vlc.c
libavcodec/mpeg4audio.c libavcodec/mpeg4audio_sample_rates.c libavutil/tx.c libavutil/tx_int32.c libavutil/fixed_dsp.c
libavutil/mem.c libavutil/error.c libavutil/refstruct.c libavutil/reverse.c libavutil/log2_tab.c libavutil/mathematics.c
libavutil/rational.c""".split()

inc = re.compile(r'^\s*#\s*include\s+"([^"]+)"', re.M)

def resolve(cur, name):
    for p in (os.path.join(os.path.dirname(cur), name), os.path.join(SRC, name),
              os.path.join(SRC, "libavcodec", name), os.path.join(SRC, "libavutil", name)):
        if os.path.isfile(p):
            return os.path.normpath(p)
    return None

NOTICE = ("/* Third-Party Modified Version of FFmpeg (LGPL 2.1+): modified for the iPod- controller project 03.12.2026 —\n"
          "excluded Fourier sizes 8192…131072 and their tables (≈ 258 KB RAM), AAC does not need them. The change is made by tools/aac_extract.py. */\n")

def apply_patches():
    """Edits of the FFmpeg copy: we remove the large Fourier tables that the AAC decoder does not need."""
    p = os.path.join(DST, "libavutil", "tx_template.c")
    t = open(p, encoding="utf-8").read()
    if "Third-Party Modified Version" in t:
        return
    for n in (8192, 16384, 32768, 65536, 131072):
        t = re.sub(r"^\s*SR_TABLE\(%d\)\s*\\\n" % n, "", t, flags=re.M)
        t = re.sub(r"^DECL_SR_CODELET\(%d,\d+,\d+\)\n" % n, "", t, flags=re.M)
        t = re.sub(r"^\s*&TX_NAME\(ff_tx_fft%d_ns_def\),\n" % n, "", t, flags=re.M)
    # The last line of the list of SR_POW2_TABLES ended with “\”: make sure that the macro does not break down.
    t = t.replace("    SR_TABLE(4096)     \\\n\n", "    SR_TABLE(4096)\n\n")
    open(p, "w", encoding="utf-8").write(NOTICE + t)

def main():
    if not os.path.isdir(SRC):
        print("no FFmpeg sources:", SRC); return 1
    seen, stack = set(), [os.path.join(SRC, f) for f in C_FILES]
    while stack:
        f = stack.pop()
        if f in seen: continue
        seen.add(f)
        text = open(f, encoding="utf-8", errors="replace").read()
        for n in inc.findall(text):
            r = resolve(f, n)
            if r and r not in seen: stack.append(r)
    # Other architecture branches are not needed: they are not included in our build (ARCH_* = 0)
    keep = [f for f in sorted(seen) if not re.search(r"/(riscv|mips|ppc|loongarch|x86|aarch64)/", f)]
    shutil.rmtree(DST, ignore_errors=True)
    total = 0
    for f in keep:
        rel = os.path.relpath(f, SRC)
        out = os.path.join(DST, rel)
        os.makedirs(os.path.dirname(out), exist_ok=True)
        shutil.copy2(f, out)
        total += os.path.getsize(f)
    apply_patches()
    for lic in ("LICENSE.md", "COPYING.LGPLv2.1"):
        if os.path.isfile(os.path.join(SRC, lic)):
            shutil.copy2(os.path.join(SRC, lic), os.path.join(DST, lic))
    print(f"files copied: {len(keep)}, {total} bytes to {os.path.relpath(DST, ROOT)}")
    return 0

if __name__ == "__main__":
    sys.exit(main())
