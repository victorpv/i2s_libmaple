/******************************************************************************
 * The MIT License
 *
 * Copyright (c) 2017 Victor Perez.
 *
 * Permission is hereby granted, free of charge, to any person
 * obtaining a copy of this software and associated documentation
 * files (the "Software"), to deal in the Software without
 * restriction, including without limitation the rights to use, copy,
 * modify, merge, publish, distribute, sublicense, and/or sell copies
 * of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
 * MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS
 * BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN
 * ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
 * CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 *****************************************************************************/
/**
 *  \file I2S.h
 *  \brief Header file for an i2s port library for stm32duino libmaple based core
 *  	Probably works on the original libmaple, but has not been tested.
 */
 
 /*
* Todo: should confirm if the board has 3 SPI ports, since those are the only that
	 support i2s in ports 2 and 3.
 */

#ifndef _I2S_H_INCLUDED
	#define _I2S_H_INCLUDED
	
	#include <libmaple/spi.h>
	#include <libmaple/dma.h>
	#include <wirish.h>

    struct i2s_pins {
        uint8 i2s_ws; //nss;
        uint8 i2s_ck; //sck;
        uint8 i2s_mck;
        uint8 i2s_sd; //mosi;
    };
	
    //size of each buffer in bytes (there are 2)
    /*
     * Driver RAM is 2 * I2S_BUFFER_SIZE bytes, so this is the knob to turn on a
     * RAM-tight target: 1152 (the default) is one MP3 granule pair, 576 halves
     * both the RAM and the interval between buffer callbacks.
     *
     * It must be a whole number of 32-bit words, both because that is how the
     * buffer is declared and because the DMA arithmetic is done in halfwords.
     * Override it from the build (-DI2S_BUFFER_SIZE=576) or here; a #define in
     * a sketch does not reach the library, which is compiled separately.
     *
     * 0 is allowed: it removes the internal buffer entirely, for applications
     * that hand the driver their own memory with attachBuffer().
     */
	#ifndef I2S_BUFFER_SIZE
	#define I2S_BUFFER_SIZE 1152
	#endif
    static_assert(I2S_BUFFER_SIZE % 4 == 0, "I2S_BUFFER_SIZE must be a multiple of 4 bytes");

    static constexpr uint32_t MIN_SAMPLE_RATE = 8000;
    static constexpr uint32_t MAX_SAMPLE_RATE = 192000;
	
	typedef enum {
		I2S_PHILIPS_MODE = SPI_I2SCFGR_I2SSTD_PHILLIPS,
		I2S_RIGHT_JUSTIFIED_MODE = SPI_I2SCFGR_I2SSTD_LSB,
		I2S_LEFT_JUSTIFIED_MODE = SPI_I2SCFGR_I2SSTD_MSB,
		I2S_PCM_MODE = SPI_I2SCFGR_I2SSTD_PCM
	} i2s_mode_t;
	

	
	class I2SClass : public Stream
	{
		public:
		I2SClass(spi_dev *dev);
		~I2SClass(void);
	    volatile dma_irq_cause event;
		
		int begin(int mode, long sampleRate, int bitsPerSample, bool masterClock = false);
		// Slave mode
		int begin(int mode, int bitsPerSample);
		/*
		 *  This block of functions is extra
		 *  to allow the user code to write directly to the i2s buffer,
		 *  and start/stop/pause tx/rx at any time.
		 */
		const void * bufferPtr(){return _xf_buf;}; //returns the pointer to the start of the double buffer.
		uint16_t bufferSize(){return _xf_halfBytes * 2;}; // returns the size in bytes of the double buffer.
		uint16_t halfBufferSize(){return _xf_halfBytes;}; // returns the size in bytes of one of the two buffers.
		/*
		 * Use a caller owned double buffer instead of the internal one.
		 * bytes is the total size of both halves (2 x half). The pointer must be
		 * 4-byte aligned, each half a whole number of 32-bit words, and the memory
		 * must stay alive and reserved for the driver until stop()/end().
		 * Only valid while no transfer is in flight.
		 */
		/*
		 * begin() latches nothing about the buffer: every size and address is read
		 * when start() programs the DMA, so attaching after begin() and before
		 * start() is the normal order (that is what mp3_test.ino does).
		 */
		bool attachBuffer(void *buffer, uint16_t bytes);
		bool useInternalBuffer();
		inline void circularMode(const bool &circular){_circular = circular;};
		bool start(bool isTX);
		bool stop();
		bool pause(bool pause);
		bool setSampleRate(long sampleRate, bool masterClock = false);

		void end();
		
		// from Stream
		virtual int available();
		virtual int read();
		virtual int peek();
		virtual void flush();
		
		// from Print

		virtual size_t write(uint8_t);
		virtual size_t write(const uint8_t *buffer, size_t size);
		
		virtual size_t availableForWrite();
		
		int read(void* buffer, size_t size);
		
		size_t write(int16_t);
		size_t write(int32_t);
		size_t write(const void *buffer, size_t size);
		
		void onReceive(void(*)(void));
		void onTransmit(void(*)(void));
		
		private:
		long _sampleRate;
		dma_channel _i2sRxDmaChannel, _i2sTxDmaChannel;
		dma_dev *_i2sDmaDev;
		spi_dev *_i2s_d;
		uint8_t _state;
		bool _circular;
		
		uint8_t _width;
		
		volatile uint8_t _xf_active;
		volatile uint8_t _xf_pending;
		volatile uint32_t _xf_offset;

		uint8_t *_xf_buf;       // the double buffer in use: the array below, or caller memory
		uint16_t _xf_halfBytes; // bytes in one of the two halves

		inline uint8_t *xfHalf(uint32_t index) const { return _xf_buf + index * _xf_halfBytes; }

#if I2S_BUFFER_SIZE > 0
		// 4-byte aligned so the DMA and the word-at-a-time copies in the decoder glue never need a fixup
		uint32_t _xf_data[2][I2S_BUFFER_SIZE / sizeof(uint32_t)] __attribute__((aligned(4))); // I2S_BUFFER_SIZE is in bytes, so need to divide by 4 for words
#endif
		
		void (*_receiveCallback)(void) = NULL;
		void (*_transmitCallback)(void) = NULL;
		void (*_eventCallback)(void) = NULL;
		
		/*
		 * Internal transfer plumbing.  Every one of these is a piece of the
		 * double-buffer handshake that used to be copy-pasted into each Stream
		 * method; sharing them keeps a single implementation of the DMA setup
		 * and of the buffer index flip.
		 */
		bool _applyFormat(int mode, int bitsPerSample, uint16_t &i2scfgr);
		int _beginCommon(uint16_t i2scfgr, uint16_t i2spr, bool masterClock);
		bool _enterDirection(bool isTX);
		void _dmaStartTx(uint32_t xf_index);
		void _dmaStartRx(uint32_t xf_index);
		void _rxArm();
		
		static void _i2s2EventCallback(void);
#ifdef BOARD_HAVE_SPI3
		static void _i2s3EventCallback(void);
#endif
		void EventCallback(void);
	};
	
	
	#if I2S_INTERFACES_COUNT > 0
		//Nothing here since we are not creating any object by default. extern I2SClass I2S;
	#endif
	
#endif
