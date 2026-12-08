/*
 * The smallest Arduino.h that lets ci/instance-test.cpp build the decoder with a
 * host compiler. It is only on the include path of the host test; the real core
 * provides Arduino.h on the target.
 */

#ifndef ARDUINO_STUB_H
#define ARDUINO_STUB_H

#include <stdint.h>
#include <string.h>
#include <math.h>

static const int A0 = 0, A1 = 1, A21 = 21, A22 = 22;

inline void analogWrite(int pin, int value) { (void)pin; (void)value; }
inline long map(long x, long a, long b, long c, long d) {
    (void)a; (void)b; (void)c; (void)d;
    return x;
}

#ifndef min
#define min(a, b) ((a) < (b) ? (a) : (b))
#endif

inline void noInterrupts() {}
inline void interrupts() {}

#endif
