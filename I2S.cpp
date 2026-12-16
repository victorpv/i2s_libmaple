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

#include "I2S.h"

/*
 * The constructors point these at the instance that owns each peripheral so the
 * static ISR trampolines can reach it.  They live here rather than in the
 * header because a `static` file-scope variable declared in a header gives
 * every translation unit its own copy -- the sketch used to reserve 4 bytes of
 * RAM for each of them and never touch them.
 */
static I2SClass *volatile _i2s2_this = NULL;
static I2SClass *volatile _i2s3_this = NULL;

/* I2S MCLK output pins. PC6 (I2S2) and PC7 (I2S3) exist only on packages
 * with more than 40 GPIO pins. Small packages, for example the 48-pin
 * STM32F103C8/CB of the Blue Pill, do not have these pins.
 * Change the pin with -DBOARD_I2S2_MCK_PIN=... or -DBOARD_I2S3_MCK_PIN=... */
#define I2S_MCK_NONE 0xFF

#ifndef BOARD_I2S2_MCK_PIN
#if defined(BOARD_NR_GPIO_PINS) && (BOARD_NR_GPIO_PINS > 40)
#define BOARD_I2S2_MCK_PIN PC6
#else
#define BOARD_I2S2_MCK_PIN I2S_MCK_NONE
#endif
#endif

#ifndef BOARD_I2S3_MCK_PIN
#if defined(BOARD_NR_GPIO_PINS) && (BOARD_NR_GPIO_PINS > 40)
#define BOARD_I2S3_MCK_PIN PC7
#else
#define BOARD_I2S3_MCK_PIN I2S_MCK_NONE
#endif
#endif

#define I2S_STATE_IDLE     0
#define I2S_STATE_READY    1
#define I2S_STATE_RECEIVE  2
#define I2S_STATE_TRANSMIT 3

#define SPI_I2SCFGR_DIR_BIT 8

#define i2s_dev_disable(dev) bb_peri_set_bit(&dev->regs->I2SCFGR, SPI_I2SCFGR_I2SE_BIT, 0);
#define i2s_dev_enable(dev) bb_peri_set_bit(&dev->regs->I2SCFGR, SPI_I2SCFGR_I2SE_BIT, 1);
#define i2s_is_enabled(dev) bb_peri_get_bit(&dev->regs->I2SCFGR, SPI_I2SCFGR_I2SE_BIT);

#define i2s_dev_transmit(dev) bb_peri_set_bit(&dev->regs->I2SCFGR, SPI_I2SCFGR_DIR_BIT, 0);
#define i2s_dev_receive(dev) bb_peri_set_bit(&dev->regs->I2SCFGR, SPI_I2SCFGR_DIR_BIT, 1);

/*
 * PRIMASK save/restore guard.
 *
 * _xf_offset packs the active buffer index in bit 31 and a byte count in bits
 * 0..30, and is read-modify-written from both the DMA ISR and the Stream API, so
 * every one of those sequences has to be atomic.  Saving and restoring PRIMASK --
 * rather than unconditionally re-enabling interrupts -- keeps a caller's own
 * critical section intact.  A scope guard is used because these functions return
 * early, and a missed restore would leave interrupts masked forever.
 */
namespace {

class IrqLock {
public:
    IrqLock() {
        __asm__ volatile ("mrs %0, primask" : "=r" (_primask) :: "memory");
        __asm__ volatile ("cpsid i" ::: "memory");
    }
    ~IrqLock() {
        __asm__ volatile ("msr primask, %0" :: "r" (_primask) : "memory");
    }
private:
    uint32_t _primask;
    IrqLock(const IrqLock &);
    IrqLock &operator=(const IrqLock &);
};

} // namespace

#if CYCLES_PER_MICROSECOND != 72
/* TODO [0.2.0?] something smarter than this */
#warning "Unexpected clock speed; I2S frequency calculation may be incorrect"
#endif


/* TODO Clean this up, should only run in board with 3SPIs anyway
 * Perhaps add definitions for the I2S pins in /variants/xxx/board/board.h
 * rather than using the SPI definitions.
 */

static const i2s_pins board_i2s_pins[] __FLASH__ = {
        {BOARD_SPI2_NSS_PIN,
         BOARD_SPI2_SCK_PIN,
         BOARD_I2S2_MCK_PIN, //MCK pin,
         BOARD_SPI2_MOSI_PIN},
#if BOARD_HAVE_SPI3
        {BOARD_SPI3_NSS_PIN,
         BOARD_SPI3_SCK_PIN,
         BOARD_I2S3_MCK_PIN, //MCK pin,
         BOARD_SPI3_MOSI_PIN},
#endif
};


/*
 * Auxiliary functions, may want to move to separate file.
 */

static const i2s_pins* dev_to_i2s_pins(spi_dev *dev);
static void i2s_disable_pwm(const stm32_pin_info *i) ;
static void configure_i2s_gpio(spi_dev *dev, bool masterclk);
static uint16_t compute_i2sspr(long sampleRate, int bitsPerSample, bool masterClock);


