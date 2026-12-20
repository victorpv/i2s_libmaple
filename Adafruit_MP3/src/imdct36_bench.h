#ifndef IMDCT36_BENCH_H
#define IMDCT36_BENCH_H

#include <stdint.h>

/* Benchmark: time the asm IMDCT36 and the C IMDCT36 with the Cortex-M3
 * DWT cycle counter, on the same input, every 8th call.
 * Adafruit_MP3::tick() prints the averages to SerialUSB every 10 s.
 * Set IMDCT36_BENCH to 0 to remove all benchmark code from the build. */
#define IMDCT36_BENCH 1

#if IMDCT36_BENCH && defined(__STM32F1__) && defined(__arm__) && !defined(IMDCT36_NO_ASM)
#define IMDCT36_BENCH_ACTIVE
#ifdef __cplusplus
extern "C" {
#endif
/* Read and reset the counters. Averages are in CPU cycles per call. */
int xmp3_bench_read(uint32_t *calls, uint32_t *avgAsm, uint32_t *avgC);
#ifdef __cplusplus
}
#endif
#endif

#endif
