#include "assembly.h"
#include "Adafruit_MP3.h"
#include "mp3common.h"

#if defined(__SAMD51__) // feather/metro m4

#define WAIT_TC16_REGS_SYNC(x) while(x->COUNT16.SYNCBUSY.bit.ENABLE);

#elif defined(__MK66FX1M0__) || defined(__MK20DX256__) // teensy 3.6

IntervalTimer Adafruit_MP3::_MP3Timer;
uint32_t Adafruit_MP3::currentPeriod;
static void MP3_Handler();

#endif

volatile bool activeOutbuf;
Adafruit_MP3_outbuf outbufs[2];
/*
 * The decoded PCM, as one contiguous block: outSamples[0] is immediately
 * followed by outSamples[1], with no counter in between, so the pair can be
 * handed to I2SClass::attachBuffer() and played without a copy. One array is
 * exactly one MPEG frame at 44.1/48 kHz stereo (2 granules * 576 samples * 2
 * channels * 2 bytes); align it so the DMA and the 32-bit copies in getSamples()
 * are happy.
 */
__attribute__ ((aligned (4))) int16_t outSamples[2][OUTBUF_SIZE];
volatile int16_t *outptr;
/* Set by setOutputBuffer(): decode the next frame there instead of outSamples. */
static int16_t *nextFrame;
static void (*sampleReadyCallback)(int16_t, int16_t);

static void (*changeRateCallback)(uint32_t);

volatile uint8_t channels;

/**
 *****************************************************************************************
 *  @brief      enable the playback timer
 *
 *  @return     none
 ****************************************************************************************/
static inline void enableTimer()
{
#if defined(__SAMD51__) // feather/metro m4
	MP3_TC->COUNT16.CTRLA.reg |= TC_CTRLA_ENABLE;
	WAIT_TC16_REGS_SYNC(MP3_TC)
#elif defined(__MK66FX1M0__) || defined(__MK20DX256__) // teensy 3.6
	Adafruit_MP3::_MP3Timer.begin(MP3_Handler, Adafruit_MP3::currentPeriod);

#elif defined(NRF52)
	MP3_TIMER->TASKS_START = 1;
#endif
}

/**
 *****************************************************************************************
 *  @brief      disable the playback timer
 *
 *  @return     none
 ****************************************************************************************/
static inline void disableTimer()
{
#if defined(__SAMD51__) // feather/metro m4
	MP3_TC->COUNT16.CTRLA.bit.ENABLE = 0;
	WAIT_TC16_REGS_SYNC(MP3_TC)
#elif defined(__MK66FX1M0__) || defined(__MK20DX256__) // teensy 3.6
	Adafruit_MP3::_MP3Timer.end();
#elif defined(NRF52)
	MP3_TIMER->TASKS_STOP = 1;
#endif
}

/**
 *****************************************************************************************
 *  @brief      reset the playback timer
 *
 *  @return     none
 ****************************************************************************************/
#if defined(__SAMD51__) // feather/metro m4
static inline void resetTC (Tc* TCx)
{

	// Disable TCx
	TCx->COUNT16.CTRLA.reg &= ~TC_CTRLA_ENABLE;
	WAIT_TC16_REGS_SYNC(TCx)

	// Reset TCx
	TCx->COUNT16.CTRLA.reg = TC_CTRLA_SWRST;
	WAIT_TC16_REGS_SYNC(TCx)
	while (TCx->COUNT16.CTRLA.bit.SWRST);

}
#endif