I2SClass::I2SClass(spi_dev *dev)
{
    _i2s_d = dev;
    switch (_i2s_d->clk_id) {
    case RCC_SPI2:
        _i2sDmaDev = DMA1;
        _i2sTxDmaChannel = DMA_CH5;
        _i2sRxDmaChannel = DMA_CH4;
        _i2s2_this = this;
        _eventCallback = &I2SClass::_i2s2EventCallback;
        break;
#if BOARD_HAVE_SPI3
    case RCC_SPI3:
        _i2sDmaDev = DMA2;
        _i2sTxDmaChannel = DMA_CH2;
        _i2sRxDmaChannel = DMA_CH1;
        _i2s3_this = this;
        _eventCallback = &I2SClass::_i2s3EventCallback;
        break;
#endif
    default:
        ASSERT(0);
    }

    _xf_active = 0;
    _xf_pending = 0;
    _xf_offset = 0;
#if I2S_BUFFER_SIZE > 0
    _xf_buf = (uint8_t *)_xf_data;
    _xf_halfBytes = I2S_BUFFER_SIZE;
#else
    _xf_buf = NULL;
    _xf_halfBytes = 0;
#endif
    _width = 0;
    _sampleRate = 0;
    _circular = false;

    //_receiveCallback;
    //_transmitCallback;

    _state = I2S_STATE_IDLE;

}

I2SClass::~I2SClass() {
    end();
    if (_i2s_d != NULL) {
        rcc_clk_disable(_i2s_d->clk_id); // clock setup
    }
}

/*
 * Decode the mode and sample width arguments into I2SCFGR bits.  Both begin()
 * overloads accept exactly the same set, so they share one implementation
 * instead of each carrying its own copy of the two switches.
 */
bool I2SClass::_applyFormat(int mode, int bitsPerSample, uint16_t &i2scfgr)
{
    switch (bitsPerSample) {
    case 16:
        i2scfgr |= SPI_I2SCFGR_DATLEN_16_BIT | SPI_I2SCFGR_CHLEN_16_BIT;
        break;
    case 24:
        i2scfgr |= SPI_I2SCFGR_DATLEN_24_BIT | SPI_I2SCFGR_CHLEN_32_BIT;
        break;
    case 32:
        i2scfgr |= SPI_I2SCFGR_DATLEN_32_BIT | SPI_I2SCFGR_CHLEN_32_BIT;
        break;
    default:
        return false;
    }
    _width = bitsPerSample;

    switch (mode) {
    case I2S_PHILIPS_MODE:
    case I2S_RIGHT_JUSTIFIED_MODE:
    case I2S_LEFT_JUSTIFIED_MODE:
    case I2S_PCM_MODE: //  has some errata and doesn't work in all conditions.
        i2scfgr |= (uint16_t)mode;
        return true;
    default:
        return false;
    }
}

/*
 * Apply a decoded configuration and bring up the DMA bookkeeping.  Master and
 * slave mode differ only in the mode bits of i2scfgr and in whether the MCLK
 * pin is driven, so the register sequence itself is shared.
 */
int I2SClass::_beginCommon(uint16_t i2scfgr, uint16_t i2spr, bool masterClock)
{
    // Disable SPI peripheral in case it was enabled (SPI and I2S are the same peripheral, but disable bits are different)
    spi_peripheral_disable(_i2s_d);

    if (masterClock) {
        const i2s_pins *mck_pins = dev_to_i2s_pins(_i2s_d);
        if (!mck_pins || mck_pins->i2s_mck == I2S_MCK_NONE) {
            return 0; // this board has no MCLK pin
        }
        i2spr |= SPI_I2SPR_MCKOE; // enable Masterclock signal
    }
    configure_i2s_gpio(_i2s_d, masterClock);

    i2s_dev_disable (_i2s_d);
    rcc_clk_enable(_i2s_d->clk_id); // clock setup

    _i2s_d->regs->I2SCFGR = i2scfgr; // apply configuration, default is TX mode, but is idle.
    _i2s_d->regs->I2SPR = i2spr; // set prescaler for sample rate
    i2s_dev_enable (_i2s_d);

    /*
     * Todo, possibly setup most of DMA stuff here, without enabling it.
     * Should move the interrupts out of here to only be attached at the start of a send or reception, and detached right after.
     */
    dma_init(_i2sDmaDev);
    dma_attach_interrupt(_i2sDmaDev, _i2sTxDmaChannel, _eventCallback);

    _state = I2S_STATE_READY;

    return 1;
}

