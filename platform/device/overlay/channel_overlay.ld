RAM_END = 0x030A0000;

SECTIONS
{
    .overlay ((RAM_END - SIZEOF(.overlay)) & ~511) :
    {
        LONG(0) LONG(0) LONG(0) LONG(0)
        KEEP(*(.rodata.*_ENTRY))
        *(.text .text.*)
        *(.rodata .rodata.*)
        *(.data .data.*)
        . = ALIGN(4);
    }

    .channel_data board_channel_data (NOLOAD) :
    {
        *(.bss .bss.* COMMON)
    }

    .comment 0 : { *(.comment) }
    .ARM.attributes 0 : { *(.ARM.attributes) }

    /DISCARD/ :
    {
        *(.ARM.exidx*)
        *(.ARM.extab*)
    }
}

ASSERT(RAM_END - ADDR(.overlay) - SIZEOF(.overlay) < 512, "the overlay must end where the RAM does")
ASSERT(SIZEOF(.channel_data) <= CHANNEL_DATA_BYTES, "the channel's data must fit its place")
