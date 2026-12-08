/*
 * Host-only shim for ci/instance-test.cpp, which builds the real decoder for a
 * PC. The target gets these from Adafruit_MP3/src/assembly.h (ARM branch) and
 * from the polyphase assembly in asmpoly_thumb2.S; neither is used on a PC.
 *
 * Applied with -include, so no library source changes:
 *
 *   g++ -include ci/host-shim.h Adafruit_MP3/src/*.cpp polyphase.cpp.bak ...
 *
 * CLIP_2N, REV16 and REV32 are copied from the ARM branch of assembly.h. SAR64
 * comes from the older assembly2.h and is only needed by the C polyphase file.
 */

#ifndef HOST_SHIM_H
#define HOST_SHIM_H

#define CLIP_2N(y, n) { \
    int sign = (y) >> 31;  \
    if (sign != (y) >> (n))  { \
        (y) = sign ^ ((1 << (n)) - 1); \
    } \
}

#define REV16 __builtin_bswap16
#define REV32 __builtin_bswap32

#define SAR64(x, n) ((long long)(x) >> (n))

#endif
