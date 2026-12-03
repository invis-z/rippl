SECTIONS
{
    .assets 0 :
    {
        KEEP(*(.rodata.RIPPL_LOGO_SPLASH_COVERAGE*))
    }

    /DISCARD/ :
    {
        *(*)
    }
}
