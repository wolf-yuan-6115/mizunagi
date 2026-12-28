/* Included inside SECTIONS only for MIZUNAGI_ITCM builds. */
.itcm : ALIGN(8)
{
    __ram_function_start__ = .;
    /* Keep the first callable address away from zero. */
    QUAD(0)

    /* Controller dispatch, transfer descriptors and the USB callbacks.
       The EHCI function table is read on every transfer. */
    *usb_device_dci.c.obj(.text.* .rodata.s_UsbDeviceEhciInterface)
    *usb_device_ehci.c.obj(.text.*)
    *usb_audio.cpp.obj(.text.USB_OTG1_IRQHandler .text.*UsbAudio*irq*
                       .text.*callbackE* .text.*UsbAudio*eventE*
                       .text.*apply_vbus* .text.*arm_out* .text.*out_done*
                       .text.*feedback* .text.*send_volume_notification* .text.*status_done*
                       .text.*Volume*muted*)
    *usb_cdc.cpp.obj(.text.*CdcAcm*service* .text.*CdcAcm*send* .text.*CdcAcm*open*
                     .text.*CdcAcm*done*)
    *(.text.OSA_EnterCritical .text.OSA_ExitCritical)
    *(.text.*uac*encode* .text.*ByteQueue* .text.*atomic*load*)

    /* PCM, feedback and the board-side refill and safety interrupt paths. */
    *filter.cpp.obj(.text.*)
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
