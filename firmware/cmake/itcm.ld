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

/* Included inside SECTIONS only for MIZUNAGI_ITCM builds. */
/* No unwinding across ITCM. The flash unwind table cannot encode that distance. */
/DISCARD/ : { *mem*.o(.ARM.exidx*) *_udivmoddi4.o(.ARM.exidx*) }
.itcm : ALIGN(8)
{
    __ram_function_start__ = .;
    /* Keep the first callable address away from zero. */
    QUAD(0)

    /* Controller dispatch, transfer descriptors and the USB callbacks.
       The EHCI function table is read on every transfer. */
    *usb_device_dci.c.obj(.text.* .rodata*)
    *usb_device_ehci.c.obj(.text.* .rodata*)
    *usb_device_ch9.c.obj(.text.* .rodata*)
    *usb_audio.cpp.obj(.text.* .rodata*)
    *usb_cdc.cpp.obj(.text.* .rodata*)
    *usb_hid.cpp.obj(.text.* .rodata*)
    *protocol.cpp.obj(.text.* .rodata*)
    *descriptors.cpp.obj(.text.* .rodata*)
    *uart.cpp.obj(.text.LPUART1_IRQHandler .text.*UartRx*)
    *led.cpp.obj(.text.*handle_dma_error* .text.*stop*)
    *board.cpp.obj(.text.*storage_timeout* .text.HardFault_Handler .text.*stop_audio_dma* .rodata.*str*)
    *nor.cpp.obj(.text.* .rodata*)
    *(.text.LPUART_GetStatusFlags .text.*usb_attenuation*)
    *(.text.EDMA_DisableChannelInterrupts .text.LPUART_ClearStatusFlags .text.LPUART_DisableInterrupts)
    *(.text.*hid*readE* .text.*hid*writeE* .text.*Volume*set_usb_volume*)
    *(.text.USB_EhciPhyGetBase .rodata.*UsbPhy*)
    *memcpy*.o(.text*) *memmove*.o(.text*) *memchr*.o(.text*) *memcmp*.o(.text*) *memset*.o(.text*)
    *_aeabi_uldivmod.o(.text*) *_udivmoddi4.o(.text*) *_dvmd_tls.o(.text*)
    *(.rodata.*rates* .rodata.*subslot_bytes* .text.*find_rate*)
    *(.text.OSA_EnterCritical .text.OSA_ExitCritical)
    *(.text.*uac*encode* .text.*ByteQueue* .text.*atomic*load*)

    /* PCM, feedback and the board-side refill and safety interrupt paths. */
    *filter.cpp.obj(.text.*)
    *capture.cpp.obj(.text.* .rodata*)
    /* Keep the hot decimation and FFT loops clear of XIP cache misses. */
    *analysis.cpp.obj(.text.*Analyzer*ingest*)
    *arm_common_tables.c.obj(.rodata.twiddleCoef_256)
    *arm_cfft_f32.c.obj(.text.*)
    *arm_cfft_radix8_f32.c.obj(.text.*)
    *arm_bitreversal2.c.obj(.text.arm_bitreversal_32)
    *audio.cpp.obj(.text.*PcmRing* .text.*Feedback* .text.*StereoPeak*)
    *board.cpp.obj(.text.*IRQHandler .text.SysTick_Handler .text.*InterruptGuard*
                   .text.*audio_dma_complete* .text.*refill* .text.*receive*
                   .text.*dma_position* .text.*queued_frames* .text.*data_ready*
                   .text.*milliseconds* .text.*vbus_valid* .text.*converter_starting*
                   .text.*jack_edge* .text.*jack_inserted* .text.*lock_edge*
                   .text.*audio_error* .text.*unsafe_stop* .text.*amp_off*
                   .text.*revoke_amp_permission* .text.*silence*)
    *(.text.EDMA_ClearChannelStatusFlags .text.*JackDetect*edge*)
    . = ALIGN(8);
    __ram_function_end__ = .;
} > itcm AT> flash

/* Preserve the flash vectors for ROM boot and early exceptions. */
.itcm_vectors (NOLOAD) : AT(ADDR(.itcm_vectors)) ALIGN(1024)
{
    __itcm_vectors = .;
    . += SIZEOF(.interrupts);
} > itcm

ASSERT(LOADADDR(.itcm) == LOADADDR(.data) + SIZEOF(.data), "SDK RAM copy requires contiguous flash payloads")
ASSERT(__ram_function_end__ - __ram_function_start__ == SIZEOF(.itcm), "Incomplete ITCM copy")
ASSERT(SIZEOF(.interrupts) == 1024, "Unexpected RT1011 vector table size")
ASSERT(Reset_Handler >= ADDR(.text) && Reset_Handler < ADDR(.text) + SIZEOF(.text), "Reset must execute from flash")
ASSERT(USB_OTG1_IRQHandler < __ram_function_end__ && DMA15_IRQHandler < __ram_function_end__,
       "USB and DMA IRQs must run from ITCM")
ASSERT(USB_DeviceEhciIsrFunction < __ram_function_end__ && USB_DeviceRecvRequest < __ram_function_end__,
       "USB transfer handling must run from ITCM")
ASSERT(HardFault_Handler < __ram_function_end__ && SysTick_Handler < __ram_function_end__
       && DMA_ERROR_IRQHandler < __ram_function_end__ && LPUART1_IRQHandler < __ram_function_end__
       && GPIO1_Combined_0_15_IRQHandler < __ram_function_end__ && GPIO1_Combined_16_31_IRQHandler < __ram_function_end__
       && SAI1_IRQHandler < __ram_function_end__, "Flash-busy interrupt outside ITCM")