static inline void configureTimer()
{
#if defined(__SAMD51__) // feather/metro m4

	NVIC_DisableIRQ(MP3_IRQn);
	NVIC_ClearPendingIRQ(MP3_IRQn);
	NVIC_SetPriority(MP3_IRQn, 0);

	GCLK->PCHCTRL[MP3_GCLK_ID].reg = GCLK_PCHCTRL_GEN_GCLK0_Val | (1 << GCLK_PCHCTRL_CHEN_Pos);
	
	resetTC(MP3_TC);
	
	//configure timer for 44.1khz
	MP3_TC->COUNT16.WAVE.reg = TC_WAVE_WAVEGEN_MFRQ;  // Set TONE_TC mode as match frequency

	MP3_TC->COUNT16.CTRLA.reg |= TC_CTRLA_MODE_COUNT16 | TC_CTRLA_PRESCALER_DIV4;
	WAIT_TC16_REGS_SYNC(MP3_TC)

	MP3_TC->COUNT16.CC[0].reg = (uint16_t)( (SystemCoreClock >> 2) / MP3_SAMPLE_RATE_DEFAULT);
	WAIT_TC16_REGS_SYNC(MP3_TC)

	// Enable the TONE_TC interrupt request
	MP3_TC->COUNT16.INTENSET.bit.MC0 = 1;

#elif defined(NRF52)

	NVIC_DisableIRQ(MP3_IRQn);
	NVIC_ClearPendingIRQ(MP3_IRQn);
	NVIC_SetPriority(MP3_IRQn, 15);

	disableTimer();
	MP3_TIMER->MODE = 0; //timer mode
	MP3_TIMER->BITMODE = 0; //16 bit mode
	MP3_TIMER->PRESCALER = 0; //no prescale
	MP3_TIMER->CC[0] = 16000000UL/MP3_SAMPLE_RATE_DEFAULT;
	MP3_TIMER->EVENTS_COMPARE[0] = 0;
	MP3_TIMER->TASKS_CLEAR = 1;

	MP3_TIMER->INTENSET = (1UL << 16); //enable compare 0 interrupt

#elif defined(__MK66FX1M0__) || defined(__MK20DX256__) // teensy 3.6
	float sec = 1.0 / (float)MP3_SAMPLE_RATE_DEFAULT;
	Adafruit_MP3::currentPeriod = sec * 1000000UL;
#endif
}

static inline void acknowledgeInterrupt()
{
#if defined(__SAMD51__) // feather/metro m4
	if (MP3_TC->COUNT16.INTFLAG.bit.MC0 == 1) {
		MP3_TC->COUNT16.INTFLAG.bit.MC0 = 1;
	}

#elif defined(NRF52)
	MP3_TIMER->EVENTS_COMPARE[0] = 0;
	MP3_TIMER->TASKS_CLEAR = 1;
#endif
}

static inline void updateTimerFreq(uint32_t freq)
{
	/*
	 * The owner of the audio clock is told about a rate change on every
	 * platform, not only on the ones whose timer this file drives.
	 */
	if (changeRateCallback != NULL) {
		changeRateCallback(freq);
	}

	disableTimer();

#if defined(__SAMD51__) // feather/metro m4
	MP3_TC->COUNT16.CC[0].reg = (uint16_t)( (SystemCoreClock >> 2) / freq);
	WAIT_TC16_REGS_SYNC(MP3_TC);
#elif defined(__MK66FX1M0__) || defined(__MK20DX256__) // teensy 3.6
	float sec = 1.0 / (float)freq;
	Adafruit_MP3::currentPeriod = sec * 1000000UL;

#elif defined(NRF52)

	MP3_TIMER->CC[0] = 16000000UL/freq;

#endif

	enableTimer();
}

/**
 *****************************************************************************************
 *  @brief      Begin the mp3 player. This initializes the playback timer and necessary interrupts.
 *
 *  @return     true if the decoder was allocated
 ****************************************************************************************/
bool Adafruit_MP3::begin()
{	
	sampleReadyCallback = NULL;
	bufferCallback = NULL;

#ifdef __STM32F1__

#else
	configureTimer();
#endif

	if ((hMP3Decoder = MP3InitDecoder()) == 0)
	{
		return false;
	}
	else return true;
}

/**
 *****************************************************************************************
 *  @brief      Set the function the player will call when it's buffers need to be filled. 
 *				Care must be taken to ensure that the callback function is efficient.
 *				If the callback takes too long to fill the buffer, playback will be choppy
 *
 *	@param		fun_ptr the pointer to the callback function. This function must take a pointer
 *				to the location the bytes will be written, as well as an integer that represents
 *				the maximum possible bytes that can be written. The function should return the 
 *				actual number of bytes that were written.
 *
 *  @return     none
 ****************************************************************************************/
