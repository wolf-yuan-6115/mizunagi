/* RT1010 XIP and default 32 KiB ITCM / 32 KiB DTCM / 64 KiB OCRAM FlexRAM partition. */
ENTRY(Reset_Handler)

MEMORY
{
    flash (rx)   : ORIGIN = 0x60000000, LENGTH = 2M
    dtcm (rw)    : ORIGIN = 0x20000000, LENGTH = 32K
    ocram (rw)   : ORIGIN = 0x20200000, LENGTH = 64K
    itcm (rx)    : ORIGIN = 0x00000000, LENGTH = 32K
}

SECTIONS
{
    .flash_start ORIGIN(flash) : { BYTE(0xff) } > flash
    .flash_config 0x60000400 : { KEEP(*(.boot_hdr.conf)) } > flash
    .ivt 0x60001000 :
    {
        KEEP(*(.boot_hdr.ivt))
        KEEP(*(.boot_hdr.boot_data))
    } > flash
    .interrupts 0x60002000 :
    {
        __VECTOR_TABLE = .;
        __Vectors = .;
        KEEP(*(.isr_vector))
    } > flash
    .text :
    {
        *(.text .text.* .rodata .rodata.* .glue_7 .glue_7t)
        KEEP(*(.init .fini))
    } > flash
    .ARM.extab : { *(.ARM.extab* .gnu.linkonce.armextab.*) } > flash
    .ARM.exidx :
    {
        __exidx_start = .;
        *(.ARM.exidx*)
        __exidx_end = .;
    } > flash
    .preinit_array :
    {
        PROVIDE_HIDDEN(__preinit_array_start = .);
        KEEP(*(.preinit_array*))
        PROVIDE_HIDDEN(__preinit_array_end = .);
    } > flash
    .init_array :
    {
        PROVIDE_HIDDEN(__init_array_start = .);
        KEEP(*(SORT(.init_array.*)))
        KEEP(*(.init_array))
        PROVIDE_HIDDEN(__init_array_end = .);
    } > flash
    .fini_array :
    {
        PROVIDE_HIDDEN(__fini_array_start = .);
        KEEP(*(SORT(.fini_array.*)))
        KEEP(*(.fini_array))
        PROVIDE_HIDDEN(__fini_array_end = .);
    } > flash
    .data : ALIGN(4)
    {
        __data_start__ = .;
        LONG(0) /* Keep an XIP load address even when the application has no initialized data. */
        *(.data .data.*)
        . = ALIGN(4);
        __data_end__ = .;
    } > dtcm AT> flash
    __etext = LOADADDR(.data);
    .dma (NOLOAD) : ALIGN(2048)
    {
        __dma_start__ = .;
        *(NonCacheable .dma .dma.*)
        /* The SDK Chapter 9 handlers DMA GET_STATUS and GET_INTERFACE from this word. */
        . = ALIGN(32);
        *(.bss.s_UsbDeviceStandardRx)
        . = ALIGN(32);
        __dma_end__ = .;
    } > ocram
    .bss (NOLOAD) : ALIGN(8)
    {
        __bss_start__ = .;
        *(.bss .bss.* COMMON)
        . = ALIGN(8);
        __bss_end__ = .;
    } > dtcm

    /* Placing sections in ITCM requires startup support. Keep this marker last in ITCM. */
    .itcm_end (NOLOAD) :
    {
        __memory_itcm_used = ABSOLUTE(. - ORIGIN(itcm));
    } > itcm

    __StackTop = ORIGIN(dtcm) + LENGTH(dtcm);
    __StackLimit = __StackTop - 8K;
    ASSERT(__bss_end__ <= __StackLimit, "DTCM overflows into the 8 KiB stack")
    ASSERT(SIZEOF(.flash_config) == 512, "Missing or invalid FlexSPI configuration block")
    ASSERT(SIZEOF(.ivt) == 48, "Missing or invalid IVT and Boot Data")

    __memory_flash_capacity = LENGTH(flash);
    __memory_itcm_capacity = LENGTH(itcm);
    __memory_dtcm_capacity = LENGTH(dtcm);
    __memory_dtcm_used = ABSOLUTE(__bss_end__ - ORIGIN(dtcm) + (__StackTop - __StackLimit));
    __memory_ocram_capacity = LENGTH(ocram);
    __memory_ocram_used = ABSOLUTE(__dma_end__ - ORIGIN(ocram));
}