int I2SClass::begin(int mode, long sampleRate, int bitsPerSample, bool masterClock)
{

    if (_state != I2S_STATE_IDLE) {
        return 0;
    }
    _sampleRate = sampleRate;
    // Check to confirm the sampleRate is within range
    if (sampleRate < (long)MIN_SAMPLE_RATE || sampleRate > (long)MAX_SAMPLE_RATE) {
        return 0;
    }

    uint16_t _i2scfgr = SPI_I2SCFGR_I2SMOD_I2S | SPI_I2SCFGR_I2SCFG_MASTER_TX | SPI_I2SCFGR_CKPOL_HIGH;

    if (!_applyFormat(mode, bitsPerSample, _i2scfgr)) {
        return 0;
    }

    // Compute ideal _i2spr value, then apply the configuration
    return _beginCommon(_i2scfgr, compute_i2sspr(sampleRate, bitsPerSample, masterClock), masterClock);
}



int I2SClass::begin(int mode, int bitsPerSample)
{

    if (_state != I2S_STATE_IDLE) {
        return 0;
    }

    uint16_t _i2scfgr = SPI_I2SCFGR_I2SMOD_I2S | SPI_I2SCFGR_I2SCFG_SLAVE_TX;

    if (!_applyFormat(mode, bitsPerSample, _i2scfgr)) {
        return 0;
    }

    return _beginCommon(_i2scfgr, 2 /* not sure if needed, need to recheck Datasheet */, false);
}

void I2SClass::end()
{
    /*
     * Stop first, then tear down.  In circular mode the DMA ISR returns before
     * ever clearing _xf_active, so the old `while (_xf_active) yield;` spun
     * forever for anyone who called end() after start().
     */
    if (_state != I2S_STATE_IDLE) {
        stop();
    }

    {
        IrqLock lock;
        _xf_active = 0;
        _xf_pending = 0;
        _xf_offset = 0;

        dma_disable(_i2sDmaDev, _i2sTxDmaChannel);
        dma_disable(_i2sDmaDev, _i2sRxDmaChannel);
        dma_detach_interrupt(_i2sDmaDev, _i2sTxDmaChannel);
        dma_detach_interrupt(_i2sDmaDev, _i2sRxDmaChannel);
    }

    i2s_dev_disable(_i2s_d);
    spi_peripheral_disable(_i2s_d);

    _state = I2S_STATE_IDLE;
}

/**
 * Changes the sample rate for the i2s peripheral on the fly.
 * @param sampleRate
 * @return
 */

bool I2SClass::setSampleRate(long sampleRate, bool masterClock){
    // Use the same limits as begin(), which are narrower than the old
    // 8000..96000 check and no longer reject rates begin() would accept.
    if (sampleRate < (long)MIN_SAMPLE_RATE || sampleRate > (long)MAX_SAMPLE_RATE) {
        return false;
    }
    if (masterClock) {
        const i2s_pins *mck_pins = dev_to_i2s_pins(_i2s_d);
        if (!mck_pins || mck_pins->i2s_mck == I2S_MCK_NONE) {
            return false; // this board has no MCLK pin
        }
    }
    if (_sampleRate == sampleRate) {
        return true;
    }
    _sampleRate = sampleRate;
    uint16_t _i2spr = 0;

    // Compute ideal _i2spr value
    _i2spr = compute_i2sspr(_sampleRate, _width, masterClock);

    if (masterClock) {
        _i2spr |= SPI_I2SPR_MCKOE; // enable Masterclock signal
        configure_i2s_gpio(_i2s_d, true);
    } else {
        configure_i2s_gpio(_i2s_d, false);
    }

    uint16_t _enabled = i2s_is_enabled (_i2s_d);
    if (_enabled) i2s_dev_disable (_i2s_d);
    _i2s_d->regs->I2SPR = _i2spr; // set prescaler for sample rate
    if (_enabled) i2s_dev_enable (_i2s_d);
    return true;
}


/*
 * Point the driver at a caller owned double buffer.
 *
 * Every access goes through xfHalf(), so an external buffer behaves exactly
 * like the internal one. The caller keeps the promises the driver makes for
 * its own array: 4-byte alignment (the DMA moves 16-bit words and peek() reads
 * whole 32-bit samples), both halves a whole number of 32-bit words, and the
 * memory reserved for the driver while a transfer is in flight.
 *
 * Refused while a transfer is running: the DMA command still points at the old
 * buffer, so swapping it underneath would send or scribble on the wrong memory.
 */
bool I2SClass::attachBuffer(void *buffer, uint16_t bytes)
{
    if (buffer == NULL || ((uintptr_t)buffer & 3) != 0 || bytes < 16 || (bytes & 7) != 0) {
        return false;
    }

    if (_xf_active || _state == I2S_STATE_TRANSMIT || _state == I2S_STATE_RECEIVE) {
        return false;
    }

    {
        IrqLock lock;
        _xf_buf = (uint8_t *)buffer;
        _xf_halfBytes = bytes / 2;
        _xf_offset = 0;
        _xf_pending = 0;
    }

    return true;
}

/*
 * Go back to the buffer built into the class. False when the library was
 * compiled without one (I2S_BUFFER_SIZE == 0).
 */
