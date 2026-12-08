/*
 * Host test for mp3_zero_copy.h - the half handshake, the mono split and the
 * underrun counter, with fakes standing in for the I2S driver and the decoder.
 *
 * No hardware: it checks the bookkeeping, not the timing on a real DMA.
 *
 *   ci/host-tests.sh
 */

#include <stdio.h>

#include "mp3_zero_copy.h"

static int failures = 0;

#define CHECK(cond)                                                         \
    do {                                                                    \
        if (!(cond)) {                                                      \
            printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            failures++;                                                     \
        }                                                                   \
    } while (0)

/* ---- fakes ------------------------------------------------------------- */

struct FakeDriver {
    int16_t *buf;
    uint16_t halfBytes;
    int attachCalls;
    uint16_t attachedBytes;
    int16_t *attachedPtr;

    FakeDriver() : buf(NULL), halfBytes(0), attachCalls(0), attachedBytes(0), attachedPtr(NULL) {}
    bool attachBuffer(void *p, uint16_t bytes) {
        attachCalls++;
        attachedPtr = (int16_t *)p;
        attachedBytes = bytes;
        /* what the real driver would do: adopt the buffer and its half size */
        buf = (int16_t *)p;
        halfBytes = bytes / 2;
        return true;
    }
};

struct FakePlayer {
    int16_t *dst;
    uint8_t channels;
    uint16_t frameSamples;
    int16_t value;

    /* record of what tick() was asked to fill */
    int writes;
    int16_t *where[8];
    uint16_t count[8];

    FakePlayer() : dst(NULL), channels(2), frameSamples(2304), value(0), writes(0) {}

    void setOutputBuffer(int16_t *p) { dst = p; }
    uint8_t channelCount() { return channels; }
    void tick() {
        if (dst == NULL) return;
        if (writes < 8) { where[writes] = dst; count[writes] = frameSamples; }
        for (uint16_t i = 0; i < frameSamples; i++) dst[i] = ++value;
        writes++;
        dst = NULL;
    }
    void reset() { writes = 0; value = 0; dst = NULL; }
};

/* ---- cases ------------------------------------------------------------- */

static void test_attach_shape() {
    printf("attach(): half size and priming\n");
    static int16_t pcm[2 * 2304];
    FakePlayer player;
    FakeDriver driver;
    Mp3ZeroCopy<FakePlayer, FakeDriver> zc(player, driver);

    CHECK(zc.attach(pcm, 9216));
    CHECK(driver.attachCalls == 1);
    CHECK(driver.attachedPtr == pcm);
    CHECK(driver.attachedBytes == 9216);
    CHECK(zc.halfSamples() == 2304);
    CHECK(zc.buffer() == pcm);
    CHECK(zc.nextHalf == pcm);
    CHECK(zc.frameWanted == false);

    /* both halves written, in order, one stereo frame each */
    zc.prime();
    CHECK(player.writes == 2);
    CHECK(player.where[0] == pcm);
    CHECK(player.count[0] == 2304);
    CHECK(player.where[1] == pcm + 2304);
    CHECK(player.count[1] == 2304);
}

static void test_half_pointers() {
    printf("halfDone(): which half is free\n");
    static int16_t pcm[2 * 2304];
    FakePlayer player;
    FakeDriver driver;
    Mp3ZeroCopy<FakePlayer, FakeDriver> zc(player, driver);
    zc.attach(pcm, 9216);

    zc.halfDone(true);                       // first half played
    CHECK(zc.nextHalf == pcm);
    CHECK(zc.frameWanted);
    CHECK(player.writes == 0);               // the interrupt must not decode

    CHECK(zc.service() == 1);                // loop() fills half 0
    CHECK(player.writes == 1);
    CHECK(player.where[0] == pcm);
    CHECK(zc.frameWanted == false);
    CHECK(zc.service() == 0);                // nothing pending: no decode
    CHECK(player.writes == 1);

    zc.halfDone(false);                      // second half played
    CHECK(zc.nextHalf == pcm + 2304);
    CHECK(zc.service() == 1);
    CHECK(player.writes == 2);
    CHECK(player.where[1] == pcm + 2304);
}

