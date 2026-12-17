# Adafruit_MP3

Fixed-point MP3 decoder for microcontrollers, based on the Helix decoder by
RealNetworks. It needs no audio driver and no timer of its own: it takes MP3 bytes
from a callback and gives PCM back in one of three ways.

## Install

The library is the `Adafruit_MP3` folder. Copy it into your Arduino `libraries`
folder (the [repository README](../README.md#-installation--setup) shows both
libraries). A sketch then uses `#include <Adafruit_MP3.h>`.

## Use

| Path | Calls | Output |
|------|-------|--------|
| Pull | `setBufferCallback()`, `play()`, `tick()`, `getSamples()` | copies ready samples into your buffer, for example from a DMA interrupt |
| Callback | `setBufferCallback()`, `setSampleReadyCallback()`, `play()` | one stereo pair per timer interrupt |
| Zero copy | `setBufferCallback()`, `setOutputBuffer()` or `decodeFrame()` | writes each frame into your memory, so a DMA can play it as it is |

Every path starts with `begin()` and is fed by `setBufferCallback()`.
`sampleBuffer()` and `sampleBufferBytes()` return the two decoded frames as one
contiguous, 4-byte aligned block, ready for `I2SClass::attachBuffer()`.

Each `Adafruit_MP3` object holds its own decoder and its own output buffer, about
36 KB, so two objects can decode two streams. Declare the object globally: 36 KB
on the stack overflows it.

The example sketches are in `examples/`.

## Documentation

The class and its methods are documented in `src/Adafruit_MP3.h`. To build the
HTML reference:

```bash
cd Adafruit_MP3
doxygen Doxyfile    # output goes to docs/, which is not committed
```

## Licence

The Helix decoder in `src/` is under the RPSL 1.0 (RealNetworks Public Source
License). Each file starts with its terms.
