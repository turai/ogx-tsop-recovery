/* tsop_flasher.cpp, at the RAM address rescue_loader.S copies it to. */
ENTRY(_start)
SECTIONS
{
    . = 0x01800000;
    .all : { *(.entry) *(.text*) *(.rodata*) *(.data*) }
    .bss : { *(.bss*) }
    /DISCARD/ : { *(.comment) *(.eh_frame*) *(.note*) }
}
