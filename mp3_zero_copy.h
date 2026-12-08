/*
 * Zero-copy handshake between the I2S DMA interrupt and the MP3 decoder.
 *
 * The I2S driver DMAs a double buffer of two halves, one half per MP3 frame. The
 * interrupt only publishes which half is free; the decoding happens in loop(),
 * into exactly that half. No samples are copied anywhere, and nothing is ever
 * decoded into the half the DMA is reading.
 *
 * Templated on the two classes instead of taking function pointers, so this
 * inlines to the same code an hand written version would produce on the target,
 * and the same logic can be instantiated with fakes in ci/zero-copy-test.cpp.
 *
 * Player must provide: setOutputBuffer(int16_t *), tick(), channelCount().
 * Driver must provide: attachBuffer(void *, uint16_t). The half addresses are
 * kept here, from the same attach() call the driver was given.
 */

#ifndef MP3_ZERO_COPY_H
#define MP3_ZERO_COPY_H

#include <stdint.h>
#include <stddef.h>

template <class Player, class Driver>
class Mp3ZeroCopy {
public:
    Mp3ZeroCopy(Player &player, Driver &driver)
        : nextHalf(NULL), frameWanted(false), underruns(0), served(0),
          _player(player), _driver(driver), _pcm(NULL), _halfSamples(0) {}

    /*
     * Hand the decoder's buffer to the driver and remember its shape. Both
     * halves must be whole frames, which is what Adafruit_MP3::sampleBuffer()
     * gives you. Returns false if the driver refused it (alignment, size, or a
     * transfer already running).
     */
    bool attach(int16_t *buffer, uint16_t bytes) {
        if (buffer == NULL || bytes == 0) {
            return false;
        }
        if (!_driver.attachBuffer((void *)buffer, bytes)) {
            return false;
        }
        _pcm = buffer;
        _halfSamples = (uint16_t)(bytes / 2 / sizeof(int16_t));
        nextHalf = buffer;
        frameWanted = false;
        underruns = 0;
        served = 0;
        return true;
    }

    /*
     * DMA callback body. `firstHalfDone` is true for the half transfer interrupt
     * and false for the full one: the half that just finished playing is the one
     * the DMA is not reading, so that is the one worth refilling.
     *
     * If the previous half is still waiting to be filled, it will be played
     * again - count that instead of decoding into the half the DMA is on.
     */
    void halfDone(bool firstHalfDone) {
        if (_pcm == NULL) {
            return;
        }
        int16_t *free = firstHalfDone ? _pcm : _pcm + _halfSamples;
        if (frameWanted) {
            underruns++;
        }
        nextHalf = free;
        frameWanted = true;
    }

    /*
     * Fill one half: a stereo frame is exactly one half, a mono frame is half of
     * it, so two mono frames go into the half. Blocking decode, so this belongs
     * in loop(), not in the interrupt.
     */
    void fillHalf(int16_t *dst, uint16_t samples) {
        _player.setOutputBuffer(dst);
        _player.tick();
        if (_player.channelCount() == 1) {
            _player.setOutputBuffer(dst + samples / 2);
            _player.tick();
        }
    }

    /* Fill both halves, before starting the DMA, so it never plays garbage. */
    void prime() {
        if (_pcm == NULL) {
            return;
        }
        fillHalf(_pcm, _halfSamples);
        fillHalf(_pcm + _halfSamples, _halfSamples);
    }

    /* loop(): serve the half the interrupt published, if there is one. */
    int service() {
        if (!frameWanted) {
            return 0;
        }
        frameWanted = false;
        fillHalf((int16_t *)nextHalf, _halfSamples);
        served++;
        return 1;
    }

    int16_t *buffer() const { return _pcm; }
    uint16_t halfSamples() const { return _halfSamples; }

    /* Written by halfDone(), read by loop(). */
    volatile int16_t *nextHalf;
    volatile bool frameWanted;
    volatile uint32_t underruns;
    uint32_t served;

private:
    Player &_player;
    Driver &_driver;
    int16_t *_pcm;
    uint16_t _halfSamples;
};

#endif