bool I2SClass::useInternalBuffer()
{
#if I2S_BUFFER_SIZE > 0
    if (_xf_active || _state == I2S_STATE_TRANSMIT || _state == I2S_STATE_RECEIVE) {
        return false;
    }

    {
        IrqLock lock;
        _xf_buf = (uint8_t *)_xf_data;
        _xf_halfBytes = I2S_BUFFER_SIZE;
        _xf_offset = 0;
        _xf_pending = 0;
    }

    return true;
#else
    return false;
#endif
}

/**
 * Starts TX or RX in circular DMA mode. Will not stop until stopped with the stop or pause functions.
 * The registered callback functions will be called at half and complete buffer transfer, and DMA will continue
 * in circular mode. It's the user code responsibility to move data in or out of the i2s buffer.
 * @param isTX true for TX and false for RX
 * @return true if the i2s device was ready and could be set to TX or RX mode.
 *         false if the i2s peripheral was already in TX or RX mode. In that it does not change anything.
 */
bool I2SClass::start(bool isTX)
{
    /*
     * Nothing to move without a buffer: that is only possible when the library
     * is built with I2S_BUFFER_SIZE == 0 and the application has not attached
     * one yet.
     */
    if (_xf_buf == NULL) {
        return false;
    }

    if (isTX) {
        switch (_state) {
        case I2S_STATE_READY:
            i2s_dev_transmit(_i2s_d);
            _state = I2S_STATE_TRANSMIT;
            break;
        case I2S_STATE_TRANSMIT:
            break;
        default:
            return false;
        }
        _circular = true;
        _xf_active = true;
        _xf_offset = 0;

        dma_setup_transfer(_i2sDmaDev, _i2sTxDmaChannel, &_i2s_d->regs->DR, DMA_SIZE_16BITS,
                (volatile uint16_t*)_xf_buf, DMA_SIZE_16BITS, (DMA_CIRC_MODE | DMA_MINC_MODE |  DMA_FROM_MEM | DMA_HALF_TRNS | DMA_TRNS_CMPLT));

        dma_set_num_transfers(_i2sDmaDev, _i2sTxDmaChannel, _xf_halfBytes); //one int16 per byte of a half, so this covers both halves

        /*
         * Clear this channel's ISR bits before arming the interrupt.  A flag left
         * pending by a previous transfer would otherwise fire EventCallback() the
         * moment the channel is enabled, which takes the "buffer not full" branch
         * and tears down the transfer that was just started.
         */
        dma_clear_isr_bits(_i2sDmaDev, _i2sTxDmaChannel);

        dma_attach_interrupt(_i2sDmaDev, _i2sTxDmaChannel, _eventCallback);

        dma_enable(_i2sDmaDev, _i2sTxDmaChannel);

        spi_tx_dma_enable(_i2s_d);
    }
    else {
        switch (_state) {
        case I2S_STATE_READY:
            i2s_dev_receive(_i2s_d);
            _state = I2S_STATE_RECEIVE;
            break;
        case I2S_STATE_RECEIVE:
            break;
        default:
            return false;
        }
        _circular = true;
        _xf_active = true;
        _xf_offset = 0;

        dma_setup_transfer(_i2sDmaDev, _i2sRxDmaChannel, &_i2s_d->regs->DR, DMA_SIZE_16BITS,
                (uint16_t*)xfHalf(0), DMA_SIZE_16BITS, (DMA_CIRC_MODE | DMA_MINC_MODE | DMA_HALF_TRNS | DMA_TRNS_CMPLT));

        dma_set_num_transfers(_i2sDmaDev, _i2sRxDmaChannel, _xf_halfBytes);

        dma_clear_isr_bits(_i2sDmaDev, _i2sRxDmaChannel); // see the note above

        dma_attach_interrupt(_i2sDmaDev, _i2sRxDmaChannel, _eventCallback);

        dma_enable(_i2sDmaDev, _i2sRxDmaChannel);

        spi_rx_dma_enable(_i2s_d);
    }

    // TODO: Check if we need to enable and disable interrupts here
    return true;
}

/**
 * Stops sending or receiving data and reset all counters to 0.
 * @return true if the peripheral was in TX or RX mode and successfully stopped
 *         false if it was not in TX or RX mode.
 */

bool I2SClass::stop()
{
    if (!pause(true)) return false;
    _state = I2S_STATE_READY;
    {
        IrqLock lock;
        _xf_active = 0;
        _xf_pending = 0;
        _xf_offset = 0;
    }
    return true;
}

/**
 * Pauses/unpauses the DMA transfer but stopping DMA requests from the i2s peripheral.
 * Does not change any counter value, and does not change the mode (TX or RX)
 * @param pause: true to pause the peripheral, false to unpase
 * @return true if the peripheral was in TX or RX mode and successfully paused.
 *         false if it was not in TX or RX mode.
 */

