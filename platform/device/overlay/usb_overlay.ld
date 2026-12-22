ENTRY(USB_OVERLAY_ENTRY)

MEMORY
{
    OVERLAY_RAM (rwx) : ORIGIN = 0x03081000, LENGTH = 0x14000
}

SECTIONS
{
    .overlay :
    {
        LONG(0) LONG(0) LONG(0) LONG(0)
        KEEP(*(.rodata.USB_OVERLAY_ENTRY))
        *(.text .text.*)
        *(.rodata .rodata.*)
        *(.data .data.*)
        . = ALIGN(4);
    } > OVERLAY_RAM

    .bss (NOLOAD) :
    {
        *(.bss .bss.* COMMON)
        . = ALIGN(4);
    } > OVERLAY_RAM

    .comment 0 : { *(.comment) }
    .ARM.attributes 0 : { *(.ARM.attributes) }

    /DISCARD/ :
    {
        *(.ARM.exidx*)
        *(.ARM.extab*)
    }
}

ASSERT(ADDR(.overlay) == 0x03081000, "the overlay must start at 0x03081000")
ASSERT(USB_OVERLAY_ENTRY == 0x03081010, "the entry table must follow the 16-byte header")
ASSERT(ADDR(.bss) >= ADDR(.overlay) + SIZEOF(.overlay), "the overlay's .bss must follow its code")
