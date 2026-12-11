/* FI: STM32F042C6-class, app at 0x08004000; 16 KiB window to 0x08008000.
 * RAM 6 KiB; initial SP at 0x20001800. Descriptor page 0x08003800 and config
 * block 0x08003C00 live below the app and are not linked here. */
ENTRY(Reset_Handler)

MEMORY
{
    FLASH (rx)  : ORIGIN = 0x08004000, LENGTH = 0x4000
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 0x1800
}

_estack = 0x20001800;
_sstack = ORIGIN(RAM) + 0x0800;

SECTIONS
{
    .isr_vector : { KEEP(*(.isr_vector)) } > FLASH
    /* The vendor FI startup copies 0x30 vectors to SRAM and maps SRAM at 0. */
    .vectors (NOLOAD) : {
        . = ALIGN(8);
        . = . + 0xC0;
    } > RAM
    .text : {
        *(.text*)
        *(.rodata*)
        KEEP(*(.init))
        KEEP(*(.fini))
    } > FLASH
    .ARM.exidx : { *(.ARM.exidx*) } > FLASH
    .data : {
        _sidata = LOADADDR(.data);
        _sdata = .;
        *(.data*)
        _edata = .;
    } > RAM AT > FLASH
    .bss : {
        _sbss = .;
        *(.bss*)
        *(COMMON)
        _ebss = .;
    } > RAM
    /DISCARD/ : { *(.comment) *(.note*) }
}