static void test_mono_two_frames_per_half() {
    printf("mono: two frames fill one half\n");
    static int16_t pcm[2 * 2304];
    FakePlayer player;
    FakeDriver driver;
    Mp3ZeroCopy<FakePlayer, FakeDriver> zc(player, driver);
    zc.attach(pcm, 9216);

    player.channels = 1;
    player.frameSamples = 1152;             // one MPEG-1 mono frame

    zc.halfDone(true);
    zc.service();
    CHECK(player.writes == 2);
    CHECK(player.where[0] == pcm);
    CHECK(player.count[0] == 1152);
    CHECK(player.where[1] == pcm + 1152);
    CHECK(player.count[1] == 1152);
    /* together they cover the half exactly, and stop before the next half */
    CHECK(player.where[1] + player.count[1] == pcm + zc.halfSamples());

    /* and the same for the second half */
    player.reset();
    zc.halfDone(false);
    zc.service();
    CHECK(player.writes == 2);
    CHECK(player.where[0] == pcm + 2304);
    CHECK(player.where[1] == pcm + 2304 + 1152);
    CHECK(player.where[1] + player.count[1] == pcm + 2 * 2304);
}

static void test_underruns() {
    printf("underruns: a half that was never refilled\n");
    static int16_t pcm[2 * 2304];
    FakePlayer player;
    FakeDriver driver;
    Mp3ZeroCopy<FakePlayer, FakeDriver> zc(player, driver);
    zc.attach(pcm, 9216);

    zc.halfDone(true);
    zc.halfDone(false);                     // nobody served the first request
    CHECK(zc.underruns == 1);
    CHECK(zc.nextHalf == pcm + 2304);       // the newer request wins

    zc.service();
    CHECK(player.where[0] == pcm + 2304);
    zc.halfDone(true);
    CHECK(zc.underruns == 1);               // served in time: unchanged
    zc.service();
    CHECK(zc.underruns == 1);
    CHECK(zc.served == 2);
}

static void test_never_fills_the_playing_half() {
    printf("the DMA's half is never written\n");
    static int16_t pcm[2 * 2304];
    FakePlayer player;
    FakeDriver driver;
    Mp3ZeroCopy<FakePlayer, FakeDriver> zc(player, driver);
    zc.attach(pcm, 9216);
    zc.prime();
    player.reset();

    /* second half played -> DMA reads the first: only addresses >= pcm+2304 */
    zc.halfDone(false);
    zc.service();
    for (int i = 0; i < player.writes; i++) {
        CHECK(player.where[i] >= pcm + 2304);
        CHECK(player.where[i] + player.count[i] <= pcm + 2 * 2304);
    }

    /* first half played -> DMA reads the second: only addresses < pcm+2304 */
    player.reset();
    zc.halfDone(true);
    zc.service();
    for (int i = 0; i < player.writes; i++) {
        CHECK(player.where[i] >= pcm);
        CHECK(player.where[i] + player.count[i] <= pcm + 2304);
    }
}

static void test_unattached_is_inert() {
    printf("before attach(): nothing happens\n");
    FakePlayer player;
    FakeDriver driver;
    Mp3ZeroCopy<FakePlayer, FakeDriver> zc(player, driver);

    CHECK(zc.attach(NULL, 9216) == false);
    CHECK(zc.attach((int16_t *)&driver, 0) == false);
    zc.halfDone(true);
    zc.prime();
    CHECK(zc.service() == 0);
    CHECK(player.writes == 0);
    CHECK(zc.nextHalf == NULL);
}

int main() {
    test_attach_shape();
    test_half_pointers();
    test_mono_two_frames_per_half();
    test_underruns();
    test_never_fills_the_playing_half();
    test_unattached_is_inert();

    if (failures) {
        printf("FAIL: %d check(s)\n", failures);
        return 1;
    }
    printf("PASS\n");
    return 0;
}
