#!/bin/zsh
# AAC decoder port check on Mac: test signal → Apple afconvert → our decoder ↔ reference ffmpeg aac_fixed.
# Needs system afconvert and ffmpeg. Run: firmware/probe/aac/test_host.sh
set -e
HERE=${0:A:h}
T=$(mktemp -d /tmp/aac_test.XXXXXX)
python3 - "$T" <<'PY'
import math,random,struct,sys,wave
random.seed(1); sr=44100; n=sr*5; fr=bytearray()
for i in range(n):
    t=i/sr
    l=0.35*math.sin(2*math.pi*440*t)+0.2*math.sin(2*math.pi*(200+300*t)*t)+0.05*(random.random()-0.5)
    r=0.35*math.sin(2*math.pi*660*t)+0.2*math.sin(2*math.pi*(1000-100*t)*t)+0.05*(random.random()-0.5)
    ph=(t%0.25)
    click=(random.random()-0.5)*1.6*math.exp(-ph*400) if ph<0.03 else 0.0  # clicks: short windows and TNS
    l+=click; r+=0.4*click
    e=min(1.0,t*4)*min(1.0,(5-t)*4)
    fr+=struct.pack('<hh',int(max(-1,min(1,l*e))*30000),int(max(-1,min(1,r*e))*30000))
w=wave.open(sys.argv[1]+'/test.wav','wb'); w.setnchannels(2); w.setsampwidth(2); w.setframerate(sr); w.writeframes(bytes(fr))
PY
afconvert -f adts -d aac -b 256000 $T/test.wav $T/test.aac
ffmpeg -v error -y -c:a aac_fixed -i $T/test.aac -f s16le -ar 44100 -ac 2 $T/ref.raw
SRC=(aac_dec.c aac_latm.c aac_shim.c test_aac_host.c)
FFC=(libavcodec/aac/aacdec_fixed.c libavcodec/aac/aacdec.c libavcodec/aactab.c libavcodec/aac/aacdec_tab.c libavcodec/cbrt_data.c libavcodec/cbrt_tablegen_common.c libavcodec/kbdwin.c libavcodec/mathtables.c libavcodec/vlc.c libavcodec/mpeg4audio.c libavcodec/mpeg4audio_sample_rates.c libavutil/tx.c libavutil/tx_int32.c libavutil/fixed_dsp.c libavutil/mem.c libavutil/error.c libavutil/refstruct.c libavutil/reverse.c libavutil/log2_tab.c libavutil/mathematics.c libavutil/rational.c)
cd $HERE
CF=(-std=gnu11 ${=AAC_OPT:--O2} -Wno-everything -I. -Iffmpeg -DHAVE_AV_CONFIG_H -DUSE_FIXED=1 -DAAC_SHIM_DEBUG)
gcc "${CF[@]}" ${SRC} ${FFC/#/ffmpeg/} -o $T/test_aac -lm
$T/test_aac $T/test.aac $T/out.raw
python3 - $T <<'PY'
import array,math,sys
def load(p):
    a=array.array('h'); a.frombytes(open(p,'rb').read()); return a
a=load(sys.argv[1]+'/out.raw'); b=load(sys.argv[1]+'/ref.raw')
n=min(len(a),len(b)); mx=max(abs(a[i]-b[i]) for i in range(n)); eq=sum(1 for i in range(n) if a[i]==b[i])/n*100
print(f"samples: port {len(a)}, reference {len(b)}; max. deviation {mx} LSB; exact matches {eq:.2f}%")
ok = len(a)==len(b) and mx<=1
print("Result:", "Passed" if ok else "Failure"); sys.exit(0 if ok else 1)
PY
rm -rf $T