void Adafruit_MP3::setBufferCallback(int (*fun_ptr)(uint8_t *, int)){ bufferCallback = fun_ptr; }

/**
 *****************************************************************************************
 *  @brief      Set the function that the player will call when the playback timer fires.
 *				The callback is called inside of an ISR, so it should be short and efficient.
 *				This will usually just be writing samples to the DAC.
 *
 *	@param		fun_ptr the pointer to the callback function. The function must take two 
 *				unsigned 16 bit integers. The first argument to the callback will be the
 *				left channel sample, and the second channel will be the right channel sample.
 *				If the played file is mono, only the left channel data is used.
 *
 *  @return     none
 ****************************************************************************************/
void Adafruit_MP3::setSampleReadyCallback(void (*fun_ptr)(int16_t, int16_t)) { sampleReadyCallback = fun_ptr; }



void Adafruit_MP3::setChangeRateCallback(void (*fun_ptr)(uint32_t)) { changeRateCallback = fun_ptr; }

/**
 *****************************************************************************************
 *  @brief      The decoded PCM, as one contiguous block of two halves.
 *
 *  @return     pointer to the first sample of the first half
 ****************************************************************************************/
int16_t *Adafruit_MP3::sampleBuffer()
{
	return &outSamples[0][0];
}

/**
 *****************************************************************************************
 *  @brief      Size of that block, i.e. both halves, in bytes.
 *
 *  @return     bytes
 ****************************************************************************************/
uint16_t Adafruit_MP3::sampleBufferBytes()
{
	return (uint16_t)sizeof(outSamples);
}

/**
 *****************************************************************************************
 *  @brief      Channel count of the frame being played: 1 (mono) or 2 (stereo).
 *				Meaningful once playback has started.
 *
 *  @return     number of channels
 ****************************************************************************************/
uint8_t Adafruit_MP3::channelCount()
{
	return channels;
}

/**
 *****************************************************************************************
 *  @brief      Samples per channel in the frame just decoded.
 *
 *  @return     number of samples per channel
 ****************************************************************************************/
uint16_t Adafruit_MP3::frameSamples()
{
	return frameLen;
}

/**
 *****************************************************************************************
 *  @brief      Sample rate of the stream, from the last frame header.
 *
 *  @return     sample rate in Hz
 ****************************************************************************************/
uint32_t Adafruit_MP3::sampleRate()
{
	return (uint32_t)sampRate;
}

/**
 *****************************************************************************************
 *  @brief      Decode one frame into dst, for a caller that owns its output
 *				memory. The input buffer is refilled through the buffer callback when
 *				it runs low, exactly as in tick().
 *
 *	@param		dst OUTBUF_SIZE samples, 4-byte aligned
 *
 *  @return     0 when a frame was written, 1 while the first frame header is
 *				still being looked for, or a negative ERR_MP3_* code
 ****************************************************************************************/
int Adafruit_MP3::decodeFrame(int16_t *dst)
{
	nextFrame = dst;
	return tick();
}

/**
 *****************************************************************************************
 *  @brief      Ask the next tick() to decode into dst instead of the internal
 *				buffer, so the caller can play that memory directly with the I2S DMA.
 *				Consumed by one tick(); NULL goes back to internal buffering.
 *
 *	@param		dst where the next frame goes, or NULL
 *
 *  @return     none
 ****************************************************************************************/
void Adafruit_MP3::setOutputBuffer(int16_t *dst)
{
	nextFrame = dst;
}

/**
 *****************************************************************************************
 *  @brief      Play an mp3 file. This function resets the buffers and should only be used
 *				when beginning playback of a new mp3 file. If playback has been stopped
 *				and you would like to resume playback at the current location, use Adafruit_MP3::resume instead.
 *
 *  @return     none
 ****************************************************************************************/
