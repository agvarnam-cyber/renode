/* hello.ld - Cortex-M4 memory layout, matching hello.repl */

ENTRY(Reset_Handler)

MEMORY
{
    FLASH (rx)  : ORIGIN = 0x00000000, LENGTH = 512K
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 128K
}

SECTIONS
{
    .text :
    {
        /* vector table must sit at the lowest flash address,
         * because Renode locates the Cortex-M vector table at the
         * lowest loaded section of the last loaded ELF */
        KEEP(*(.isr_vector))
        *(.text*)
        *(.rodata*)
        . = ALIGN(4);
    } > FLASH

    .bss (NOLOAD) :
    {
        _sbss = .;
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        _ebss = .;
    } > RAM

    /* initial MSP - Renode loads it from vectors[0], like real Cortex-M HW */
    _estack = ORIGIN(RAM) + LENGTH(RAM);
}

/* No .data section in this example on purpose: Renode loads ELF segments
 * directly into RAM, so even initialized data would work - but on real
 * hardware .data must be copied from flash by the startup code, which is
 * deliberately out of scope for the first example. */
