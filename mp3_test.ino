/*
 This example decodes an MP3 file from an SD card and plays it through an I2S
 amplifier (MAX98357A). It is the STM32F1 test sketch for the I2S library.

 Two output paths, picked with MP3_ZERO_COPY below:

   1  the decoder's frame buffer is attached to the I2S driver, so the DMA reads
      the decoder's output directly and no PCM is copied at all. The DMA
      callback only says which half is free and sets a flag; loop() does the
      decoding (see mp3_zero_copy.h). An underrun counter reports halves that
      finished before the previous one had been refilled.

   0  the previous path: the I2S callback copies decoded samples into the
      built-in DMA buffer with Adafruit_MP3::getSamples().

 Circuit: STM32F103 with I2S on SPI2 + MAX98357A, SD card on SDIO.
*/

#include <SdioF1.h> //#include <SdFat.h>
#include "./I2S.h"
I2SClass I2S (SPI2);

#include "./Adafruit_MP3/src/Adafruit_MP3.h"
#include "mp3_zero_copy.h"

#define VOLUME_MAX 1023

/*
 * 1: play straight out of the decoder's buffer (no copy).
 * 0: copy decoded samples into the I2S buffer, as before.
 * Can also be set from the command line: -DMP3_ZERO_COPY=0.
 */
#ifndef MP3_ZERO_COPY
#define MP3_ZERO_COPY 1
#endif

const char *filename = "test.mp3";
SdFat SD;
File dataFile;
Adafruit_MP3 player;

#if MP3_ZERO_COPY
/* The half handshake, in a header so it can be tested on a PC (ci/host-tests.sh). */
Mp3ZeroCopy<Adafruit_MP3, I2SClass> zc(player, I2S);
#else
volatile uint16_t buffersize16;
volatile int16_t * bufferptr;
volatile bool getNextFrame;
#endif

#if MP3_ZERO_COPY
/*
 * Half done: the half that just finished playing is the free one. The handler
 * only publishes it and sets a flag - loop() fills it, because a decode takes
 * about a millisecond and a half lasts 26 ms at 44.1 kHz.
 */
void i2sCallback() {
    switch(I2S.event){
    case DMA_TRANSFER_HALF_COMPLETE:   // first half played, DMA is on the second
        zc.halfDone(true);
        break;
    case DMA_TRANSFER_COMPLETE:        // second half played, DMA wrapped
        zc.halfDone(false);
        break;
    default:
        break;
    }
}
#else
void i2sCallback() {
    volatile uint16_t offset;
    switch(I2S.event){
    case DMA_TRANSFER_COMPLETE:
        //Serial.println(micros());
        offset = buffersize16/2;
        break;
    case DMA_TRANSFER_HALF_COMPLETE:
        offset = 0;
        getNextFrame = true;
        break;
    default:
        return;
    }
    //fill the corresponding half buffer
    player.getSamples(&bufferptr[offset], buffersize16/2);
}
#endif

void rateCallback(uint32_t rate) {
    I2S.setSampleRate(rate);
}

int getMoreData(uint8_t *writeHere, int thisManyBytes){
  int bytesRead = 0;
  if (thisManyBytes > 512) thisManyBytes = 512*(thisManyBytes/512); // read whole sectors at once
  //int toRead = min(thisManyBytes, 1024); //limit the number of bytes we can read at a time so the file isn't interrupted
  if(dataFile.available()){
    bytesRead += dataFile.read(writeHere, thisManyBytes);
  }
  return bytesRead;
}

// the setup routine runs once when you press reset:
void setup() {

  // Open serial communications and wait for port to open:
  Serial.begin(9600);
  while (!Serial) {
    ; // wait for serial port to connect. Needed for native USB port only
  }
  if (!I2S.begin(I2S_LEFT_JUSTIFIED_MODE, MP3_SAMPLE_RATE_DEFAULT, 16)) {
      Serial.println("Failed to initialize I2S!");
      while (1); // do nothing
    }
#if !MP3_ZERO_COPY
  buffersize16 = I2S.bufferSize()/2; //This function returns size in bytes, /2 for int16_t
  bufferptr = (int16_t *)I2S.bufferPtr();
#endif
  I2S.onTransmit(i2sCallback);


  Serial.println("Native MP3 decoding!");
  Serial.print("Initializing SD card...");

  // see if the card is present and can be initialized:
#if defined(__MK66FX1M0__) || defined(__MK20DX256__)  // teensy 3.6 or 3.1/2
  analogWriteResolution(12);
  while (!SD.begin(chipSelect)) {
#else
  while (!SD.begin()) {
#endif
    Serial.println("Card failed, or not present");
    delay(2000);
  }
  Serial.println("card initialized.");

  dataFile = SD.open(filename);
  if(!dataFile){
    Serial.println("could not open file!");
    while(1);
  }

  player.begin();

  //do this when there are samples ready
  //player.setSampleReadyCallback(writeDacs);

  //do this when more data is required
  player.setBufferCallback(getMoreData);
  player.setChangeRateCallback(rateCallback);

  player.play();

#if MP3_ZERO_COPY
  /*
   * Point the driver at the decoder's frame buffer. It is one contiguous
   * 9216-byte block: two 4608-byte halves, one MP3 frame each, so the DMA can
   * play it as it is. begin() latches nothing about the buffer - every size is
   * read when start() programs the DMA - so attaching here is fine.
   */
  if (!zc.attach(player.sampleBuffer(), player.sampleBufferBytes())) {
      Serial.println("attachBuffer() refused the decoder buffer!");
      while (1);
  }

  /*
   * Read the first frame header (this decodes nothing and sets the sample rate
   * and channel count), then fill both halves before starting, so the DMA never
   * plays uninitialised memory.
   */
  player.tick();
  zc.prime();
  Serial.print("Decoding to the DMA buffer, ");
  Serial.print(player.channelCount() == 1 ? "mono" : "stereo");
  Serial.print(", 2 x ");
  Serial.print(zc.halfSamples() * 2);
  Serial.println(" bytes.");
#else
  player.tick();
#endif

  I2S.start(true);
  Serial.println("Playing!");
}

// the loop routine runs over and over again forever:
void loop() {
#if MP3_ZERO_COPY
  /*
   * Serve the half the DMA has just finished with. The flag is cleared inside
   * service(): if the next half completes while we are decoding, the callback
   * sets it again and the frame goes out on the following pass.
   */
  zc.service();

  static uint32_t lastReport;
  uint32_t now = millis();
  if (now - lastReport >= 1000) {
    lastReport = now;
    Serial.print("underruns: ");
    Serial.println(zc.underruns);
  }
#else
  player.tick();
#endif
}