void Adafruit_MP3::play()
{
	bytesLeft = 0;
	activeOutbuf = 0;
	readPtr = inBuf;
	writePtr = inBuf;
	nextFrame = NULL;
	
	outbufs[0].count = 0;
	outbufs[1].count = 0;
	playing = false;

    if(bufferCallback != NULL){

            int bytesRead = bufferCallback(writePtr, 10);
            writePtr += bytesRead;
            bytesLeft += bytesRead;

    }
    // TODO: optimize this to read a full buffer from start.
        int id3 = 0;
        if (inBuf[0]=='I' && inBuf[1]=='D' && inBuf[2]=='3' &&
                inBuf[3]<0xff && inBuf[4]<0xff &&
                inBuf[6]<0x80 && inBuf[7]<0x80 &&
                inBuf[8]<0x80 && inBuf[9]<0x80)
        {
            // bytes 6-9:offset of maindata, with bit.7=0:
            id3 =   ((inBuf[6] & 0x7f) << 21) |
                    ((inBuf[7] & 0x7f) << 14) |
                    ((inBuf[8] & 0x7f) <<  7) |
                     (inBuf[9] & 0x7f);
        }
        else id3=0;
        // read and discard ID3 header if there is one.
        if (id3) {
            int id3_size = id3 & 0xfffffe00;
            id3_size -=10; // We already read 10 bytes, we need to read and discard the rest.
            writePtr = inBuf;
            bytesLeft = 0;

            if(bufferCallback != NULL){
                    while (id3_size){
                        				int bytesToRead = min(id3_size, (int)(inbufend - writePtr));
                        id3_size -= bufferCallback(writePtr, bytesToRead);
                        writePtr = inBuf;
                        bytesLeft = 0;
                    }
            }
        }
        // No ID3, just finish filling the buffer.
        else {
            if(bufferCallback != NULL){
                        int bytesRead = bufferCallback(writePtr, inbufend - writePtr);
                        writePtr += bytesRead;
                        bytesLeft += bytesRead;
            }
        }
	//start the playback timer
	enableTimer();
#if defined(__STM32F1__)

#elif defined(__SAMD51__) || defined(NRF52) // feather/metro m4
	NVIC_EnableIRQ(MP3_IRQn);
#endif
}

/**
 *****************************************************************************************
 *  @brief      Stop playback. This function stops the playback timer.
 *
 *  @return     none
 ****************************************************************************************/
void Adafruit_MP3::stop()
{
	disableTimer();
}

/**
 *****************************************************************************************
 *  @brief      Pause playback. Same as stop(); this is the name Adafruit_MP3 uses.
 *
 *  @return     none
 ****************************************************************************************/
void Adafruit_MP3::pause()
{
	stop();
}

/**
 *****************************************************************************************
 *  @brief      Resume playback. This function re-enables the playback timer. If you are
 *				starting playback of a new file, use Adafruit_MP3::play instead
 *
 *  @return     none
 ****************************************************************************************/
void Adafruit_MP3::resume()
{
	enableTimer();
}

/*
 * Kept as it was, even though play() has its own inline ID3 skip. It comes
 * from the Helix original, and the two skip distances are not the same.
 */
/**
 *****************************************************************************************
 *  @brief      Get the number of bytes until the end of the ID3 tag.
 *
 *	@param		readPtr current read pointer
 *
 *  @return     none
 ****************************************************************************************/
int Adafruit_MP3::findID3Offset(uint8_t *readPtr)
{
	char header[10];
	memcpy(header, readPtr, 10);
	//http://id3.org/id3v2.3.0#ID3v2_header
	if(header[0] == 0x49 && header[1] == 0x44 && header[2] == 0x33 && header[3] < 0xFF){
		//this is a tag
		uint32_t sz = ((uint32_t)header[6] << 23) | ((uint32_t)header[7] << 15) | ((uint32_t)header[8] << 7) | header[9];
		return sz;
	}
	else{
		//this is not a tag
		return 0;
	}
}

