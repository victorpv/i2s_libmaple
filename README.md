# STM32F1 I2S LIBRARY WITH MP3 Player

I2S and MP3 playback for STM32F1, on the libmaple-based core
(`rogerclarkmelbourne/Arduino_STM32`). This code does **not** build on ST's
HAL-based `Arduino_Core_STM32` core.

The decoder and its buffers need about 36 KB of RAM, so a 20 KB board such as the
Blue Pill (STM32F103C8) cannot run it. Use a part with 64 KB of RAM, for example
STM32F103VE or STM32F103RE.

![License](https://img.shields.io/badge/license-MIT-blue.svg)
![Platform](https://img.shields.io/badge/platform-STM32F1-blue.svg)
![Core](https://img.shields.io/badge/core-libmaple%20%2F%20stm32duino-green.svg)

An I2S and MP3 player implementation for STM32F1 microcontrollers using the **Adafruit_MP3** decoder library and **I2S** output for the MAX98357A I2S Class D amplifier. Features DMA-driven audio playback, SD card support via SDIO, and real-time sample rate adaptation.

---

## 📋 Table of Contents

- [Project Overview](#-project-overview)
- [Hardware Requirements](#-hardware-requirements)
- [Wiring Diagram](#-wiring-diagram)
- [Software Dependencies](#-software-dependencies)
- [Installation & Setup](#-installation--setup)
  - [Arduino IDE](#arduino-ide)
- [Quick Start Guide](#-quick-start-guide)
- [Usage Examples](#-usage-examples)
  - [SD Card + I2S Playback](#sd-card--i2s-playback)
  - [I2S Output Configuration](#i2s-output-configuration)
- [API Quick Reference](#-api-quick-reference)
- [Troubleshooting](#-troubleshooting)
- [Customization Guide](#-customization-guide)
- [Pin Configuration](#-pin-configuration-reference)
- [Performance Notes](#-performance-notes)
- [Related Resources](#-related-resources)
- [License](#-license)

---

## 🎯 Project Overview

This project implements a standalone MP3 player on STM32F1 series microcontrollers (STM32F103, STM32F105, STM32F107) using:

- **Adafruit_MP3** — The Helix fixed-point MP3 decoder (RealNetworks, 2003), ported to Arduino. Integer only, no floating point.
- **I2S Class Driver** — DMA-driven I2S peripheral driver for STM32F1 SPI2/SPI3 peripherals
- **SDIO SD Card** — High-speed SD card access via STM32F1 SDIO peripheral

### Key Features

| Feature | Description |
|---------|-------------|
| **Real-time MP3 Decoding** | Integer-only decoder, no floating-point required |
| **DMA-Driven I2S** | Double-buffered DMA output; the CPU refills one half while the other plays |
| **Sample Rate Adaptation** | Automatic I2S clock reconfiguration on MP3 sample rate change |
| **SD Card Access** | Through the STM32F1 SDIO peripheral |
| **Callback Architecture** | Non-blocking design with transmit/receive callbacks |
| **Multiple I2S Modes** | Philips, Left-Justified, Right-Justified, PCM modes supported |

### Supported Boards

- **STM32F103VET6** — SPI2/SPI3 I2S, 64 KB RAM (the variant the compile gate builds)
- **STM32F103RET6** (Maple RET6) — SPI2/SPI3 I2S, 64 KB RAM
- **STM32F105/107** (connectivity line) — SPI2/SPI3 I2S
- Any STM32F1 with the libmaple/STM32duino core, SPI2/SPI3 and 64 KB of RAM.
  The 20 KB Blue Pill (STM32F103C8) is too small: the decoder alone needs about 36 KB.

> **Note on small boards (48-pin STM32F103C8, Blue Pill):**
> - **No SPI3.** The STM32F103C8 has SPI1 and SPI2 only. I2S2 on PB12/PB13/PB15 works. `I2SClass I2S(SPI3)` does not work, because the chip has no SPI3 and no DMA2.
> - **No MCK pin.** PC6 (I2S2_MCK) and PC7 (I2S3_MCK) exist only on 64-pin and larger packages (STM32F103R, V, Z). The MAX98357A does not need MCK. Audio chips that need a master clock cannot use the Blue Pill. Call `begin()` and `setSampleRate()` with `masterClock = false` (the default).
> - **No SDIO.** Pins PC8-PC12 and PD2 exist only on 64-pin and larger packages. The SDIO wiring below needs a larger board, for example STM32F103R or STM32F103V. A Blue Pill needs a SPI SD card module instead.

---

## 🔧 Hardware Requirements

### Bill of Materials

| Component | Quantity | Notes |
|-----------|----------|-------|
| STM32F103VET6, STM32F103RET6 or similar | 1 | Needs at least 64 KB RAM; a 20 KB Blue Pill is too small |
| MAX98357A I2S Class D Amplifier Breakout | 1 | 3.2W mono, 2.5V–5.5V supply |
| Micro SD Card Module (SDIO compatible) | 1 | Level-shifted for 3.3V logic |
| Micro SD Card (FAT32, ≤32GB) | 1 | Class 10 recommended |
| 4Ω–8Ω Speaker | 1 | 3W+ recommended |
| 100µF Electrolytic Capacitor | 1 | Power supply decoupling |
| 0.1µF Ceramic Capacitors | 2–3 | VDD/GND decoupling near ICs |
| Breadboard / Protoboard | 1 | For prototyping |
| Jumper Wires | Assorted | Male-to-male, male-to-female |

### Power Requirements

- **STM32F1**: 3.3V @ ~50mA (MCU) + I2S peripheral
- **MAX98357A**: 2.5V–5.5V @ up to 1.5A (at 3.2W into 4Ω)
- **SD Card**: 3.3V @ up to 100mA (during write)
- **Total**: ~500mA @ 5V typical, 1A peak recommended

---

## 🔌 Wiring Diagram

### STM32F1 + MAX98357A + SD Card (SDIO)

> **Note:** The SDIO pins PC8-PC12 and PD2 in this diagram are not on the 48-pin Blue Pill. Use this wiring on a 64-pin or larger STM32F103 board (for example R or V). On a Blue Pill, connect only the I2S pins PB12, PB13 and PB15, and use a SPI SD card module.

```
┌─────────────────────────────────────────────────────────────────────────────┐
│                        STM32F103C8T6 (Blue Pill)                           │
│                                                                             │
│   ┌─────────────┐                    ┌─────────────────────────────────┐   │
│   │   SPI2/I2S  │                    │           SDIO                  │   │
│   │             │                    │                                 │   │
│   │  PB12 ──┬──►│── LRCK (LRC)       │  PC8  ──┬──► D0 (DAT0)          │   │
│   │  PB13 ──┼──►│── BCLK (BCK)       │  PC9  ──┬──► D1 (DAT1)          │   │
│   │  PB15 ──┼──►│── DIN (DATA)       │  PC10 ──┬──► D2 (DAT2)          │   │
│   │         │   │                    │  PC11 ──┬──► D3 (DAT3)          │   │
│   │         │   │                    │  PC12 ──┬──► CLK                │   │
│   │         │   │                    │  PD2  ──┬──► CMD                │   │
│   └─────────│───┘                    └─────────│────────────────────────┘   │
│             │                                  │                            │
│             ▼                                  ▼                            │
│   ┌─────────────────────┐          ┌─────────────────────┐                │
│   │    MAX98357A        │          │    Micro SD Card    │                │
│   │                     │          │      Module         │                │
│   │  LRC  ◄─────────────┤          │                     │                │
│   │  BCK  ◄─────────────┤          │  DAT0 ◄─────────────┤                │
│   │  DIN  ◄─────────────┤          │  DAT1 ◄─────────────┤ (4-bit mode)   │
│   │                     │          │  DAT2 ◄─────────────┤                │
│   │  GAIN ◄── GND (12dB)│          │  DAT3 ◄─────────────┤ (CD/DAT3)      │
│   │  SD   ◄── 3.3V (EN) │          │  CLK  ◄─────────────┤                │
│   │  GND  ◄── GND       │          │  CMD  ◄─────────────┤                │
│   │  VDD  ◄── 5V/3.3V   │          │  VCC  ◄── 3.3V      │                │
│   │                     │          │  GND  ◄── GND       │                │
│   │  OUT+ ──► Speaker + │          └─────────────────────┘                │
│   │  OUT- ──► Speaker - │                                                │
│   └─────────────────────┘                                                │
│                                                                             │
│   Power:                                                                   │
│   ┌─────────────┐                                                          │
│   │  5V ────────┼────► MAX98357A VDD, STM32 5V pin (via regulator)       │
│   │  3.3V ──────┼────► MAX98357A SD, SD Card VCC, STM32 3.3V             │
│   │  GND ───────┼────► All GND pins (common ground)                       │
│   │             │                                                          │
│   │  100µF ─────┤ (across 5V/GND near MAX98357A)                          │
│   └─────────────┘                                                          │
└─────────────────────────────────────────────────────────────────────────────┘
```

### Pin Mapping Summary

| Function | STM32F1 Pin | MAX98357A Pin | SD Card Pin | Notes |
|----------|-------------|---------------|-------------|-------|
| I2S_LRCK (WS) | **PB12** (SPI2_NSS/I2S2_WS) | LRC | — | Left/Right Clock |
| I2S_BCLK (CK) | **PB13** (SPI2_SCK/I2S2_CK) | BCLK | — | Bit Clock |
| I2S_SD (SD) | **PB15** (SPI2_MOSI/I2S2_SD) | DIN | — | Serial Data Out |
| SDIO_D0 | **PC8** | — | DAT0 | Data Line 0 |
| SDIO_D1 | **PC9** | — | DAT1 | Data Line 1 |
| SDIO_D2 | **PC10** | — | DAT2 | Data Line 2 |
| SDIO_D3 | **PC11** | — | DAT3 | Data Line 3 (Card Detect) |
| SDIO_CK | **PC12** | — | CLK | Clock |
| SDIO_CMD | **PD2** | — | CMD | Command Line |

> **Note**: PB14 (SPI2_MISO) is not used: the I2S port runs in master transmit-only mode.

### MAX98357A Gain Selection

Source: MAX98357A datasheet, Table 8 (Gain Selection).

| GAIN pin connection | Gain |
|---------------------|------|
| GND through 100 kΩ | 15 dB |
| GND | 12 dB |
| Not connected (default) | 9 dB |
| VDD (3.3 V) | 6 dB |
| VDD through 100 kΩ | 3 dB |

The amplifier reads the GAIN pin at power-up. Power-cycle it after you change
the connection.

---

## 📦 Software Dependencies

### Required Libraries

| Library | Version | Source | Purpose |
|---------|---------|--------|---------|
| **Arduino_STM32 (libmaple core)** | Latest | [GitHub](https://github.com/rogerclarkmelbourne/Arduino_STM32) | STM32F1 Arduino core. **Not** ST's `Arduino_Core_STM32` |
| **Adafruit_MP3** | Included | `./Adafruit_MP3` | Helix MP3 decoder |
| **I2S Driver** | Included | `./I2S.h` / `./I2S.cpp` | STM32F1 I2S peripheral driver |
| **SDIO** (`SdioF1`) | Ships with the core | `Arduino_STM32/STM32F1/libraries/SDIO` | SDIO block device for SdFat |
| **SdFat** | 2.x | [GitHub](https://github.com/greiman/SdFat) | FAT file system on the SD card |

`SdioF1.h` includes `SdFat.h`, so the core's SDIO library and SdFat 2.x must both
be installed.

### Toolchain Requirements

| Tool | Minimum Version | Notes |
|------|-----------------|-------|
| **ARM GCC** | 10.x+ | `arm-none-eabi-gcc` |
| **OpenOCD** | 0.11+ | For SWD debugging/flash |
| **dfu-util** | 0.11+ | For USB DFU bootloader |
| **make** | 4.x+ | Build automation |

---

## ⚙️ Installation & Setup

### Arduino IDE

#### 1. Install the libmaple-based core (Arduino_STM32)

This library targets Roger Clark's `Arduino_STM32` core, which is derived from
LeafLabs libmaple and talks to the SPI/I2S registers directly. It does **not**
build against ST's `Arduino_Core_STM32` (the HAL/LL core), whose SPI/I2S API and
DMA model are different.

1. Install the **Arduino IDE 1.8.x** (the core targets 1.8.x; 2.x is not supported
   by upstream).
2. In **Tools → Boards Manager**, install **Arduino SAM boards (Cortex-M3)** —
   this is what supplies the `arm-none-eabi-g++` toolchain.
3. Download or clone `rogerclarkmelbourne/Arduino_STM32` and place the checkout at
   `Arduino/hardware/Arduino_STM32` (Linux/macOS: `~/Arduino/hardware/`, Windows:
   `Documents\Arduino\hardware\`).
4. Restart the IDE. The boards then appear under
   **Tools → Board → STM32 Boards (STM32duino.com)**.

#### 2. Install Library Dependencies

**Option A: Manual Installation (Recommended)**

```bash
# Clone this repository
git clone https://github.com/victorpv/i2s_libmaple.git
cd i2s_libmaple

# The repository holds two libraries: the I2S driver (sources in the repository
# root) and the decoder (Adafruit_MP3/). Each one needs its own folder directly
# under the Arduino libraries folder - the IDE does not compile a library that
# sits inside another one.

# Linux/macOS:
mkdir -p ~/Arduino/libraries/i2s_libmaple
cp I2S.cpp I2S.h library.properties ~/Arduino/libraries/i2s_libmaple/
cp -r Adafruit_MP3 ~/Arduino/libraries/

# Windows:
mkdir "%USERPROFILE%\Documents\Arduino\libraries\i2s_libmaple"
copy I2S.cpp I2S.h library.properties "%USERPROFILE%\Documents\Arduino\libraries\i2s_libmaple\"
xcopy Adafruit_MP3 "%USERPROFILE%\Documents\Arduino\libraries\Adafruit_MP3\" /E /I
```

With both folders installed, a sketch includes `<I2S.h>` and `<Adafruit_MP3.h>`.
`mp3_test.ino` in the repository root uses relative paths instead, so it also
builds when you open it in place, with no copy into the libraries folder.

**Option B: Library Manager**

- Search for "SdFat" and install **SdFat** by Bill Greiman (v2.x)
- Note: Adafruit_MP3 and I2S are project-specific and must be installed manually

#### 3. Configure Board Settings

```
Tools → Board:     "Generic STM32F103V series"  (or "Maple RET6")
Tools → Variant:   "STM32F103VE (64k RAM, 512k Flash)"
Tools → Upload:    "STM32CubeProgrammer (SWD)" or "Serial"
Tools → CPU Speed: "72 MHz"
Tools → Optimize:  "Fast" or "Fastest"
```

#### 4. Open and Upload

1. Open `mp3_test.ino` in Arduino IDE
2. Connect STM32F1 via ST-Link (SWD) or USB (bootloader)
3. Click **Upload** (Ctrl+U)

---

### Other build systems

The library is plain C++ against the core's libmaple headers, so any `arm-none-eabi`
build works if it adds:

- `-D__STM32F1__`, the MCU define for your part (`-DMCU_STM32F103VE`) and `-DF_CPU=72000000`
- the core include paths (`cores/maple`, `variants/<variant>`, `system/libmaple/include`)
- `I2S.cpp` and `Adafruit_MP3/src/*.cpp`

`ci/syntax-check.sh` in this repository is a working example of that command line.

Do not pass this code through STM32CubeMX or STM32CubeIDE code generation. It talks
to the SPI/I2S registers directly and does not use the HAL.

## 🚀 Quick Start Guide

### Step 1: Hardware Assembly

1. **Wire the circuit** per the [Wiring Diagram](#-wiring-diagram)
2. **Insert SD card** formatted as FAT32 (32GB max)
3. **Copy MP3 files** to SD card root directory
4. **Connect power** (5V to MAX98357A VDD, 3.3V to logic)
5. **Connect ST-Link** to SWD pins (SWCLK/PA14, SWDIO/PA13, GND)

### Step 2: Prepare Test File

```bash
# Copy a test MP3 to SD card root
cp test.mp3 /media/user/SDCARD/
# Or use the example file name expected by code:
# filename = "test.mp3"
```

### Step 3: Configure Code (if needed)

Edit `mp3_test.ino`:
```cpp
// In mp3_test.ino: name of the MP3 file on the SD card
const char *filename = "test.mp3";
```

### Step 4: Build & Flash

**Arduino IDE:**
```
Ctrl+U (Upload)
```

### Step 5: Verify Operation

1. Open Serial Monitor (9600 baud)
2. Expected output:
   ```
   Native MP3 decoding!
   Initializing SD card...
   card initialized.
   Decoding to the DMA buffer, stereo, 2 x 4608 bytes.
   Playing!
   ```
3. Audio should play from speaker

---

## 💡 Usage Examples

### SD Card + I2S Playback

The full sketch is [`mp3_test.ino`](mp3_test.ino) in the repository root. It has two
output paths, selected by `MP3_ZERO_COPY` at the top.

**`MP3_ZERO_COPY 1` (default): the DMA reads the decoder's buffer**

```cpp
#include "mp3_zero_copy.h"
Mp3ZeroCopy<Adafruit_MP3, I2SClass> zc(player, I2S);

void i2sCallback() {
    switch (I2S.event) {
    case DMA_TRANSFER_HALF_COMPLETE: zc.halfDone(true);  break; // first half played
    case DMA_TRANSFER_COMPLETE:      zc.halfDone(false); break; // second half played
    default: return;
    }
}

// setup()
player.begin();
player.setBufferCallback(getMoreData);
player.setChangeRateCallback(rateCallback);
player.play();
zc.attach(player.sampleBuffer(), player.sampleBufferBytes());
player.tick();   // read the first frame header
zc.prime();      // fill both halves before the DMA starts
I2S.start(true);

// loop()
zc.service();    // decode into the half the DMA just released
```

The callback only records which half is free. `loop()` does the decoding, because a
decode takes about 1.5 ms and a half lasts 26 ms at 44.1 kHz. `zc.underruns` counts
the halves that finished before they had been refilled.

**`MP3_ZERO_COPY 0`: copy the samples into the I2S buffer**

```cpp
void i2sCallback() {
    volatile uint16_t offset;
    switch (I2S.event) {
    case DMA_TRANSFER_COMPLETE:      offset = buffersize16/2; break;
    case DMA_TRANSFER_HALF_COMPLETE: offset = 0; getNextFrame = true; break;
    default: return;
    }
    player.getSamples(&bufferptr[offset], buffersize16/2);
}
```

`buffersize16` is `I2S.bufferSize()/2`, `bufferptr` is `(int16_t *)I2S.bufferPtr()`
and `i2sCallback` is installed with `I2S.onTransmit()`.

### I2S Output Configuration

The I2S driver supports multiple standards. Configure in `I2S.begin()`:

```cpp
// Mode options (from I2S.h)
I2S_PHILIPS_MODE           // Standard I2S (MSb first, left=0)
I2S_LEFT_JUSTIFIED_MODE    // MSB justified (used in example)  ← MAX98357A default
I2S_RIGHT_JUSTIFIED_MODE   // LSB justified
I2S_PCM_MODE               // PCM mode (short/long frame sync)

// 4th argument: enable the MCLK output
I2S.begin(I2S_LEFT_JUSTIFIED_MODE, 44100, 16, true);  // With MCLK
I2S.begin(I2S_LEFT_JUSTIFIED_MODE, 44100, 16, false); // Without MCLK

// Slave mode (receives BCLK/LRCK from external master)
I2S.begin(I2S_LEFT_JUSTIFIED_MODE, 16);
```

### Sample Rate Adaptation

The `rateCallback` automatically reconfigures I2S clocks when MP3 sample rate changes (e.g., 44.1kHz → 48kHz):

```cpp
void rateCallback(uint32_t rate) {
    // Recalculate PLLI2S dividers for new rate
    // I2S.setSampleRate() handles PLL reconfiguration
    I2S.setSampleRate(rate);
}
```

Supported rates: **8, 11.025, 16, 22.05, 32, 44.1, 48 kHz**

---

## 📚 API Quick Reference

### I2SClass (I2S.h)

| Method | Description | Parameters | Returns |
|--------|-------------|------------|---------|
| `I2SClass(spi_dev*)` | Constructor | `SPI2` or `SPI3` | — |
| `begin(mode, rate, bits, mclk)` | Init master mode | `i2s_mode_t`, `sampleRate` (8000-192000), `bits` (16/24/32), `mclk` | `int` (0 on failure) |
| `begin(mode, bits)` | Init slave mode | `i2s_mode_t`, `bits` | `int` (0 on failure) |
| `start(isTX)` | Start DMA | `true`=TX, `false`=RX | `bool` |
| `stop()` | Stop DMA | — | `bool` |
| `pause(pause)` | Pause/resume | `true`=pause | `bool` |
| `setSampleRate(rate, mclk)` | Change sample rate | `rate` Hz, `mclk` enable | `bool` |
| `end()` | Deinit peripheral | — | — |
| `bufferPtr()` | Get DMA buffer address (the active buffer) | — | `void*` |
| `bufferSize()` | Get buffer size (bytes) | — | `uint16_t` |
| `halfBufferSize()` | Get the size of one of the two buffers (bytes) | — | `uint16_t` |
| `attachBuffer(buf, bytes)` | Use a caller-owned double buffer instead of the internal one | `void*` (4-byte aligned), total `bytes` (both halves) | `bool` |
| `useInternalBuffer()` | Go back to the built-in buffer | — | `bool` |
| `onTransmit(cb)` | Set TX callback | `void(*)(void)` | — |
| `onReceive(cb)` | Set RX callback | `void(*)(void)` | — |
| `write(data, size)` | Write to TX buffer | `const void*`, `size_t` | `size_t` |
| `read(buf, size)` | Read from RX buffer | `void*`, `size_t` | `int` |
| `available()` | RX bytes available | — | `int` |
| `availableForWrite()` | TX buffer space | — | `size_t` |

`attachBuffer()` hands the driver memory it should DMA from, so an application can
play straight out of its own buffer (the MP3 example's decoded output, for instance)
instead of copying into the built-in one. The buffer must be 4-byte aligned, `bytes`
covers both halves, and it may only be attached while no transfer is in flight.
Building the library with `-DI2S_BUFFER_SIZE=0` removes the built-in buffer entirely,
for applications that always attach their own; `start()` then returns `false` until
a buffer has been attached.

### Adafruit_MP3 (Adafruit_MP3.h)

| Method | Description | Parameters | Returns |
|--------|-------------|------------|---------|
| `begin()` | Initialize decoder | — | `bool` |
| `play()` | Start decoding | — | — |
| `stop()` | Stop playback | — | — |
| `resume()` | Resume after stop | — | — |
| `tick()` | Decode the next frame when a buffer runs low | — | `int` (0 ok, 1 still looking for the first frame header, negative `ERR_MP3_*`) |
| `setBufferCallback(cb)` | Set data feed callback | `int(*)(uint8_t*,int)` | — |
| `setSampleReadyCallback(cb)` | Set PCM output callback | `void(*)(int16_t,int16_t)` | — |
| `setChangeRateCallback(cb)` | Set rate change callback | `void(*)(uint32_t)` | — |
| `pause()` | Same as `stop()` (the name Adafruit_MP3 uses) | — | — |
| `getSamples(buf, count)` | Copy ready samples into your own buffer, for a driver that fills a DMA buffer | `volatile int16_t*`, `uint16_t` | — |
| `frameSamples()` | Samples per channel in the frame just decoded (1152 MPEG-1, 576 MPEG-2/2.5) | — | `uint16_t` |
| `sampleRate()` | Sample rate from the last frame header | — | `uint32_t` |
| `decodeFrame(dst)` | Decode one frame into `dst`; the whole decoder for a project that owns its output memory | `int16_t*` | `int` (0 ok, 1 still syncing, negative `ERR_MP3_*`) |
| `sampleBuffer()` | The two decoded frames as one contiguous, 4-byte aligned block | — | `int16_t*` |
| `sampleBufferBytes()` | Size of that block (both frames) | — | `uint16_t` |
| `setOutputBuffer(dst)` | Decode the next frame into `dst` instead of the internal buffer | `int16_t*`, or `NULL` to go back | — |

Each object owns its decoder and its buffers, so two objects can decode two
streams at the same time. One object is about 36 KB: declare it globally, never
inside a function.

### Callbacks

```cpp
// Buffer feed callback - called when decoder needs more MP3 data
int getMoreData(uint8_t *writeHere, int thisManyBytes) {
    // Read from SD card, network, etc.
    return bytesRead;  // 0 = EOF
}

// Sample ready callback - called per stereo frame (alternative to getSamples)
void writeDacs(int16_t left, int16_t right) {
    // Output to DAC, PWM, etc.
}

// Rate change callback - called when MP3 sample rate changes
void rateCallback(uint32_t newRate) {
    I2S.setSampleRate(newRate);
}
```

`sampleBuffer()` and `setOutputBuffer()` are what remove the copy between the decoder
and the I2S DMA: `outSamples[2][2304]` is one 9216-byte block, exactly one MPEG frame
per half at 44.1/48 kHz stereo, so it satisfies `I2S.attachBuffer()`. Hand the half the
DMA has just finished with to `setOutputBuffer()` from the I2S callback and the next
`tick()` writes the next frame straight into it; `play()` puts the decoder back on its
internal buffering, and `getSamples()` keeps working unchanged for the copying path.
`mp3_test.ino` takes that path by default (`MP3_ZERO_COPY` at the top of the sketch;
set it to 0 for the copying one) and counts halves that finished before they were
refilled; a mono stream gets two frames per half, since one is only half of it.

---

## 🔧 Troubleshooting

### SD Card Not Detected

| Symptom | Cause | Solution |
|---------|-------|----------|
| "Card failed, or not present" | Wiring error | Check SDIO_D0-D3, CLK, CMD connections; verify 3.3V level |
| | Wrong pin mapping | Ensure `SdioF1` uses correct pins (PC8-PC12, PD2) |
| | Card not FAT32 | Reformat as FAT32 (32KB clusters) |
| | Card >32GB | Use ≤32GB card (SDHC) or update SdFat for SDXC |
| | No pull-up on CMD | Add 10kΩ pull-up on PD2 (CMD) to 3.3V |
| | SDIO clock too high | Reduce SDIO clock in `SD.begin(clock_hz)` |

**Debug:** Enable SDIO debug in `SdFatConfig.h`:
```cpp
#define SD_FAT_DEBUG 1
```

---

### No Audio Output

| Symptom | Cause | Solution |
|---------|-------|----------|
| Silence, no noise | I2S not started | Call `I2S.start(true)` after setup |
| | MAX98357A not powered | Check VDD (5V) and SD (3.3V = enabled) |
| | GAIN pin floating | Tie GAIN to GND (15dB) or 3.3V (12dB) |
| | Wrong I2S mode | MAX98357A requires **Left-Justified** (MSB) |
| | MCLK missing | Some boards need MCLK; try `begin(..., true)` |
| | Speaker wiring | Check OUT+/OUT- to speaker (not grounded) |

**Debug:** Probe BCLK (PB13), LRCK (PB12), DIN (PB15) with oscilloscope:
- BCLK: 2.822 MHz @ 44.1kHz/16-bit (64×fs)
- LRCK: 44.1 kHz (50% duty)
- DIN: Data on falling BCLK edge

---

### Choppy / Distorted Playback

| Symptom | Cause | Solution |
|---------|-------|----------|
| Clicks/pops | Buffer underrun | Increase `I2S_BUFFER_SIZE` (default 1152) |
| | SD card too slow | Use Class 10/UHS-I card; sector-aligned reads |
| | CPU overload | Reduce `Serial.print` in callbacks; optimize `tick()` |
| Distortion | Wrong sample rate | Verify `rateCallback` updates I2S correctly |
| | Clipping | Reduce gain or check MP3 volume |
| Speed issues | PLLI2S miscalculated | Check `setSampleRate()` math for target rate |

**Buffer Size Tuning:**

`I2S_BUFFER_SIZE` is the size of **one** half in bytes. The driver holds two
halves, so its RAM is `2 × I2S_BUFFER_SIZE`, which is 2304 bytes by default. To
get bigger halves, build with `-DI2S_BUFFER_SIZE=2304` (4608 bytes of RAM). A
`#define` in the sketch does not reach the library, which is compiled separately.

---

### Wrong Sample Rate

| Symptom | Cause | Solution |
|---------|-------|----------|
| Playback too fast/slow | PLLI2S not updated | Ensure `rateCallback` calls `I2S.setSampleRate(rate)` |
| | Fixed 44.1kHz only | MP3 may be 48kHz; decoder calls callback |
| | Clock source wrong | Verify that PLLI2S is enabled in RCC |

**Manual Rate Test:**
```cpp
void setup() {
    I2S.begin(I2S_LEFT_JUSTIFIED_MODE, 48000, 16);  // Force 48kHz
    // ...
}
```

---

## 🛠️ Customization Guide

### Different STM32F1 Boards

#### STM32F103VET6 (100-pin, SPI2 + SPI3)

```cpp
// Use SPI3 for I2S (PB3, PB4, PB5, PC7, PC10, PC11, PC12)
#include "./I2S.h"
I2SClass I2S(SPI3);  // Instead of SPI2

// Pins for SPI3/I2S3:
// PB3  - I2S3_CK (BCLK)
// PB4  - I2S3_WS (LRCK)  
// PB5  - I2S3_SD (DIN)
// PC7  - I2S3_MCK (MCLK, optional)
// 
// Note: SPI3 shares pins with other peripherals; check AF mapping
```

#### STM32F105/107 (Connectivity Line)

- Same as F103 but with **OTG_FS**, **Ethernet**, **CAN2**
- SPI2/SPI3 I2S identical
- More DMA channels available

#### Custom Board Pin Remapping

If using non-standard pins, modify `I2S.cpp` GPIO initialization:

```cpp
// In I2SClass::begin(), replace GPIO config:
// For SPI2/I2S2 (default):
// PB12=WS, PB13=CK, PB15=SD, (PB14=MISO unused), PC6=MCK (optional)

// For remapped SPI2 (requires AFIO_MAPR):
// AFIO->MAPR |= AFIO_MAPR_SPI2_REMAP;
// Then: PB12→PB12, PB13→PB13, PB15→PB15 (same pins, different AF)
// Actually SPI2 remap moves to: PB12, PB13, PB14, PB15, PC6 - same!
```

### Adjusting Buffer Sizes

**I2S Buffer (I2S.h):**
```cpp
#define I2S_BUFFER_SIZE 1152  // Bytes per half; two halves, so 2304 bytes of RAM
// Increase for: slower SD, higher bitrate MP3, more CPU load
// Decrease for: lower RAM. It must be a multiple of 4 bytes.
// 0 is allowed: the driver then waits for attachBuffer().
```

**MP3 Decoder Buffers (Adafruit_MP3.h):**
```cpp
#define OUTBUF_SIZE (2 * 1152)   // Samples per half (2 × 2304 × 2 bytes = 9216 bytes)
#define INBUF_SIZE (6 * 512)     // Input MP3 buffer (3KB)
#define IN_BUFFER_LOWER_THRESH (1 * 1024)
#define OUT_BUFFER_LOWER_THRESH (4 * 1152)
```

### Adding Volume Control

The MAX98357A has **no digital volume control**. Options:

1. **Software attenuation** (in `i2sCallback`):
```cpp
void i2sCallback() {
    // ... existing code ...
    player.getSamples(&bufferptr[offset], buffersize16/2);
    
    // Apply volume (0.0-1.0)
    float vol = 0.5f;  // -6dB
    for (int i = 0; i < buffersize16/2; i++) {
        bufferptr[offset + i] = (int16_t)(bufferptr[offset + i] * vol);
    }
}
```

2. **Hardware**: Add digital potentiometer on speaker output or use MAX98357A's GAIN pin (3dB steps)

---

## 📌 Pin Configuration Reference

### Default Pinout (STM32F103C8T6, SPI2/I2S2)

> **Note:** The I2S2_MCK (PC6) and SDIO rows exist only on 64-pin and larger packages. They are not available on the 48-pin STM32F103C8 (Blue Pill).

| Signal | STM32 Pin | Port | AF | Function |
|--------|-----------|------|----|----------|
| I2S2_WS (LRCK) | PB12 | GPIOB | AF0 | Word Select / Left-Right Clock |
| I2S2_CK (BCLK) | PB13 | GPIOB | AF0 | Serial Clock |
| I2S2_SD (DIN) | PB15 | GPIOB | AF0 | Serial Data Out |
| I2S2_MCK | PC6 | GPIOC | AF0 | Master Clock (optional) |
| SDIO_D0 | PC8 | GPIOC | AF12 | Data 0 |
| SDIO_D1 | PC9 | GPIOC | AF12 | Data 1 |
| SDIO_D2 | PC10 | GPIOC | AF12 | Data 2 |
| SDIO_D3 | PC11 | GPIOC | AF12 | Data 3 / Card Detect |
| SDIO_CK | PC12 | GPIOC | AF12 | Clock |
| SDIO_CMD | PD2 | GPIOD | AF12 | Command |

### GPIO Configuration (Auto in I2S.begin/SD.begin)

```cpp
// I2S pins: AF Push-Pull, 50MHz, No Pull
// SDIO pins: AF Push-Pull, 50MHz, Pull-Up (CMD, D0-D3)
```

### Alternative: SPI3/I2S3 (F103VE/VG/VT/ZG only, not on the Blue Pill)

| Signal | STM32 Pin | Port | AF |
|--------|-----------|------|----|
| I2S3_WS | PB4 / PA15 | GPIOB/GPIOA | AF0/AF6 |
| I2S3_CK | PB3 / PC10 | GPIOB/GPIOC | AF0/AF6 |
| I2S3_SD | PB5 / PC12 | GPIOB/GPIOC | AF0/AF6 |
| I2S3_MCK | PC7 / PA8 | GPIOC/GPIOA | AF0/AF6 |

---

## ⚡ Performance Notes

### Memory Usage (STM32F103VET6: 512 KB Flash, 64 KB RAM)

RAM was measured with `arm-none-eabi-g++ -S` (`sizeof`) on cortex-m3. Flash was
not measured.

| Component | RAM |
|-----------|-----|
| Decoder state (`MP3DecInfo` and its 7 sub-structs) | 23.8 KB |
| Decoded frames (`outSamples[2][2304]`) | 9 KB |
| MP3 input buffer (`inBuf`, 6 × 512) | 3 KB |
| I2S driver (2 × 1152 bytes) | 2.25 KB, or 0 with `attachBuffer()` |
| SdFat | about 1 KB (not measured) |
| **Total** | **about 39 KB**, or 36.8 KB with an attached buffer |

A 20 KB part cannot hold this. Use a 64 KB part.

### CPU Load

| Task | Cycle Count (est.) | % @ 72 MHz |
|------|-------------------|------------|
| MP3 Decode (44.1kHz stereo) | ~1.5M cycles/sec | ~2% |
| I2S DMA Interrupt (2×/frame) | ~500 cycles × 88k | ~0.6% |
| SDIO Read (sector) | ~10k cycles × 86/sec | ~1.2% |
| **Total** | | **~4%** |

> Plenty of headroom for additional tasks (UI, networking, etc.)

### Maximum Supported MP3

| Parameter | Limit |
|-----------|-------|
| Bitrate | 320 kbps CBR / VBR |
| Sample Rate | 48 kHz (8-48 kHz supported) |
| Channels | Stereo and mono. A mono frame holds half as many samples as a stereo one |
| Layer | Layer III (MP3), Layer II, Layer I |
| ID3 Tags | ID3v2 at the start of the file is skipped by `play()`. ID3v1 at the end is not removed: it has no frame sync, so playback stops there |

---

## 🔗 Related Resources

### Documentation & References

- **STM32F1 Reference Manual** (RM0008): [ST.com](https://www.st.com/resource/en/reference_manual/rm0008.pdf)
- **STM32F1 I2S Peripheral**: Section 26 of RM0008
- **MAX98357A Datasheet**: [Analog Devices](https://www.analog.com/media/en/technical-documentation/data-sheets/MAX98357A.pdf)
- **SDIO Specification**: [SD Association](https://www.sdcard.org/downloads/pls/)
- **Helix MP3 decoder**: developed by RealNetworks (2003). The licence text is at the top of each file in `Adafruit_MP3/src`

### Library Sources

| Library | Repository |
|---------|------------|
| STM32duino Core | https://github.com/rogerclarkmelbourne/Arduino_STM32 |
| SdFat | https://github.com/greiman/SdFat |
| Adafruit_MP3 (upstream) | https://github.com/adafruit/Adafruit_MP3 |
| libmaple (legacy) | https://github.com/leaflabs/libmaple |

### Tools

- **OpenOCD**: http://openocd.org/
- **stlink tools**: https://github.com/stlink-org/stlink

### Community

- **STM32duino forum**: https://www.stm32duino.com/
- **Arduino Forum - STM32**: https://forum.arduino.cc/c/hardware/STM32/
- **EEVBlog Forum**: https://www.eevblog.com/forum/microcontrollers/

---

---

## Known limitations (as of the current review)

- `_xf_offset` packs the active buffer index (bit 31) and a byte count (bits
  0-30) and is read-modify-written by both the DMA ISR and the `available()` /
  `peek()` / `read()` / `write()` / `availableForWrite()` paths. Each of those RMW
  sequences is now wrapped in a PRIMASK save/restore guard, so an interrupt
  landing mid-update can no longer lose the update, and restoring PRIMASK (rather
  than blindly enabling interrupts) preserves a caller's own critical section.
  Byte copies are deliberately kept outside the guard so a 1152-byte `memcpy`
  never runs with interrupts masked.
- Calling `setSampleRate()` from inside the transmit callback (which
  `rateCallback` in `mp3_test.ino` does) reconfigures I2SCFGR/I2SPR while DMA is
  running, which can glitch or briefly stall playback. Prefer deferring the rate
  change to `loop()`.
- `I2S_BUFFER_SIZE` is a compile-time constant (default 1152 bytes, i.e. 2 x 576).
  `setSampleRate()` accepts 8 kHz-192 kHz but the F1 I2S clock divider cannot
  actually reach the top of that range at 72 MHz.
- Compile gate: `ci/syntax-check.sh` compiles `I2S.cpp` and `Adafruit_MP3.cpp`
  against a pinned core for the supported variants (`generic_stm32f103v`,
  `maple_ret6`). It uses `arm-none-eabi-g++` when available and falls back to a
  host `-fsyntax-only` check otherwise.
- Tests: `ci/host-tests.sh` runs the zero-copy half handshake
  (`mp3_zero_copy.h`) on the host against fake driver and decoder objects - which
  half each DMA event hands back, the two-frames-per-mono-half split and the
  underrun count - so that part needs no board.

## 📄 License

The I2S driver (`I2S.h`, `I2S.cpp`) is under the **MIT License**; the full text is at
the top of `I2S.h`. This repository has no LICENSE file yet.

### Third-Party Licenses

| Component | License |
|-----------|---------|
| Helix MP3 decoder (`Adafruit_MP3/src`) | RPSL 1.0 (RealNetworks Public Source License); each file starts with its terms |
| Adafruit_MP3 wrapper | As published upstream |
| SdFat | MIT |
| Arduino_STM32 core | As published upstream |

---

## 🤝 Contributing

1. Fork the repository
2. Create a feature branch (`git checkout -b feature/amazing-feature`)
3. Commit changes (`git commit -m 'Add amazing feature'`)
4. Push to branch (`git push origin feature/amazing-feature`)
5. Open a Pull Request

### Coding Standards

- Follow the existing code style (tabs, as in the current sources; CamelCase for classes)
- Add comments for public APIs
- Test on actual hardware before submitting
- Update README for new features

---

## 📞 Support

- **Issues**: [GitHub Issues](https://github.com/victorpv/i2s_libmaple/issues)
- **Changes**: [Pull requests](https://github.com/victorpv/i2s_libmaple/pulls)

---

> **Note**: This project targets the STM32F1 series with the libmaple/STM32duino core.
> The decoder does not need that core: it builds with any GCC target in its platform
> table (`mp3dec.h`), so another core can use it with its own I2S or SAI driver.

---