bool I2SClass::pause(bool pause)
{
    if (pause){
        switch (_state) {
        case I2S_STATE_IDLE:
        case I2S_STATE_READY:
            return false;
        case I2S_STATE_RECEIVE:
            spi_rx_dma_disable(_i2s_d);
            //dma_detach_interrupt(_i2sDmaDev, _i2sRxDmaChannel);
            break;
        case I2S_STATE_TRANSMIT:
            spi_tx_dma_disable(_i2s_d);
            //dma_detach_interrupt(_i2sDmaDev, _i2sTxDmaChannel);
            break;
        }
    }
    else{
        switch (_state) {
        case I2S_STATE_IDLE:
        case I2S_STATE_READY:
            return false;
        case I2S_STATE_RECEIVE:
            //dma_attach_interrupt(_i2sDmaDev, _i2sRxDmaChannel, _eventCallback);
            spi_rx_dma_enable(_i2s_d);
            break;
        case I2S_STATE_TRANSMIT:
            //dma_attach_interrupt(_i2sDmaDev, _i2sTxDmaChannel, _eventCallback);
            spi_tx_dma_enable(_i2s_d);
            break;
        }
    }
    return true;
}

/*
 * Put the peripheral into the requested direction.  Every Stream entry point
 * starts here: a transfer can only begin from READY, and asking for the
 * direction it is already in is not an error.
 */
bool I2SClass::_enterDirection(bool isTX)
{
    if (_xf_buf == NULL) {
        return false;
    }
    if (isTX) {
        switch (_state) {
        case I2S_STATE_READY:
            i2s_dev_transmit(_i2s_d);
            _state = I2S_STATE_TRANSMIT;
            return true;
        case I2S_STATE_TRANSMIT:
            return true;
        default:
            return false;
        }
    }

    switch (_state) {
    case I2S_STATE_READY:
        i2s_dev_receive(_i2s_d);
        _state = I2S_STATE_RECEIVE;
        return true;
    case I2S_STATE_RECEIVE:
        return true;
    default:
        return false;
    }
}

/*
 * Load and enable one non-circular DMA transfer out of buffer xf_index, then
 * let the peripheral raise DMA requests.  The interrupt is attached here, not
 * at begin(), so the handler only exists while a transfer is in flight.
 */
void I2SClass::_dmaStartTx(uint32_t xf_index)
{
    dma_setup_transfer(_i2sDmaDev, _i2sTxDmaChannel, &_i2s_d->regs->DR, DMA_SIZE_16BITS,
            (volatile uint16_t*)xfHalf(xf_index), DMA_SIZE_16BITS, (DMA_MINC_MODE |  DMA_FROM_MEM | DMA_TRNS_CMPLT));

    dma_set_num_transfers(_i2sDmaDev, _i2sTxDmaChannel, _xf_halfBytes / 2);

    dma_attach_interrupt(_i2sDmaDev, _i2sTxDmaChannel, _eventCallback);

    dma_enable(_i2sDmaDev, _i2sTxDmaChannel);

    spi_tx_dma_enable(_i2s_d);
}

/*
 * The receive side of _dmaStartTx().  The peripheral's DMA request goes on
 * last, once the channel is configured and running, so no request can turn up
 * for a channel that is not set up yet.
 */
void I2SClass::_dmaStartRx(uint32_t xf_index)
{
    dma_setup_transfer(_i2sDmaDev, _i2sRxDmaChannel, &_i2s_d->regs->DR, DMA_SIZE_16BITS,
            (uint16_t*)xfHalf(xf_index), DMA_SIZE_16BITS, (DMA_MINC_MODE | DMA_TRNS_CMPLT));

    dma_set_num_transfers(_i2sDmaDev, _i2sRxDmaChannel, _xf_halfBytes / 2);

    dma_attach_interrupt(_i2sDmaDev, _i2sRxDmaChannel, _eventCallback);

    dma_enable(_i2sDmaDev, _i2sRxDmaChannel);

    spi_rx_dma_enable(_i2s_d);
}

/*
 * Arm a non-circular receive transfer if one is not already in flight.
 *
 * available(), peek() and read() all have to do this before they can look at
 * any data: whichever of them is called first after a transfer completed is
 * the one that hands the next buffer to the DMA engine.  A completion that
 * arrived while the previous buffer was still being drained is picked up from
 * _xf_pending.  The caller must hold IrqLock: the index/count flip below is
 * the same word the DMA ISR writes.
 */
void I2SClass::_rxArm()
{
    if (_xf_active) {
        return;
    }

    uint32_t xf_offset = _xf_offset;
    uint32_t xf_index  = xf_offset >> 31;
    uint32_t xf_count  = xf_offset & 0x7fffffff;

    if (xf_count != 0) {
        return;
    }

    if (_xf_pending)
    {
        _xf_pending = false;
        xf_count = _xf_halfBytes;
    }

    _xf_active = true;
    _xf_offset = ((xf_index ^ 1) << 31) | xf_count;

    _dmaStartRx(xf_index);
}

/*
 * How many bytes are waiting in the receive buffer.  Inherited from the
 * Adafruit library; the count is a single aligned word, so it needs no guard.
 */

int I2SClass::available()
{
    if (!_enterDirection(false)) {
        return 0;
    }

    {
        IrqLock lock;
        _rxArm();
    }

    return (_xf_offset & 0x7fffffff);
}

