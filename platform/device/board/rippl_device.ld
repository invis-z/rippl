ENTRY(device_reset)

MEMORY
{
    STATE_RAM (rw) : ORIGIN = 0x03004000, LENGTH = 0x12000
    BUFFER_RAM (rw) : ORIGIN = 0x03016000, LENGTH = 0x30000
    LANGUAGE_RAM (rw) : ORIGIN = 0x03046000, LENGTH = 0x4000
    RESIDENT_RAM (rw) : ORIGIN = 0x0304A000, LENGTH = 0x6000
    CODE_RAM (rx) : ORIGIN = 0x03050000, LENGTH = 0x30000
    OVERLAY_RAM (rw) : ORIGIN = 0x03080000, LENGTH = 0x14000
    GLYPH_RAM (rw) : ORIGIN = 0x03094000, LENGTH = 0xB000
}

SECTIONS
{
    .resident :
    {
        device_resident_start = .;
        LONG(0) LONG(0) LONG(0) LONG(0)
        *(.resident .resident.*)
        *(.rodata.cvt1 .rodata.cvt1.* .rodata.cvt2 .rodata.cvt2.* .rodata.uc437 .rodata.uc437.* .rodata.ExCvt .rodata.ExCvt.*)
        . = ALIGN(4);
        device_resident_end = .;
    } > RESIDENT_RAM

    .code :
    {
        KEEP(*(.code_vectors))
        *(.text .text.*)
        *(.rodata .rodata.*)
        . = ALIGN(4);
        device_code_end = .;
    } > CODE_RAM

    .data :
    {
        KEEP(*(.entry_vector))
        *(.data .data.*)
        . = ALIGN(4);
    } > STATE_RAM AT > CODE_RAM

    .bss (NOLOAD) :
    {
        device_bss_start = .;
        *(.bss .bss.*)
        . = ALIGN(4);
        device_bss_end = .;
    } > STATE_RAM

    .noinit (NOLOAD) :
    {
        *(.noinit .noinit.*)
        . = ALIGN(4);
        device_noinit_end = .;
    } > STATE_RAM

    .buffer_ram (NOLOAD) :
    {
        *(.buffer_ram .buffer_ram.*)
        . = ALIGN(4);
    } > BUFFER_RAM

    .language_ram (NOLOAD) :
    {
        *(.language_ram .language_ram.*)
        . = ALIGN(4);
    } > LANGUAGE_RAM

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
ASSERT(ADDR(.data) == 0x03004000, "the entry vector must be at 0x03004000")
ASSERT(SIZEOF(.data) == 8, "only the entry vector may be in .data: make initialised globals const")
ASSERT(device_noinit_end <= 0x03016000, ".data, .bss and .noinit must fit in STATE_RAM")
ASSERT(ADDR(.resident) == 0x0304A000, "the resident tables must start at 0x0304A000")
