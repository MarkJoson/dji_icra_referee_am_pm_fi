/* AM: STM32F303CB-class, app at 0x08005000; 100 KiB window to 0x0801E000.
 * RAM 32 KiB; initial SP at 0x20007FE0. Parameter pages are reserved and
 * must not be covered by .data/.bss. */
ENTRY(Reset_Handler)

MEMORY
{
    FLASH (rx)  : ORIGIN = 0x08005000, LENGTH = 0x19000
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 0x8000
}

_estack = 0x20007FE0;
_sstack = ORIGIN(RAM) + 0x4000;

SECTIONS
{
    .isr_vector : { KEEP(*(.isr_vector)) } > FLASH
    .text : {
        *(.text*)
        /* Diagnostics are read by the HIL harness, not by the firmware
         * itself; keep the getters in the image despite --gc-sections. */
        KEEP(*(.text.am_board_wire_drops))
        KEEP(*(.text.am_board_wire_drop_bytes))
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
    /* libnosys _sbrk() references these symbols.  The firmware allocates
     * statically; tying the heap to the end of .bss keeps a stray newlib
     * allocation from being placed below the application's static data. */
    PROVIDE(end = _ebss);
    PROVIDE(_end = _ebss);
    /DISCARD/ : { *(.comment) *(.note*) }
}