/* What is this function for? inherited from adafruit?
 *
 */

int I2SClass::peek()
{
    uint32_t xf_offset, xf_index, xf_count;

    if (!_enterDirection(false)) {
        return 0;
    }

    {
        /* Arming flips the index/count word that the DMA ISR also writes. */
        IrqLock lock;
        _rxArm();
    }

    xf_offset = _xf_offset;
    xf_index  = xf_offset >> 31;
    xf_count  = xf_offset & 0x7fffffff;

    if (_width == 32)
    {
        if (xf_count >= 4) {
            return *((int32_t*)&(xfHalf(xf_index)[xf_count - 4]));
        }
    }

    else if (_width == 16)
    {
        if (xf_count >= 2) {
            return *((int16_t*)&(xfHalf(xf_index)[xf_count - 2]));
        }
    }
    else
    {
        if (xf_count >= 1) {
            return *((uint8_t*)&(xfHalf(xf_index)[xf_count - 1]));
        }
    }
    return 0;
}

int I2SClass::read()
{
    if (_width == 32)      { int32_t temp; if (read(&temp, 4)) { return temp; } }
    else if (_width == 16) { int16_t temp; if (read(&temp, 2)) { return temp; } }

    return 0;
}

/*
 * another weird function, likely inherited from adafruit
*/

int I2SClass::read(void* buffer, size_t size)
{
    if (!_enterDirection(false)) {
        return 0;
    }

    uint32_t xf_index, xf_count;

    {
        IrqLock lock;
        _rxArm();

        uint32_t xf_offset = _xf_offset;
        xf_index = xf_offset >> 31;
        xf_count = xf_offset & 0x7fffffff;

        if (size > xf_count) {
            size = xf_count;
        }

        if (size) {
            xf_count -= size;
        }
    }

    if (size)
    {
        /*
         * The shortened count is only published once the copy is done.  The DMA
         * ISR will not load another transfer into a buffer that still holds
         * unread data, so this buffer cannot be overwritten while it is copied
         * out; publishing first would let a completing transfer re-arm the DMA
         * onto the bytes still being read.
         */
        memcpy(buffer, xfHalf(xf_index) + xf_count, size);
    }

    {
        IrqLock lock;
        _xf_offset = (xf_index << 31) | xf_count;
        _rxArm();
    }

    return size;
}

void I2SClass::flush()
{
}
/**
 * Returns the number of bytes available in the i2s buffer when in TX mode.
 * If in RX mode, it will return 0.
 * @return the number of bytes available for write in the current i2s buffer. If both buffers are full, returns 0
 */

size_t I2SClass::availableForWrite()
{
    if (!_enterDirection(true)) {
        return 0;
    }

    IrqLock lock;
    return _xf_halfBytes - (_xf_offset & 0x7fffffff);
}

/**
 * Writes a byte to the i2s buffer, converting it to uint16 (smallest data type in the F1 i2s peripheral)
 * If the state was Ready it will set it to TX, and if the current buffer fills up,
 * it will initiate a DMA transfer
 * @param sample: Byte to send.
 * @return 1 if the byte could be queued successfully.
 *         0 otherwise.
 */
size_t I2SClass::write(uint8_t sample)
{
    // This is pretty much pointless since the smaller size the F1 can send is 16 bits. 8bits wouldn't do much
    return write((int16_t)sample);
}

/*
 * Is this function below needed at all?
 */

size_t I2SClass::write(const uint8_t *buffer, size_t size)
{
    return write((const void*)buffer, size);
}


/**
 * Writes a int16 to the i2s buffer. If the state was Ready it will set it to TX, and if the current buffer fills up,
 * it will initiate a DMA transfer
 * @param sample: uint16 to send.
 * @return 1 if the byte could be queued successfully.
 *         0 otherwise.
 */

size_t I2SClass::write(int16_t sample)
{
    if (_width == 0) {
        return 0;
    }
    if (_width == 16) {
        return write((const void*)&sample, sizeof(sample));
    }
    /*
     * 24- and 32-bit samples travel in a 32-bit frame, so widen instead of
     * reading sizeof(int16_t) bytes' worth of stack past &sample.  The old loop
     * also never terminated when write() returned 0 for a full buffer, because
     * `sent` stayed put while the condition stayed true.
     */
    int32_t widened = (int32_t)sample;
    return write((const void*)&widened, sizeof(widened));
}

/**
 * Writes a int32 to the i2s buffer. If the state was Ready it will set it to TX, and if the current buffer fills up,
 * it will initiate a DMA transfer
 * @param int32 to be queue.
 * @return 1 if the byte could be queued successfully.
 *         0 otherwise.
 */

size_t I2SClass::write(int32_t sample)
{
    if (_width == 0) {
        return 0;
    }
    if (_width == 16) {
        int16_t narrowed = (int16_t)sample;
        return write((const void*)&narrowed, sizeof(narrowed));
    }
    return write((const void*)&sample, sizeof(sample));
}

