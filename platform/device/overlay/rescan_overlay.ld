ENTRY(rescan_overlay_entry)

MEMORY
{
    OVERLAY_RAM (rx) : ORIGIN = 0x03080000, LENGTH = 0x14000
}

SECTIONS
{
    .overlay :
    {
        LONG(0) LONG(0) LONG(0) LONG(0)
        KEEP(*(.rodata.LIBRARY_SCAN_ENTRY))
        *(.text .text.*)
        *(.rodata .rodata.*)
        . = ALIGN(4);
    } > OVERLAY_RAM

    .data : { *(.data .data.*) } > OVERLAY_RAM
    .bss (NOLOAD) : { *(.bss .bss.* COMMON) } > OVERLAY_RAM

    .comment 0 : { *(.comment) }
    .ARM.attributes 0 : { *(.ARM.attributes) }

    /DISCARD/ :
    {
        *(.ARM.exidx*)
        *(.ARM.extab*)
    }
}

ASSERT(ADDR(.overlay) == 0x03080000, "the overlay must start at 0x03080000")
ASSERT(LIBRARY_SCAN_ENTRY == 0x03080010, "the entry table must follow the 16-byte header")
ASSERT(SIZEOF(.data) == 0 && SIZEOF(.bss) == 0, "the overlay may only hold code and constants")
