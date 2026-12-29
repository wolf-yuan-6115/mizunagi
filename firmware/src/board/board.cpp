/*
 * Mizunagi firmware and web app for the USB-C headphone DAC
 * Copyright (C) 2026 Wolf Yuan (me at wolf-yuan.dev)
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Affero General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "audio/analysis.hpp"
#include "audio/equalizer.hpp"
#include "board.hpp"
#include "console/log.hpp"
#include "controls/led.hpp"

#include "clock_config.h"
#include "fsl_dmamux.h"
#include "fsl_edma.h"
#include "fsl_iomuxc.h"
#include "fsl_lpi2c.h"
#include "fsl_sai.h"

#include <algorithm>

namespace mizunagi {
namespace {

constexpr std::uint32_t amp_pin = 1u << 20;
constexpr std::uint32_t jack_pin = 1u << 21;
constexpr std::uint32_t lock_pin = 1u;
constexpr unsigned audio_channel = 15; // Highest of the default fixed eDMA priorities.
constexpr std::array output_pins{11u, 5u, 19u, 14u, 3u};
constexpr unsigned dac_address = 0x48;
constexpr std::uint32_t converter_startup_ms = 100;

alignas(32) __attribute__((section(".dma"))) PcmRing pcm;
alignas(32) __attribute__((section(".dma"))) std::array<StereoFrame, max_block_frames> pcm_blocks[2];
alignas(32) __attribute__((section(".dma"))) edma_tcd_t audio_tcds[2];
// Only DMA buffers need non-cacheable OCRAM. Keep the working PCM in
// DTCM when multiple readers need the same block for EQ and analysis.
std::array<StereoFrame, max_block_frames> processing_block;
std::atomic<std::uint32_t> ticks;
std::atomic<std::uint32_t> tick_wraps;
Board* board_instance;

void gpio_write(unsigned bit, bool high)
{
    if (high) {
        GPIO1->DR_SET = 1u << bit;
    } else {
        GPIO1->DR_CLEAR = 1u << bit;
    }
}

void i2s_pins(bool enabled)
{
    if (enabled) {
        constexpr auto drive = IOMUXC_SW_PAD_CTL_PAD_DSE(4) | IOMUXC_SW_PAD_CTL_PAD_SPEED(2) |
                               IOMUXC_SW_PAD_CTL_PAD_SRE(1);
        IOMUXC_SetPinConfig(IOMUXC_GPIO_06_SAI1_TX_BCLK, drive);
        IOMUXC_SetPinConfig(IOMUXC_GPIO_07_SAI1_TX_SYNC, drive);
        IOMUXC_SetPinConfig(IOMUXC_GPIO_04_SAI1_TX_DATA00, drive);
        IOMUXC_SetPinMux(IOMUXC_GPIO_06_SAI1_TX_BCLK, 0);
        IOMUXC_SetPinMux(IOMUXC_GPIO_07_SAI1_TX_SYNC, 0);
        IOMUXC_SetPinMux(IOMUXC_GPIO_04_SAI1_TX_DATA00, 0);
    } else {
        GPIO1->DR_CLEAR = (1u << 6) | (1u << 7) | (1u << 4);
        IOMUXC_SetPinMux(IOMUXC_GPIO_06_GPIOMUX_IO06, 0);
        IOMUXC_SetPinMux(IOMUXC_GPIO_07_GPIOMUX_IO07, 0);
        IOMUXC_SetPinMux(IOMUXC_GPIO_04_GPIOMUX_IO04, 0);
    }
}

bool lock_audio_pll(const Rate& rate)
{
    CCM_ANALOG->PLL_AUDIO = CCM_ANALOG_PLL_AUDIO_POWERDOWN_MASK | CCM_ANALOG_PLL_AUDIO_BYPASS_MASK;
    CCM_ANALOG->PLL_AUDIO_NUM = rate.family_441 ? 105600 : 768000;
    CCM_ANALOG->PLL_AUDIO_DENOM = 1000000;
    CCM_ANALOG->MISC2_CLR = CCM_ANALOG_MISC2_AUDIO_DIV_MSB_MASK | CCM_ANALOG_MISC2_AUDIO_DIV_LSB_MASK;
    CCM_ANALOG->PLL_AUDIO = CCM_ANALOG_PLL_AUDIO_ENABLE_MASK | CCM_ANALOG_PLL_AUDIO_BYPASS_MASK |
                            CCM_ANALOG_PLL_AUDIO_DIV_SELECT(rate.family_441 ? 30 : 32) |
                            CCM_ANALOG_PLL_AUDIO_POST_DIV_SELECT(2);
    const auto start = Board::milliseconds();
    while ((CCM_ANALOG->PLL_AUDIO & CCM_ANALOG_PLL_AUDIO_LOCK_MASK) == 0) {
        if (Board::milliseconds() - start >= 5) {
            CLOCK_DeinitAudioPll();
            return false;
        }
    }
    CCM_ANALOG->PLL_AUDIO_CLR = CCM_ANALOG_PLL_AUDIO_BYPASS_MASK;
    return true;
}

bool dac_transfer(std::uint8_t address, lpi2c_direction_t direction, std::uint8_t& value)
{
    lpi2c_master_transfer_t transfer{};
    transfer.slaveAddress = dac_address;
    transfer.direction = direction;
    transfer.subaddress = address;
    transfer.subaddressSize = 1;
    transfer.data = &value;
    transfer.dataSize = 1;
    return LPI2C_MasterTransferBlocking(LPI2C1, &transfer) == kStatus_Success;
}

void stop_audio_dma()
{
    DMAMUX_DisableChannel(DMAMUX, audio_channel);
    EDMA_DisableChannelRequest(DMA0, audio_channel);
    EDMA_DisableChannelInterrupts(DMA0, audio_channel, kEDMA_ErrorInterruptEnable);
    EDMA_ClearChannelStatusFlags(DMA0, audio_channel, kEDMA_InterruptFlag | kEDMA_ErrorFlag | kEDMA_DoneFlag);
    NVIC_ClearPendingIRQ(DMA15_IRQn);
}

} // namespace

Counters counters;

InterruptGuard::InterruptGuard() : primask_(__get_PRIMASK()) { __disable_irq(); }
InterruptGuard::~InterruptGuard() { __set_PRIMASK(primask_); }

Board::Board(bool amp_enabled, bool jack_active_high)
    : amp_enabled_(amp_enabled), jack_active_high_(jack_active_high)
{
}

void Board::initialize()
{
    board_instance = this;
    BOARD_BootClockRUN_400M();
    SysTick_Config(SystemCoreClock / 1000);
    // Use unsigned cycle differences without resetting a debugger's counter.
    DCB->DEMCR = DCB->DEMCR | DCB_DEMCR_TRCENA_Msk;
    DWT->CTRL = DWT->CTRL | DWT_CTRL_CYCCNTENA_Msk;

    constexpr auto open_drain = IOMUXC_SW_PAD_CTL_PAD_ODE(1) | IOMUXC_SW_PAD_CTL_PAD_DSE(3);
    IOMUXC_SetPinConfig(IOMUXC_GPIO_02_LPI2C1_SCL, open_drain);
    IOMUXC_SetPinConfig(IOMUXC_GPIO_01_LPI2C1_SDA, open_drain);
    IOMUXC_SetPinMux(IOMUXC_GPIO_02_LPI2C1_SCL, 1);
    IOMUXC_SetPinMux(IOMUXC_GPIO_01_LPI2C1_SDA, 1);
    CLOCK_SetMux(kCLOCK_Lpi2cMux, 1); // 24 MHz crystal
    CLOCK_SetDiv(kCLOCK_Lpi2cDiv, 0);

    edma_config_t dma_config{};
    EDMA_GetDefaultConfig(&dma_config);
    dma_config.enableHaltOnError = false;
    EDMA_Init(DMA0, &dma_config);
    DMAMUX_Init(DMAMUX);
    DMAMUX_SetSource(DMAMUX, audio_channel, kDmaRequestMuxSai1Tx);
    // USB OUT has 125 us to rearm. A ping-pong refill has a full millisecond.
    NVIC_SetPriority(DMA15_IRQn, 3);
    NVIC_EnableIRQ(DMA15_IRQn);
    NVIC_SetPriority(DMA_ERROR_IRQn, 1);
    NVIC_EnableIRQ(DMA_ERROR_IRQn);
    NVIC_SetPriority(SAI1_IRQn, 1);
    NVIC_EnableIRQ(SAI1_IRQn);

    jack_.edge(milliseconds());
    GPIO1->EDGE_SEL = GPIO1->EDGE_SEL | jack_pin | lock_pin;
    GPIO1->ISR = jack_pin | lock_pin;
    GPIO1->IMR = GPIO1->IMR | jack_pin | lock_pin;
    NVIC_SetPriority(GPIO1_Combined_0_15_IRQn, 0);
    NVIC_SetPriority(GPIO1_Combined_16_31_IRQn, 0);
    NVIC_EnableIRQ(GPIO1_Combined_0_15_IRQn);
    NVIC_EnableIRQ(GPIO1_Combined_16_31_IRQn);
}

std::uint32_t Board::milliseconds()
{
    return ticks.load(std::memory_order_relaxed);
}

std::uint64_t Board::uptime_milliseconds()
{
    InterruptGuard guard;
    return (std::uint64_t{tick_wraps.load(std::memory_order_relaxed)} << 32) | milliseconds();
}

bool Board::jack_inserted() const
{
    return ((GPIO1->PSR & jack_pin) != 0) == jack_active_high_;
}

bool Board::jack_confirmed()
{
    InterruptGuard guard;
    return jack_.confirmed(jack_inserted() && (GPIO1->ISR & jack_pin) == 0, milliseconds());
}

bool Board::button_pressed(unsigned pin)
{
    return (GPIO1->PSR & (1u << pin)) == 0;
}

bool Board::vbus_valid()
{
    return (USB_ANALOG->INSTANCE[0].VBUS_DETECT_STAT & USB_ANALOG_VBUS_DETECT_STAT_VBUS_VALID_MASK) != 0;
}

void Board::output(Output signal, bool high)
{
    if (signal == Output::reset) {
        if (high) {
            lpi2c_master_config_t config{};
            LPI2C_MasterGetDefaultConfig(&config);
            config.baudRate_Hz = 100000;
            config.pinLowTimeout_ns = 1500000;
            LPI2C_MasterInit(LPI2C1, &config, 24000000);
        } else {
            CLOCK_EnableClock(kCLOCK_Lpi2c1);
            LPI2C_MasterDeinit(LPI2C1);
        }
    }
    if (signal == Output::analog) {
        // Publish the start time and 8V_EN together for the USB interrupt.
        InterruptGuard guard;
        gpio_write(output_pins[static_cast<unsigned>(signal)], high);
        converter_started_at_ = high ? std::optional{milliseconds()} : std::nullopt;
        return;
    }
    gpio_write(output_pins[static_cast<unsigned>(signal)], high);
}

bool Board::converter_starting()
{
    // Called with USB interrupts excluded. Retire the window permanently on expiry.
    if (converter_started_at_ && milliseconds() - *converter_started_at_ >= converter_startup_ms) {
        converter_started_at_.reset();
    }
    return converter_started_at_.has_value() && !(GPIO1->DR & amp_pin);
}

bool Board::read_dac(std::uint8_t address, std::uint8_t& value)
{
    return dac_transfer(address, kLPI2C_Read, value);
}

bool Board::write_dac(std::uint8_t address, std::uint8_t value)
{
    if (dac_transfer(address, kLPI2C_Write, value)) {
        return true;
    }
    amp_off();
    return false;
}

bool Board::dac_update(std::uint8_t address, std::uint8_t mask, std::uint8_t value)
{
    std::uint8_t previous{};
    if (!read_dac(address, previous)) {
        amp_off();
        return false;
    }
    return write_dac(address, static_cast<std::uint8_t>((previous & ~mask) | (value & mask)));
}

bool Board::dac_identified()
{
    std::uint8_t value{};
    return read_dac(0x40, value) && (value & 0x1c) == 0x10;
}

bool Board::configure_dac()
{
    // The ES9018K2M lost lock at 48 kHz on the bench with the default I²S
    // bandwidth (5). Setting 10 held lock. Preserve the DSD setting in bits 3:0.
    constexpr std::uint8_t bandwidth_register = 0x0c;
    constexpr std::uint8_t i2s_mask = 0xf0;
    constexpr std::uint8_t i2s_bandwidth = 0xa0;
    if (!mute(true) || !write_dac(0x01, 0x80) ||
        !dac_update(bandwidth_register, i2s_mask, i2s_bandwidth)) {
        return false;
    }
    std::uint8_t value{};
    if (!read_dac(bandwidth_register, value) || (value & i2s_mask) != i2s_bandwidth) {
        return false;
    }
    logging::write(logging::Level::info, "dac", "DPLL register 0x0C=0x%02X", unsigned(value));
    return true;
}

bool Board::mute(bool enabled)
{
    const std::uint8_t bits = enabled ? 0x03 : 0;
    std::uint8_t status{};
    if (!dac_update(0x07, 0x03, bits) || !read_dac(0x07, status) || (status & 0x03) != bits) {
        amp_off();
        return false;
    }
    logging::write(logging::Level::info, "dac", "Soft mute %s, register 0x07=0x%02X",
                   enabled ? "on" : "off", unsigned(status));
    return true;
}

bool Board::bias_to_ground()
{
    return dac_update(0x0e, 0x80, 0);
}

bool Board::attenuation(std::uint8_t code)
{
    std::uint8_t left{}, right{};
    if (!write_dac(0x0f, code) || !write_dac(0x10, code) ||
        !read_dac(0x0f, left) || !read_dac(0x10, right) || left != code || right != code) {
        amp_off();
        return false;
    }
    // Verify each ramp step and log only the startup, -30 dB and unity settings.
    if (code == 120 || code == 60 || code == 0) {
        logging::write(logging::Level::info, "dac", "Attenuation L=%u R=%u", unsigned(left), unsigned(right));
    }
    return true;
}

bool Board::start_sai(const Rate& rate, std::uint32_t session)
{
    if (!eq::processor.prepare(eq::settings.working, rate.hz, false)) return false;
    if (!lock_audio_pll(rate)) {
        return false;
    }

    CLOCK_SetMux(kCLOCK_Sai1Mux, 2); // PLL4
    CLOCK_SetDiv(kCLOCK_Sai1PreDiv, 3);
    CLOCK_SetDiv(kCLOCK_Sai1Div, 1);
    SAI_Init(SAI1);
    sai_transceiver_t tx{};
    SAI_GetClassicI2SConfig(&tx, kSAI_WordWidth32bits, kSAI_Stereo, kSAI_Channel0Mask);
    tx.fifo.fifoWatermark = 4;
    SAI_TxSetConfig(SAI1, &tx);
    SAI1->TCR2 = (SAI1->TCR2 & ~I2S_TCR2_DIV_MASK) | I2S_TCR2_DIV(rate.bit_clock_divider / 2 - 1);

    const unsigned frames = rate.block_frames();
    for (unsigned i = 0; i < 2; ++i) {
        pcm_blocks[i].fill({});
        EDMA_TcdReset(&audio_tcds[i]);
        edma_transfer_config_t transfer{};
        EDMA_PrepareTransfer(&transfer, pcm_blocks[i].data(), 4,
                             reinterpret_cast<void*>(SAI_TxGetDataRegisterAddress(SAI1, 0)),
                             4, 4, frames * sizeof(StereoFrame), kEDMA_MemoryToPeripheral);
        EDMA_TcdSetTransferConfig(&audio_tcds[i], &transfer, &audio_tcds[1 - i]);
        EDMA_TcdEnableInterrupts(&audio_tcds[i], kEDMA_MajorInterruptEnable);
    }

    InterruptGuard guard;
    pcm.reset();
    suppression_.store(0);
    block_frames_ = frames;
    prefill_frames_ = PcmRing::prefill_frames(rate);
    last_fall_.reset();
    missed_blocks_ = 0;
    primed_.store(false, std::memory_order_relaxed);
    active_session_.store(session, std::memory_order_relaxed);
    EDMA_ResetChannel(DMA0, audio_channel);
    EDMA_InstallTCD(DMA0, audio_channel, &audio_tcds[0]);
    // Prime two zero frames before the first BCLK edge.
    for (unsigned word = 0; word < 4; ++word) {
        SAI1->TDR[0] = 0;
    }
    __DSB();
    DMAMUX_EnableChannel(DMAMUX, audio_channel);
    EDMA_EnableChannelInterrupts(DMA0, audio_channel, kEDMA_ErrorInterruptEnable);
    EDMA_EnableChannelRequest(DMA0, audio_channel);
    SAI_TxEnableDMA(SAI1, kSAI_FIFORequestDMAEnable, true);
    i2s_pins(true);
    SAI_TxEnable(SAI1, true);
    SAI_TxEnableInterrupts(SAI1, kSAI_FIFOErrorInterruptEnable);
    timing_.start(USB->FRINDEX);
    accepting_.store(true, std::memory_order_release);
    return true;
}

void Board::stop_sai()
{
    InterruptGuard guard;
    silence();
    if (block_frames_ == 0) {
        return;
    }
    i2s_pins(false);
    SAI1->TCSR = 0;
    stop_audio_dma();
    NVIC_ClearPendingIRQ(SAI1_IRQn);
    SAI_Deinit(SAI1);
    CLOCK_DeinitAudioPll();
    block_frames_ = 0;
    pcm.reset();
}

void Board::suppress(bool enable)
{
    InterruptGuard guard;
    suppression_.store(enable ? 1 : accepting() && suppression_.load() > 1 ? 5 : 0,
                       std::memory_order_release);
}

void Board::silence()
{
    accepting_.store(false, std::memory_order_release);
    primed_.store(false, std::memory_order_release);
}

bool Board::locked() const { return (GPIO1->PSR & lock_pin) != 0 && (GPIO1->ISR & lock_pin) == 0; }
std::uint32_t Board::lock_sequence() const { return lock_sequence_.load(std::memory_order_relaxed); }
bool Board::data_ready() const { return primed_.load(std::memory_order_acquire); }

void Board::amp_off()
{
    GPIO1->DR_CLEAR = amp_pin;
}

AmpEnable Board::amp_on(std::uint32_t interlock, std::uint32_t qualified_lock)
{
    InterruptGuard guard;
    if (!amp_enabled_ || interlock != this->interlock() || !vbus_valid() || !jack_confirmed() ||
        converter_starting()) {
        return AmpEnable::request_changed;
    }
    constexpr auto vbus_flags = USB_OTGSC_AVVIE_MASK | USB_OTGSC_AVVIS_MASK | USB_OTGSC_BSVIS_MASK;
    if ((USB->OTGSC & vbus_flags) != USB_OTGSC_AVVIE_MASK) {
        return AmpEnable::request_changed;
    }
    if (qualified_lock != lock_sequence() || !locked()) {
        return AmpEnable::lock_changed;
    }
    GPIO1->DR_SET = amp_pin;
    __DSB();
    if (!locked()) {
        amp_off();
        return AmpEnable::lock_changed;
    }
    return AmpEnable::enabled;
}

void Board::revoke_amp_permission()
{
    safety_generation_.fetch_add(1, std::memory_order_relaxed);
}

void Board::storage_timeout()
{
    board_instance->unsafe_stop();
}

void Board::unsafe_stop()
{
    amp_off();
    revoke_amp_permission();
    silence();
    stop_sequence_.fetch_add(1, std::memory_order_relaxed);
}

std::uint32_t Board::interlock() const { return safety_generation_.load(std::memory_order_relaxed); }
std::uint32_t Board::stop_sequence() const { return stop_sequence_.load(std::memory_order_relaxed); }

void Board::audio_dma_complete()
{
    const auto start = DWT->CYCCNT;
    EDMA_ClearChannelStatusFlags(DMA0, audio_channel, kEDMA_InterruptFlag);
    if (block_frames_ == 0) {
        return;
    }

    const bool active = accepting_.load(std::memory_order_acquire);
    if (active) {
        timing_.advance(USB->FRINDEX);
    }
    // The hardware has loaded the linked TCD. Refill the block it just left.
    const unsigned finished =
        static_cast<std::uint32_t>(DMA0->TCD[audio_channel].DLAST_SGA) ==
            reinterpret_cast<std::uintptr_t>(&audio_tcds[1]) ? 1 : 0;
    auto block = std::span{pcm_blocks[finished]}.first(block_frames_);
    if (!refill(block)) {
        std::ranges::fill(block, StereoFrame{});
    } else if (const auto stage = suppression_.load(std::memory_order_acquire)) {
        // Fade one block, queue zeros, then wait for the ping-pong handoff
        // before allowing a write. Never touch the DAC mute or PCM intake.
        if (stage == 1 || stage == 5) {
            for (unsigned i = 0; i < block.size(); ++i) {
                const auto numerator = stage == 1 ? block.size()-1-i : i+1;
                const float gain = float(numerator)/block.size();
                if (gain < 1) {
                    block[i].left = std::int32_t(block[i].left * gain);
                    block[i].right = std::int32_t(block[i].right * gain);
                }
            }
        } else {
            std::ranges::fill(block, StereoFrame{});
        }
        suppression_.store(stage == 5 ? 0 : std::min(stage+1,4u), std::memory_order_release);
    }
    __DSB();
    if (active) {
        timing_.max_refill_cycles = std::max(timing_.max_refill_cycles, DWT->CYCCNT - start);
    }
}

bool Board::refill(std::span<StereoFrame> block)
{
    if (!accepting_.load(std::memory_order_acquire) || (!data_ready() && pcm.size() < prefill_frames_)) {
        return false;
    }
    const bool measuring = analysis::capture.enabled();
    auto work = measuring ? std::span{processing_block}.first(block.size()) : block;
    const auto copied = pcm.read(work);
    auto samples = work.first(copied);
    if (measuring) {
        analysis::capture.push(samples, 0);
        const auto l = eq::processor.clips(0), r = eq::processor.clips(1);
        eq::processor.process(samples);
        analysis::capture.push(samples, 1, (l != eq::processor.clips(0)) | ((r != eq::processor.clips(1)) << 1));
        // Include the zero-padded underrun tail. Fixed stereo copies avoid
        // the byte transfers used by nano libc for variable-size memcpy.
        for (unsigned i = 0; i < block.size(); ++i)
            block[i] = work[i];
    } else {
        eq::processor.process(samples);
    }

    // USB or a safety interrupt may have stopped this stream mid-copy.
    // Serialize just the ready/fault decision with silence().
    InterruptGuard guard;
    if (!accepting_.load(std::memory_order_acquire)) {
        return false;
    }
    timing_.consume(block_frames_, copied);
    if (copied == block_frames_) {
        missed_blocks_ = 0;
        primed_.store(true, std::memory_order_release);
        return true;
    }
    counters.underrun_blocks = counters.underrun_blocks + 1;
    if (++missed_blocks_ >= 2) {
        audio_error("PCM underrun");
        return false;
    }
    return true;
}

void Board::audio_error(const char* cause)
{
    unsafe_stop();
    InterruptGuard guard;
    fault_cause_ = cause;
    counters.stream_faults = counters.stream_faults + 1;
}

void Board::jack_edge()
{
    jack_.edge(milliseconds());
    if (amp_enabled_ && (!jack_inserted() || (GPIO1->DR & amp_pin))) {
        unsafe_stop();
    }
}

void Board::lock_edge()
{
    const auto sequence = lock_sequence_.fetch_add(1, std::memory_order_relaxed) + 1;
    // Any edge while the amp is requested invalidates the lock qualification.
    if (GPIO1->DR & amp_pin) {
        audio_error("DAC lock edge");
    }
    if (block_frames_ && !(GPIO1->PSR & lock_pin)) {
        last_fall_ = LockEdge{sequence, milliseconds(), SAI1->TCSR, CCM_ANALOG->PLL_AUDIO, DMA0->ERR, vbus_valid()};
    }
}

void Board::capture_lock_loss(std::uint32_t qualified_lock)
{
    std::optional<LockEdge> edge;
    {
        InterruptGuard guard;
        // Discard edges from initial lock acquisition or a previous qualification.
        const auto current = lock_sequence();
        if (last_fall_ && current - last_fall_->sequence < current - qualified_lock) {
            edge = last_fall_;
        }
    }
    // Read the DAC before shutdown changes its clock and mute state.
    std::uint8_t status{};
    const bool ok = read_dac(0x40, status);
    const auto elapsed = edge ? milliseconds() - edge->ms : 0;
    const bool pin = (GPIO1->PSR & lock_pin) != 0;
    logging::write(logging::Level::error, "lock", "GPIO2=%u status=%s0x%02X edge=%u elapsed=%lu ms",
                   unsigned(pin), ok ? "" : "read-error ", unsigned(status), unsigned(edge.has_value()),
                   static_cast<unsigned long>(elapsed));
    if (edge) {
        logging::write(logging::Level::error, "lock", "PLL=%u SAI=%u FIFOerr=%u syncErr=%u DMAerr=%u VBUS=%u",
                       unsigned(bool(edge->pll & CCM_ANALOG_PLL_AUDIO_LOCK_MASK)),
                       unsigned(bool(edge->sai & I2S_TCSR_TE_MASK)),
                       unsigned(bool(edge->sai & I2S_TCSR_FEF_MASK)),
                       unsigned(bool(edge->sai & I2S_TCSR_SEF_MASK)),
                       unsigned(bool(edge->dma & (1u << audio_channel))), unsigned(edge->vbus));
    }
}

void Board::receive(std::uint32_t session, std::span<const std::byte> packet, std::uint32_t rearm_cycles)
{
    if (accepting_.load(std::memory_order_acquire) && active_session_.load(std::memory_order_relaxed) == session) {
        if (pcm.write(packet)) {
            timing_.enqueue(packet.size() / sizeof(StereoFrame), rearm_cycles);
        } else {
            counters.overruns = counters.overruns + 1;
        }
    }
}

AudioTiming Board::audio_timing() const
{
    InterruptGuard guard;
    auto snapshot = timing_;
    if (accepting_.load(std::memory_order_acquire)) {
        snapshot.advance(USB->FRINDEX);
    }
    return snapshot;
}

bool Board::audio_dma_near_reload()
{
    if (!(DMA0->ERQ & (1u << audio_channel))) {
        return false;
    }
    // Each linked SAI descriptor spans at least 1 ms. Its first half leaves
    // at least 500 us for setup and a 350 us VU transfer before the next fetch.
    const auto& tcd = DMA0->TCD[audio_channel];
    return 2u * tcd.CITER_ELINKNO < tcd.BITER_ELINKNO;
}

std::optional<unsigned> Board::dma_position(std::uint32_t session) const
{
    if (!accepting_.load(std::memory_order_acquire) || active_session_.load(std::memory_order_relaxed) != session) {
        return std::nullopt;
    }
    const auto address = DMA0->TCD[audio_channel].SADDR;
    const auto base = reinterpret_cast<std::uintptr_t>(pcm_blocks);
    const auto offset = address - base;
    const auto block = offset / sizeof(pcm_blocks[0]);
    if (address < base || block >= 2) {
        return std::nullopt;
    }
    const auto frame = (offset % sizeof(pcm_blocks[0])) / sizeof(StereoFrame);
    return (block * block_frames_ + frame) % (2 * block_frames_);
}

unsigned Board::queued_frames() const { return pcm.size(); }

AudioPowerState Board::audio_power_state()
{
    const auto outputs = GPIO1->DR;
    const auto pin_high = [outputs](Output signal) {
        return (outputs & (1u << output_pins[static_cast<unsigned>(signal)])) != 0;
    };
    return {pin_high(Output::avdd), pin_high(Output::dvdd), pin_high(Output::analog),
            pin_high(Output::mclk), pin_high(Output::reset), (outputs & amp_pin) != 0};
}

bool Board::read_diagnostic_dac(std::uint8_t address, std::uint8_t& value)
{
    if (read_dac(address, value)) {
        return true;
    }
    audio_error("DAC diagnostic read");
    return false;
}

extern "C" void SysTick_Handler()
{
    if (ticks.fetch_add(1, std::memory_order_relaxed) == UINT32_MAX) {
        tick_wraps.fetch_add(1, std::memory_order_relaxed);
    }
}

extern "C" void DMA15_IRQHandler()
{
    board_instance->audio_dma_complete();
}

extern "C" void DMA_ERROR_IRQHandler()
{
    if (DMA0->ERR & (1u << audio_channel)) {
        board_instance->audio_error("SAI DMA error");
        SAI_TxEnableDMA(SAI1, kSAI_FIFORequestDMAEnable, false);
        SAI_TxDisableInterrupts(SAI1, kSAI_FIFOErrorInterruptEnable);
        SAI_TxClearStatusFlags(SAI1, kSAI_FIFOErrorFlag);
        stop_audio_dma();
        NVIC_ClearPendingIRQ(SAI1_IRQn);
    }
    LedStrip::handle_dma_error();
}

extern "C" void SAI1_IRQHandler()
{
    if (SAI1->TCSR & I2S_TCSR_FEF_MASK) {
        SAI_TxDisableInterrupts(SAI1, kSAI_FIFOErrorInterruptEnable);
        SAI_TxClearStatusFlags(SAI1, kSAI_FIFOErrorFlag);
        board_instance->audio_error("SAI FIFO error");
    }
}

extern "C" void GPIO1_Combined_0_15_IRQHandler()
{
    GPIO1->ISR = lock_pin;
    board_instance->lock_edge();
}

extern "C" void GPIO1_Combined_16_31_IRQHandler()
{
    GPIO1->ISR = jack_pin;
    board_instance->jack_edge();
}

extern "C" [[noreturn]] void HardFault_Handler()
{
    GPIO1->DR_CLEAR = amp_pin;
    __disable_irq();
    for (;;) {
        __WFI();
    }
}

} // namespace mizunagi