/*
 * This is the real write one. It will dump data into the buffer, then initiate a non-circular dma transfer to send that data
 * It's here for compatibility with the adafruit i2s library. Circular DMA is much better
 */

size_t I2SClass::write(const void *buffer, size_t size)
{
    uint32_t xf_offset, xf_index, xf_count;

    if (!_enterDirection(true)) {
        return 0;
    }

    /*
     * 24-bit data is carried in a 32-bit frame (CHLEN_32_BIT/DATLEN_24_BIT), so
     * it is word aligned like 32-bit; only 16-bit frames are halfword aligned.
     */
    if (_width == 16) { size &= ~(size_t)1; }
    else              { size &= ~(size_t)3; }

    /*
     * Reserve the space under the guard, then copy with interrupts enabled.  The
     * count is advanced before the memcpy so a concurrent ISR can never hand the
     * same bytes out twice.
     */
    {
        IrqLock lock;

        xf_offset = _xf_offset;
        xf_index  = xf_offset >> 31;
        xf_count  = xf_offset & 0x7fffffff;

        if ((xf_count + size) > _xf_halfBytes) {
            size = _xf_halfBytes - xf_count;
        }

        if (size)
        {
            _xf_offset = (xf_index << 31) | (xf_count + size);
        }
    }

    if (size)
    {
        memcpy(xfHalf(xf_index) + xf_count, buffer, size);
    }

    {
        IrqLock lock;

        if (!_xf_active)
        {
            xf_offset = _xf_offset;
            xf_index  = xf_offset >> 31;
            xf_count  = xf_offset & 0x7fffffff;

            if (xf_count == _xf_halfBytes)
            {
                _xf_active = true;
                _xf_offset = (xf_index ^ 1) << 31;

                _dmaStartTx(xf_index);
            }
        }
    }

    return size;
}
/*
 * Setup the callback functions
 */

void I2SClass::onReceive(void(*callback)(void))
{
    _receiveCallback = callback;
}

void I2SClass::onTransmit(void(*callback)(void))
{
    _transmitCallback = callback;
}

/*
 *
 */
void I2SClass::EventCallback()
{
    if (_circular == true){
        switch (_state) {
        case I2S_STATE_TRANSMIT:
            // Already in ISR context: dma_get_irq_cause clears the flags for us,
            // and forcing interrupts() back on would re-enable a caller's
            // critical section.
            event = dma_get_irq_cause(_i2sDmaDev, _i2sTxDmaChannel);
            if (_transmitCallback)
            {
                _transmitCallback();
            }
            break;
        case I2S_STATE_RECEIVE:
            // This is the RX half: querying the TX channel left the RX flags set
            // and reported the wrong cause.
            event = dma_get_irq_cause(_i2sDmaDev, _i2sRxDmaChannel);
            if (_receiveCallback)
            {
                _receiveCallback();
            }
            break;
        default:
            return;
        }
        return; // return, nothing else to do in circular mode
    }
/*
 * continue here if not in circular mode
 */
    uint32_t xf_offset, xf_index, xf_count;

    xf_offset = _xf_offset;
    xf_index  = xf_offset >> 31;
    xf_count  = xf_offset & 0x7fffffff;

    if (_state == I2S_STATE_RECEIVE)
    {
        /*
         * If we have an empty buffer, keep receiving
         */
        if (xf_count == 0)
        {
            _xf_offset = ((xf_index ^ 1) << 31) | _xf_halfBytes;

            _dmaStartRx(xf_index);
        }
        else
            /*
             * Buffers are full, stop receiving. May be ok to just ignore and overwrite though
             */
        {
            // TODO: Perhaps disable interrutps if we are done, right now we disable dma only
            _xf_pending = true;
            _xf_active = false;

            dma_detach_interrupt(_i2sDmaDev, _i2sRxDmaChannel);

            spi_rx_dma_disable(_i2s_d);
            _state = I2S_STATE_READY;
        }

        if (_receiveCallback)
        {
            _receiveCallback();
        }
    }

    else if (_state == I2S_STATE_TRANSMIT)
    {
        if (xf_count == _xf_halfBytes)
            /*
             * We have a full buffer to send, so let's send it.
             */
        {
            _xf_offset = (xf_index ^ 1) << 31;

            _dmaStartTx(xf_index);
        }
        else
            /*
             * The other buffer is not full yet
             */
        {
            // TODO: disable interrutps if we are done, or at least disable DMA requests from SPI
            // so other devices can use the DMA channel.
            _xf_active = false;

            dma_detach_interrupt(_i2sDmaDev, _i2sTxDmaChannel);

            spi_tx_dma_disable(_i2s_d);

            _state = I2S_STATE_READY;
        }

        if (_transmitCallback)
        {
            _transmitCallback();
        }
    }
}

/* This is the static ISR, need to discern who called it to then call a different one
 * At the moment just set 2 of them, they are short anyway
 */

void I2SClass::_i2s2EventCallback()
{
    _i2s2_this->EventCallback();
}
#if BOARD_HAVE_SPI3
void I2SClass::_i2s3EventCallback()
{
    _i2s3_this->EventCallback();
}
#endif