/**
 *****************************************************************************************
 *  @brief      The main loop of the mp3 player. This function should be called as fast as
 *				possible in the loop() function of your sketch. This checks to see if the
 *				buffers need to be filled, and calls the buffer callback function if necessary.
 *				It also calls the functions to decode another frame of mp3 data.
 *
 *  @return     0 when nothing had to be done or a frame was decoded, 1 while the
 *				first frame header is still being looked for, or a negative
 *				ERR_MP3_* code from the decoder
 ****************************************************************************************/
int Adafruit_MP3::tick(){
	noInterrupts();
	if(outbufs[activeOutbuf].count == 0 && outbufs[!activeOutbuf].count > 0){
		//time to swap the buffers
		activeOutbuf = !activeOutbuf;
		outptr = outSamples[activeOutbuf];
	}
	interrupts();
	
	//if we are running out of samples, and don't yet have another buffer ready, get busy.
	if(outbufs[activeOutbuf].count < OUT_BUFFER_LOWER_THRESH && outbufs[!activeOutbuf].count <= (OUTBUF_SIZE - 1152)){
		
		/*
		 * Move any leftover bytes to the beginning of the buffer, but place them so
		 * that writePtr - the address bufferCallback() fills - lands on a 4-byte
		 * boundary. SdFat then hands whole sectors straight to the SDIO DMA; a
		 * misaligned destination makes SdioF1 fall back to one transfer per sector
		 * through its 512-byte scratch buffer plus a byte copy. bytesLeft is a
		 * frame-boundary remainder (e.g. 417/418-byte frames), so without this the
		 * write pointer is misaligned most of the time. The padding bytes in front
		 * of readPtr are never read by the decoder.
		 */
		uint8_t *alignedBase = inBuf + ((4 - (bytesLeft & 3)) & 3);
		if(readPtr != alignedBase && bytesLeft < IN_BUFFER_LOWER_THRESH){
			memmove(alignedBase, readPtr, bytesLeft);
			readPtr = alignedBase;
			writePtr = alignedBase + bytesLeft;
		}
		
		//get more data from the user application
		/*
		 * TODO: this should set a flag and stop playing when the file runs out of data.
		 */
		if(bufferCallback != NULL){
			if(inbufend - writePtr > 0){
				int bytesRead = bufferCallback(writePtr, inbufend - writePtr);
				writePtr += bytesRead;
				bytesLeft += bytesRead;
			}
		}
		
		MP3FrameInfo frameInfo;
		int err, offset;
		
		if(!playing){
			/* Find start of next MP3 frame. Assume EOF if no sync found. */
			offset = MP3FindSyncWord((unsigned char *)readPtr, bytesLeft);
			if(offset >= 0){
				readPtr += offset;
				bytesLeft -= offset;
			}
			
							err = MP3GetNextFrameInfo(hMP3Decoder, &frameInfo, (unsigned char *)readPtr);
				if(err != ERR_MP3_INVALID_FRAMEHEADER){
				    if(frameInfo.samprate != sampRate)
				    {
				        sampRate = frameInfo.samprate;
						updateTimerFreq(sampRate);

				    }
					playing = true;
					channels = frameInfo.nChans;
					if(frameInfo.nChans != 0)
						frameLen = (uint16_t)(frameInfo.outputSamps / frameInfo.nChans);
				}
			return 1;
		}
		
					offset = MP3FindSyncWord((unsigned char *)readPtr, bytesLeft);
		if(offset >= 0){
			readPtr += offset;
			bytesLeft -= offset;
			/*
			 * Fill the caller's buffer if it asked for the next frame there
			 * (zero-copy playback), otherwise the inactive outbuffer. In the
			 * first case the sample count is not ours to track: the caller knows
			 * the frame is whole, and outbufs[] stays at zero so the swap logic
			 * below leaves it alone.
			 */
			int16_t *dst = nextFrame;
			nextFrame = NULL;
			bool direct = (dst != NULL);
			if(!direct) dst = outSamples[!activeOutbuf] + outbufs[!activeOutbuf].count;

			err = MP3Decode(hMP3Decoder, &readPtr, (int*) &bytesLeft, dst, 0);
			MP3DecInfo *mp3DecInfo = (MP3DecInfo *)hMP3Decoder;
			frameLen = (uint16_t)(mp3DecInfo->nGrans * mp3DecInfo->nGranSamps);
			if(!direct)
				outbufs[!activeOutbuf].count += mp3DecInfo->nGrans * mp3DecInfo->nGranSamps * mp3DecInfo->nChans;

			if (err) {
				return err;
			}
		}
		// If the buffer got empty while decoding, switch it.
	    noInterrupts();
	    if(outbufs[activeOutbuf].count == 0 && outbufs[!activeOutbuf].count > 0){
	        	    //time to swap the buffers
	    activeOutbuf = !activeOutbuf;
	    outptr = outSamples[activeOutbuf];
	    }
	    interrupts();
	}
	return 0;
}

