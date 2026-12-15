#!/bin/zsh
# Decoder memory check under ASan: init → decode → close cycles. Run: aac/test_cycles.sh [path to aac_shim.c] [cycles]
HERE=${0:A:h}
SHIM=${1:-$HERE/aac_shim.c}
CYC=${2:-40}
FUZZ=${3:-}
T=$(mktemp -d /tmp/aac_cyc.XXXXXX)
python3 - "$T" <<'PY'
import math,random,struct,sys,wave
random.seed(3); sr=44100; fr=bytearray()
for i in range(sr*4):
    t=i/sr; ph=t%0.2; c=(random.random()-0.5)*1.4*math.exp(-ph*300) if ph<0.03 else 0
    l=0.3*math.sin(2*math.pi*440*t)+0.05*(random.random()-0.5)+c; r=0.3*math.sin(2*math.pi*660*t)+0.05*(random.random()-0.5)+0.4*c
    fr+=struct.pack('<hh',int(max(-1,min(1,l))*30000),int(max(-1,min(1,r))*30000))
w=wave.open(sys.argv[1]+'/t.wav','wb'); w.setnchannels(2); w.setsampwidth(2); w.setframerate(sr); w.writeframes(bytes(fr))
PY
afconvert -f adts -d aac -b 256000 $T/t.wav $T/t.aac
FFC=(libavcodec/aac/aacdec_fixed.c libavcodec/aac/aacdec.c libavcodec/aactab.c libavcodec/aac/aacdec_tab.c libavcodec/cbrt_data.c libavcodec/cbrt_tablegen_common.c libavcodec/kbdwin.c libavcodec/mathtables.c libavcodec/vlc.c libavcodec/mpeg4audio.c libavcodec/mpeg4audio_sample_rates.c libavutil/tx.c libavutil/tx_int32.c libavutil/fixed_dsp.c libavutil/mem.c libavutil/error.c libavutil/refstruct.c libavutil/reverse.c libavutil/log2_tab.c libavutil/mathematics.c libavutil/rational.c)
cd $HERE
CF=(-std=gnu11 -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -Wno-everything -I. -Iffmpeg -DHAVE_AV_CONFIG_H -DUSE_FIXED=1)
gcc "${CF[@]}" aac_dec.c aac_latm.c $SHIM test_aac_cycles.c ${FFC/#/ffmpeg/} -o $T/cyc -lm || exit 1
ASAN_OPTIONS=detect_leaks=0 $T/cyc $T/t.aac $CYC $FUZZ 2>&1 | head -${LINES_MAX:-14}
rm -rf $T
