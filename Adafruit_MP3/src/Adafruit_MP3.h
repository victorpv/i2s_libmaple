#ifndef LIB_ADAFRUIT_MP3_H
#define LIB_ADAFRUIT_MP3_H

#include "Arduino.h"

#if defined(__SAMD51__) || defined(__MK66FX1M0__) || defined(__MK20DX256__)|| defined(NRF52)
#define ARM_MATH_CM4
#endif

#include "math.h"
#include "mp3dec.h"

//TODO: decide on a reasonable buffer size
#if defined(NRF52)
#define OUTBUF_SIZE (2500)
#define INBUF_SIZE (768)

#define IN_BUFFER_LOWER_THRESH (1 * 1024)
#define OUT_BUFFER_LOWER_THRESH (1 * 1024)
#else
#define OUTBUF_SIZE (2 * 1152)
#define INBUF_SIZE (6 * 512)

#define IN_BUFFER_LOWER_THRESH (1 * 1024)
#define OUT_BUFFER_LOWER_THRESH (4 * 1152)
#endif

#define MP3_SAMPLE_RATE_DEFAULT 44100

#if defined(__SAMD51__) // feather/metro m4

#define MP3_TC TC2
#define MP3_IRQn TC2_IRQn
#define MP3_Handler TC2_Handler
#define MP3_GCLK_ID TC2_GCLK_ID

#elif defined(NRF52)

#define MP3_TIMER NRF_TIMER1
#define MP3_IRQn TIMER1_IRQn
#define MP3_Handler TIMER1_IRQHandler

#endif

/*
 * Bookkeeping only: the samples live in Adafruit_MP3::outSamples, which is one
 * contiguous block so that both frames can be handed to a DMA as they are. A
 * sample array between the two counters would put 4 bytes in the middle of the
 * block and make each half a separate, unaligned-for-DMA buffer.
 */
struct Adafruit_MP3_outbuf {
	volatile int count;
};

/*
 * Fixed-point MP3 decoder for microcontrollers. It needs no audio driver and
 * no timer of its own: it takes MP3 bytes from a callback and gives the PCM
 * back in whichever of these ways suits the project.
 *
 *   pull       getSamples(buf, n) copies the samples that are ready into a
 *              buffer of your own; call it from your transfer interrupt.
 *   zero copy  setOutputBuffer(dst) or decodeFrame(dst) writes the next frame
 *              straight into memory your DMA plays from; no copy at all.
 *   callback   setSampleReadyCallback(cb) hands out one stereo frame per
 *              playback timer interrupt.
 *
 * With the I2S library, pass sampleBuffer() to I2SClass::attachBuffer(), then
 * setOutputBuffer() from loop(). Mp3ZeroCopy in mp3_zero_copy.h does the
 * handshake for you.
 *
 * The decoder state and the output buffer are static, so play one file at a
 * time and use one instance.
 */
class Adafruit_MP3 {
public:
	Adafruit_MP3() : hMP3Decoder() { inbufend = (inBuf + INBUF_SIZE); }
	~Adafruit_MP3() { MP3FreeDecoder(hMP3Decoder); };
	bool begin();
	void setBufferCallback(int (*fun_ptr)(uint8_t *, int));
	void setSampleReadyCallback(void (*fun_ptr)(int16_t, int16_t));
	/*
	 * Copy ready samples into dst, up to num. For a driver that fills its own
	 * DMA buffer; call it from the transfer callback. It copies nothing when
	 * the decoder has no samples ready, so a late callback underruns quietly
	 * instead of blocking the interrupt.
	 */
	void getSamples(volatile int16_t * ,volatile uint16_t);
	/*
	 * Called when the sample rate of the stream changes, so the output clock
	 * can follow it (I2SClass::setSampleRate, for example).
	 */
	void setChangeRateCallback(void (*fun_ptr)(uint32_t));
	/*
	 * The two decoded frames, contiguous and 4-byte aligned: two OUTBUF_SIZE
	 * halves, each exactly one MPEG frame at 44.1/48 kHz stereo. Sized to be
	 * passed straight to I2SClass::attachBuffer().
	 */
	int16_t *sampleBuffer();
	uint16_t sampleBufferBytes();
	/*
	 * 1 or 2, from the frame header; valid once playback has started (after the
	 * first tick() following play()).
	 */
	uint8_t channelCount();
	/*
	 * Samples per channel in the frame just decoded, so all of them for mono:
	 * 1152 for MPEG-1, 576 for MPEG-2 and MPEG-2.5. Valid once playback has
	 * started.
	 */
	uint16_t frameSamples();
	/*
	 * Sample rate of the stream, from the last frame header. Starts at
	 * MP3_SAMPLE_RATE_DEFAULT.
	 */
	uint32_t sampleRate();
	/*
	 * Decode one frame into dst: the whole decoder for a caller that owns its
	 * output memory and needs neither the timer nor the callbacks. Refills the
	 * input buffer through setBufferCallback() when it runs low.
	 * 0 when a frame was written to dst, 1 while the first frame header is
	 * still being looked for, negative ERR_MP3_* on a bad frame.
	 */
	int decodeFrame(int16_t *dst);
	/*
	 * Decode the next frame into dst instead of the internal half, so the caller
	 * can point the decoder at the memory the I2S DMA is about to read from.
	 * Consumed by the next tick(); NULL returns to internal buffering. A single
	 * pointer store, so it is safe to call from an ISR. play() resets it.
	 */
	void setOutputBuffer(int16_t *dst);
	void play();
	void stop();
	/* Same as stop(); named after Adafruit_MP3, which has no stop(). */
	void pause();
	void resume();
	
	int tick();

#if defined(__MK66FX1M0__) || defined(__MK20DX256__) // teensy 3.6
	static IntervalTimer _MP3Timer;
	static uint32_t currentPeriod;
#endif
	
private:
#if defined(__SAMD51__) // feather/metro m4
	Tc *_tc;
#endif
	HMP3Decoder hMP3Decoder;
	
	volatile int bytesLeft;
	int32_t sampRate = MP3_SAMPLE_RATE_DEFAULT;
	uint16_t frameLen = 0;
	uint8_t *readPtr;
	uint8_t *writePtr;
	/*
	 * Pinned to a 4-byte boundary on purpose. SdFat hands a sector read straight to
	 * the SDIO DMA (SdioCard::readBlocks) only when the destination is word
	 * aligned; otherwise every sector is bounced through the driver's 512-byte
	 * scratch buffer and copied. Member order happens to align this today, but
	 * nothing enforces it, so state it.
	 */
	__attribute__ ((aligned (4))) uint8_t inBuf[INBUF_SIZE];
	uint8_t *inbufend;
	bool playing = false;
	
	int (*bufferCallback)(uint8_t *, int);
	int findID3Offset(uint8_t *readPtr);
	
};

#endif
