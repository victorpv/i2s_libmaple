/*
 * Host test for per-instance decoder state: two Adafruit_MP3 objects decode the
 * same MP3 independently, and work on one must not disturb the other's output.
 *
 * Before the state moved into the class, both objects wrote into one set of
 * static buffers, so the second object's samples came out of a buffer that the
 * first object had already advanced.
 *
 * No hardware: this checks the buffers and the sample flow, not the audio.
 *
 * The decoder sources build on a PC with the shim in ci/host-shim.h and the C
 * polyphase implementation (polyphase.cpp.bak); the target uses asmpoly_thumb2.S
 * instead. ci/host-tests.sh has the command line.
 */

#include <stdio.h>
#include <string.h>
#include <stdint.h>

#include "Adafruit_MP3.h"
#include "sine.h"   // a real MP3 file, used as test data

static int failures = 0;

#define CHECK(cond)                                                         \
    do {                                                                    \
        if (!(cond)) {                                                      \
            printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            failures++;                                                     \
        }                                                                   \
    } while (0)

/* ---- input ------------------------------------------------------------- */

static size_t posA = 0, posB = 0, posRef = 0;

static int feed(const unsigned char *data, size_t len, size_t *pos,
                uint8_t *dst, int max) {
    size_t left = len - *pos;
    size_t n = left < (size_t)max ? left : (size_t)max;
    memcpy(dst, data + *pos, n);
    *pos += n;
    return (int)n;
}

int feedA(uint8_t *dst, int max) { return feed(sine_mp3, sizeof(sine_mp3), &posA, dst, max); }
int feedB(uint8_t *dst, int max) { return feed(sine_mp3, sizeof(sine_mp3), &posB, dst, max); }
int feedRef(uint8_t *dst, int max) { return feed(sine_mp3, sizeof(sine_mp3), &posRef, dst, max); }

/* ---- helpers ----------------------------------------------------------- */

/*
 * play() plus two ticks: the first tick decodes a frame into the inactive half,
 * the second swaps it in, so getSamples() has data to give. A mono frame is half
 * a half, so the inactive half holds two frames after the two ticks.
 */
static void prime(Adafruit_MP3 &player) {
    player.play();
    player.tick();
    player.tick();
}

#define WINDOW 1152

/* take one window of samples, count the nonzero ones, let the decoder refill */
static int window(Adafruit_MP3 &player, int16_t *dst) {
    player.getSamples(dst, WINDOW);
    int nonzero = 0;
    for (int i = 0; i < WINDOW; i++) {
        if (dst[i] != 0) nonzero++;
    }
    player.tick();
    return nonzero;
}

/* ---- cases ------------------------------------------------------------- */

/* Objects are 36 KB, so they must not go on the stack. */
static Adafruit_MP3 a, b, ref;

static void test_two_objects_same_output() {
    printf("two objects: same input, same samples\n");

    /* begin() clears the callbacks, so set the buffer callback after it */
    CHECK(a.begin());
    CHECK(b.begin());
    a.setBufferCallback(feedA);
    b.setBufferCallback(feedB);

    CHECK(a.sampleBuffer() != b.sampleBuffer());
    CHECK(((uintptr_t)a.sampleBuffer() & 3) == 0);
    CHECK(((uintptr_t)b.sampleBuffer() & 3) == 0);
    /* one block of two 2304-sample halves: 9216 bytes, what attachBuffer() wants */
    CHECK(a.sampleBufferBytes() == 9216);
    CHECK(b.sampleBufferBytes() == 9216);

    prime(a);
    prime(b);

    static int16_t outa[WINDOW], outb[WINDOW];
    int nonzero = 0;
    for (int k = 0; k < 4; k++) {
        nonzero += window(a, outa);
        window(b, outb);
        /* the same bytes went in, so the same samples must come out */
        CHECK(memcmp(outa, outb, sizeof outa) == 0);
    }

    /* and they must be real audio, not silence */
    CHECK(nonzero > 0);

    /* the frame header fields are per object too */
    CHECK(a.channelCount() == b.channelCount());
    CHECK(a.channelCount() == 1);           // the test file is mono
    CHECK(a.frameSamples() == b.frameSamples());
    CHECK(a.frameSamples() == 1152);        // MPEG-1 mono frame
    CHECK(a.sampleRate() == b.sampleRate());
    CHECK(a.sampleRate() == 44100);
}

static void test_work_on_one_does_not_touch_the_other() {
    printf("work on one object leaves the other alone\n");

    /* keep decoding on a: a shared output buffer would be advanced here */
    static int16_t scratch[WINDOW];
    for (int i = 0; i < 10; i++) {
        a.tick();
        a.getSamples(scratch, WINDOW);
    }

    /* a fresh object that has consumed exactly as much as b */
    CHECK(ref.begin());
    ref.setBufferCallback(feedRef);
    prime(ref);
    static int16_t tmp[WINDOW];
    for (int k = 0; k < 4; k++) {
        window(ref, tmp);
    }

    /* b and ref continue from the same place, so the samples must match */
    static int16_t outb[WINDOW], outref[WINDOW];
    window(b, outb);
    window(ref, outref);
    CHECK(memcmp(outb, outref, sizeof outb) == 0);
}

int main() {
    test_two_objects_same_output();
    test_work_on_one_does_not_touch_the_other();

    if (failures) {
        printf("FAIL: %d check(s)\n", failures);
        return 1;
    }
    printf("PASS\n");
    return 0;
}