/**
 *****************************************************************************************
 *  @brief      Copy ready samples into dst, up to num. For a driver that fills
 *				its own DMA buffer; call it from the transfer interrupt. It copies
 *				nothing when no samples are ready, so a late call underruns quietly.
 *
 *	@param		dst  where to copy the samples
 *	@param		num  how many samples to copy at most
 *
 *  @return     none
 ****************************************************************************************/
void Adafruit_MP3::getSamples(volatile int16_t * dst ,volatile uint16_t num)
{
    //rewrite this to use a single circular buffer as output from mp3 decoder.
    int32_t count = outbufs[activeOutbuf].count;
    if(count >= 2){
        if (count < num) num = count;
        //memcpy((void *)pointer,(const void *) outptr, num*2);
        //Serial.print("Copying ");
        //Serial.print(num,DEC);
        //Serial.print(" bytes :");
        //uint32_t start_time = micros();
        if ( ((uintptr_t)dst & 3) || ((uintptr_t)outptr & 3) ){
            volatile int16_t * outptr_ = outptr;
            register uint16_t i = num/8;
            while ( i-- ) { // do 8 uint16_t copies, is much faster than single byte copy
                 *dst++ = *outptr++; *dst++ = *outptr++; *dst++ = *outptr++; *dst++ = *outptr++;
                 *dst++ = *outptr++; *dst++ = *outptr++; *dst++ = *outptr++; *dst++ = *outptr++;
            }
        }
        else {
            volatile uint32_t * dst_ = (volatile uint32_t *)dst;
            volatile uint32_t * outptr_ = (volatile uint32_t *)outptr;
            register uint16_t i = num/16;
            while ( i-- ) { // do 8 uint32_t copies, is much faster than single byte copy
                *dst_++ = *outptr_++; *dst_++ = *outptr_++; *dst_++ = *outptr_++; *dst_++ = *outptr_++;
                *dst_++ = *outptr_++; *dst_++ = *outptr_++; *dst_++ = *outptr_++; *dst_++ = *outptr_++;
            }
        }

        /*
        for (uint16_t i = 0; i < num; i++) {
            dst[i] = outptr[i];
        }
        */
        //Serial.println(micros()-start_time,DEC);
        outptr += num;
        outbufs[activeOutbuf].count -= num;
    }
}

/**
 *****************************************************************************************
 *  @brief      The IRQ function that gets called whenever the playback timer fires.
 *
 *  @return     none
 ****************************************************************************************/
#if defined(NRF52)
extern "C" {
#endif
void MP3_Handler()
{
	//disableTimer();
	
	if(outbufs[activeOutbuf].count >= channels){
		//it's sample time!
		if(sampleReadyCallback != NULL){
			if(channels == 1)
				sampleReadyCallback(*outptr, 0);
			else
				sampleReadyCallback(*outptr, *(outptr + 1));
			
			//increment the read position and decrement the remaining sample count
			outptr += channels;
			outbufs[activeOutbuf].count -= channels;
		}
	}
		
	//enableTimer();

	acknowledgeInterrupt();
}
#if defined(NRF52)
}
#endif