#if I2S_INTERFACES_COUNT > 0
/*
 * Nothing here at the moment, we don't even have that define in the core.
 * Would be better to check whether there are 3 SPI ports or not.
 */
#endif

/*
 * Auxiliary functions, similar to libmaple spi.
 * It returns the pins used by that i2s device.
 * May want to move them to a separate file.
 */

static const i2s_pins* dev_to_i2s_pins(spi_dev *dev) {
    switch (dev->clk_id) {
    case RCC_SPI2: return board_i2s_pins;
#if BOARD_HAVE_SPI3
    case RCC_SPI3: return &board_i2s_pins[1];
#endif
    default:       return NULL;
    }
}

/* This functions disables any ongoing hardware timer related to the same pins
 * A similar function also exists in the spi library, may need to rename it,
 * or check if it's defined already, since otherwise including SPI in the same sketch may clash
 * Could make it part of the class, but would be a waste of program space
 */
static void i2s_disable_pwm(const stm32_pin_info *i) {
    if (i->timer_device) {
        timer_set_mode(i->timer_device, i->timer_channel, TIMER_DISABLED);
    }
}

/**
 *  \brief Similar to libmaple for spi. It configures the i2s pins as Alternate Function
 *  
 *  \param [in] dev Pointer to an spi device struct.
 *  \param [in] masterclk Indicates if the MCLK pin will be used.
 *  \return Nothing.
 *  
 *  \details Details
 */
static void configure_i2s_gpio(spi_dev *dev, bool masterclk) {
    const i2s_pins *pins = dev_to_i2s_pins(dev);

    if (!pins) {
        return;
    }


    const stm32_pin_info *i2s_ws = &PIN_MAP[pins->i2s_ws];
    const stm32_pin_info *i2s_ck = &PIN_MAP[pins->i2s_ck];
    const stm32_pin_info *i2s_sd = &PIN_MAP[pins->i2s_sd];

    i2s_disable_pwm(i2s_ws);
    i2s_disable_pwm(i2s_ck);
    i2s_disable_pwm(i2s_sd);
    gpio_set_mode(i2s_ws->gpio_device, i2s_ws->gpio_bit, GPIO_AF_OUTPUT_PP);
    gpio_set_mode(i2s_ck->gpio_device, i2s_ck->gpio_bit, GPIO_AF_OUTPUT_PP);
    gpio_set_mode(i2s_sd->gpio_device, i2s_sd->gpio_bit, GPIO_AF_OUTPUT_PP);

    if (masterclk && pins->i2s_mck != I2S_MCK_NONE) {
        const stm32_pin_info *i2s_mck = &PIN_MAP[pins->i2s_mck];
        i2s_disable_pwm(i2s_mck);
        gpio_set_mode(i2s_mck->gpio_device, i2s_mck->gpio_bit, GPIO_AF_OUTPUT_PP);
    }


}

/**
 *  \brief Calculates the optimal value for the i2s pre-scaler
 *  	   This function is almost copied from the HAL one.
 *  
 *  \param [in] sampleRate Sample rate in Hz
 *  \param [in] bitsPerSample Bit per sample per channel
 *  \param [in] masterClock Whether MCLK will need to be output
 *  \return 16bit value to be loaded in the i2s device pre-scaler register
 *  
 *  \details Details
 */
static uint16_t compute_i2sspr(long sampleRate, int bitsPerSample, bool masterClock) {
    /* Todo: Make sourceclock come from the compile options, so it can calculate correctly for other core speeds
     * I think this is done
     */
    uint16_t i2sdiv = 2, i2sodd = 0, packetlength = 1;
    uint32_t tmp = 0;
    //uint32_t sourceclock = 72000000;
    uint32_t sourceclock = F_CPU;
    /* Check the frame length (For the Prescaler computing) */
    if(bitsPerSample == 16)
    {
        /* Packet length is 16 bits */
        packetlength = 1;
    }
    else
    {
        /* Packet length is 32 bits */
        packetlength = 2;
    }
    /* Compute the Real divider depending on the MCLK output state with a decimal */
    if(masterClock)
    {
        /* MCLK output is enabled */
        tmp = (uint16_t)(((((sourceclock / 256) * 10) / sampleRate)) + 5);
    }
    else
    {
        /* MCLK output is disabled */
        tmp = (uint16_t)(((((sourceclock / (32 * packetlength)) *10 ) / sampleRate)) + 5);
    }

    /* Remove the decimal */
    tmp = tmp / 10;  

    /* Check the parity of the divider */
    i2sodd = (uint16_t)(tmp & (uint16_t)0x0001);

    /* Compute the i2sdiv prescaler */
    i2sdiv = (uint16_t)((tmp - i2sodd) / 2);

    /* Get the Mask for the Odd bit (SPI_I2SPR[8]) register */
    i2sodd = (uint16_t) (i2sodd << 8);
    return (i2sdiv | i2sodd);
}
