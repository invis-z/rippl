ENTRY(device_reset)

MEMORY
{
    DATA_RAM (rw) : ORIGIN = 0x03004000, LENGTH = 0x4C000
    UPPER_RAM (rwx) : ORIGIN = 0x03050000, LENGTH = 0x50000
}

SECTIONS
{
    .code :
    {
        KEEP(*(.code_vectors))
        *(.text .text.*)
        . = ALIGN(4);
        device_code_end = .;
    } > UPPER_RAM

    device_pool_start = ALIGN(device_code_end, 512);
    device_pool_end = ORIGIN(UPPER_RAM) + LENGTH(UPPER_RAM);

    .data :
    {
        *(.data .data.*)
        . = ALIGN(4);
    } > DATA_RAM

    .bss (NOLOAD) :
    {
        device_bss_start = .;
        *(.bss .bss.*)
        . = ALIGN(4);
        device_bss_end = .;
    } > DATA_RAM

    .noinit (NOLOAD) :
    {
        *(.noinit .noinit.*)
        . = ALIGN(4);
    } > DATA_RAM

    .buffer_ram (NOLOAD) :
    {
        *(.buffer_ram .buffer_ram.*)
        . = ALIGN(4);
    } > DATA_RAM

    .language_ram (NOLOAD) :
    {
        *(.language_ram .language_ram.*)
        . = ALIGN(4);
    } > DATA_RAM

    .constants :
    {
        device_constants_start = .;
        *(.rodata .rodata.*)
        . = ALIGN(4);
        device_constants_end = .;
    } > DATA_RAM

    .comment 0 : { *(.comment) }
    .ARM.attributes 0 : { *(.ARM.attributes) }

    /DISCARD/ :
    {
        *(.ARM.exidx*)
        *(.ARM.extab*)
    }
}

ASSERT(ADDR(.code) == 0x03050000, "the code vector table must be at 0x03050000")
ASSERT(ADDR(.data) == 0x03004000, ".data must start at 0x03004000")
ASSERT(SIZEOF(.data) == 0, "nothing may be in .data: make initialised globals const")
ASSERT(device_code_end <= 0x03098000, "rippl-boot runs from 0x03098000 while it loads the code")
