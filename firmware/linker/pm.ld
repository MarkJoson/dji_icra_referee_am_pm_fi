/* PM: STM32F405RG-class, app at 0x08020000; 128 KiB window to 0x08040000.
 * EasyFlash occupies 0x08040000-0x080A0000. RAM budget 128 KiB; initial SP
 * from the reference is 0x200168E8, kept below the 128 KiB limit. */
ENTRY(Reset_Handler)

MEMORY
{
    FLASH (rx)  : ORIGIN = 0x08020000, LENGTH = 0x20000
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 0x20000
}

_estack = 0x200168E8;
_sstack = ORIGIN(RAM) + 0x10000;

SECTIONS
{
    .isr_vector : { KEEP(*(.isr_vector)) } > FLASH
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
    /* libnosys _sbrk() references this symbol; the firmware does not use a
     * heap, so the heap starts at the end of .bss (and stack overflow checks
     * remain the guard). */
    PROVIDE(end = _ebss);
    PROVIDE(_end = _ebss);
    /DISCARD/ : { *(.comment) *(.note*) }
}
