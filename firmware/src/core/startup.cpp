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

#include "reset.hpp"
#include "board/board.hpp"

#include "fsl_clock.h"
#include "fsl_iomuxc.h"

#include <cstdint>

extern "C" {
void __libc_init_array();
extern std::uint32_t __dma_start__[], __dma_end__[];
extern volatile std::uint32_t __StackLimit[], __StackTop[];
#ifdef MIZUNAGI_ITCM
extern const std::uint32_t __isr_vector[];
extern volatile std::uint32_t __itcm_vectors[];
void HardFault_Handler();
#endif
void _init() {}
void _fini() {}
}

void firmware_main();

namespace {

constexpr std::uint32_t rgb_pin = 1u << 15;
constexpr std::uint32_t controlled = (1u << 20) | (1u << 19) | rgb_pin | (1u << 14) |
    (1u << 11) | (1u << 7) | (1u << 6) | (1u << 5) | (1u << 4) | (1u << 3);
constexpr std::uint32_t inputs = (1u << 21) | (1u << 18) | (1u << 17) | (1u << 16) |
    (1u << 8) | 1u;

} // namespace

[[noreturn]] void mizunagi::reset(ResetTarget target)
{
    if (target == ResetTarget::rom_downloader) {
        // RT1010 Reference Manual, section 9.10.2. The ROM records the request and resets.
        struct BootloaderApi {
            std::uint32_t version;
            const char* copyright;
            void (*run_bootloader)(void*);
        };
        constexpr std::uintptr_t rom_api_root = 0x0020001c;
        const auto* api = *reinterpret_cast<const BootloaderApi* const*>(rom_api_root);
        std::uint32_t serial_downloader = 0xeb100000;
        __disable_irq();
        api->run_bootloader(&serial_downloader);
    }
    NVIC_SystemReset();
}

// Called by NXP SystemInit before the C/C++ runtime has initialized RAM.
extern "C" void SystemInitHook()
{
    CLOCK_EnableClock(kCLOCK_Gpio1);
    CLOCK_EnableClock(kCLOCK_Iomuxc);
    CLOCK_EnableClock(kCLOCK_IomuxcGpr);
    IOMUXC_GPR->GPR26 = IOMUXC_GPR->GPR26 & ~(controlled | inputs);

    GPIO1->DR_CLEAR = controlled & ~rgb_pin;
    GPIO1->DR_SET = rgb_pin;
    GPIO1->GDIR = GPIO1->GDIR & ~(controlled | inputs);

#define GPIO_PAD(pad) \
    IOMUXC_SetPinMux(pad, 0); \
    IOMUXC_SetPinConfig(pad, IOMUXC_SW_PAD_CTL_PAD_DSE(3))
    GPIO_PAD(IOMUXC_GPIO_AD_07_GPIOMUX_IO21);
    GPIO_PAD(IOMUXC_GPIO_AD_06_GPIOMUX_IO20);
    GPIO_PAD(IOMUXC_GPIO_AD_05_GPIOMUX_IO19);
    GPIO_PAD(IOMUXC_GPIO_AD_04_GPIOMUX_IO18);
    GPIO_PAD(IOMUXC_GPIO_AD_03_GPIOMUX_IO17);
    GPIO_PAD(IOMUXC_GPIO_AD_02_GPIOMUX_IO16);
    GPIO_PAD(IOMUXC_GPIO_AD_01_GPIOMUX_IO15);
    GPIO_PAD(IOMUXC_GPIO_AD_00_GPIOMUX_IO14);
    GPIO_PAD(IOMUXC_GPIO_11_GPIOMUX_IO11);
    GPIO_PAD(IOMUXC_GPIO_08_GPIOMUX_IO08);
    GPIO_PAD(IOMUXC_GPIO_07_GPIOMUX_IO07);
    GPIO_PAD(IOMUXC_GPIO_06_GPIOMUX_IO06);
    GPIO_PAD(IOMUXC_GPIO_05_GPIOMUX_IO05);
    GPIO_PAD(IOMUXC_GPIO_04_GPIOMUX_IO04);
    GPIO_PAD(IOMUXC_GPIO_03_GPIOMUX_IO03);
    GPIO_PAD(IOMUXC_GPIO_00_GPIOMUX_IO00);
#undef GPIO_PAD

    GPIO1->GDIR = GPIO1->GDIR | controlled;
#ifdef MIZUNAGI_ITCM
    // The SDK copies the ITCM payload immediately after SystemInit returns.
    SCB->ITCMCR = SCB->ITCMCR | SCB_ITCMCR_EN_Msk;
    __DSB();
    __ISB();
#endif
}

// Estimate the minimum untouched stack space since application startup.
// Keep the current frame and all live words above MSP intact.
constexpr std::uint32_t stack_marker = 0x57246d5a;
unsigned mizunagi::Board::stack_margin()
{
    auto* p = __StackLimit;
    while (p < __StackTop && *p == stack_marker) ++p;
    return (p - __StackLimit) * sizeof(*p);
}

extern "C" [[noreturn]] void Mizunagi_Start()
{
#ifdef MIZUNAGI_ITCM
    // Keep VTOR in flash until the handlers and every vector are in place.
    for (unsigned i = 0; i < 256; ++i) {
        const auto entry = __isr_vector[i];
        // Unused SDK vectors point into XIP. Fail safe even during a flash write.
        __itcm_vectors[i] = i > 1 && entry >= 0x60000000 ?
            reinterpret_cast<std::uintptr_t>(HardFault_Handler) : entry;
    }
    __DSB();
    SCB->VTOR = reinterpret_cast<std::uintptr_t>(__itcm_vectors);
    __DSB();
    __ISB();
#endif
    SCB_DisableDCache();
    ARM_MPU_Disable();
    ARM_MPU_SetRegion(ARM_MPU_RBAR(0, 0x20200000),
                      ARM_MPU_RASR(1, ARM_MPU_AP_FULL, 1, 1, 0, 0, 0, ARM_MPU_REGION_SIZE_64KB));
    ARM_MPU_Enable(MPU_CTRL_PRIVDEFENA_Msk);
    SCB_EnableDCache();

    for (auto* word = __dma_start__; word != __dma_end__; ++word) {
        *word = 0;
    }
    const auto sp = __get_MSP();
    for (auto* p = __StackLimit; reinterpret_cast<std::uintptr_t>(p) < sp; ++p)
        *p = stack_marker;
    __libc_init_array();
    firmware_main();
    for (;;) {
        __WFI();
    }
}
