// Minimal config.h for the port of the integer AAC-LC decoder from FFmpeg (instead of the ./configure output).
// Built both on Mac (test) and on Cortex-M33 (Pico 2 W). FFmpeg code license: LGPL 2.1+ (see ffmpeg/LICENSE.md).
#define FFMPEG_CONFIG_H
#define CONFIG_SMALL 1
#define CONFIG_AAC_DECODER 0
#define CONFIG_AAC_FIXED_DECODER 1
#define CONFIG_AAC_LATM_DECODER 0
#define CONFIG_HARDCODED_TABLES 0
#define CONFIG_FFT 0
#define HAVE_THREADS 0
#define HAVE_FAST_UNALIGNED 0   // Cortex-M: LDM/LDRD at an unaligned address raises a hardware exception
#define HAVE_FAST_64BIT 0       // 32- bit processor: bit cache 32 bit
#define HAVE_BIGENDIAN 0
#define ARCH_ARM 0
#define ARCH_X86 0
#define CC_TYPE "gcc"
#define CC_VERSION "0"
#define FFMPEG_CONFIGURATION ""
#define FFMPEG_LICENSE "LGPL version 2.1 or later"
#define av_restrict restrict
#define EXTERN_PREFIX ""
