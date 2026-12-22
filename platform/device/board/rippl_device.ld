ENTRY(device_reset)

MEMORY
{
    DATA_RAM (rw) : ORIGIN = 0x03004000, LENGTH = 0x4C000
    CODE_RAM (rx) : ORIGIN = 0x03050000, LENGTH = 0x31000
    OVERLAY_RAM (rw) : ORIGIN = 0x03081000, LENGTH = 0x14000
    GLYPH_RAM (rw) : ORIGIN = 0x03095000, LENGTH = 0xB000
}

SECTIONS
{
    .code :
    {
        KEEP(*(.code_vectors))
        *(.text .text.*)
        . = ALIGN(4);
        device_code_end = .;
    } > CODE_RAM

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

    .overlay_ram (NOLOAD) :
    {
        *(.overlay_ram .overlay_ram.*)
        . = ALIGN(4);
    } > OVERLAY_RAM

    .glyph_ram (NOLOAD) :
    {
        *(.glyph_ram .glyph_ram.*)
        . = ALIGN(4);
    } > GLYPH_RAM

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
