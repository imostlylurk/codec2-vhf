/* smartl board (csky-qemu overlay): ram0 at 0x0, 16 MB. */
MEMORY
{
    RAM (rwx) : ORIGIN = 0x00000000, LENGTH = 16M
}

PROVIDE(__stack_top = 0x00F00000);

SECTIONS
{
    .text : {
        KEEP(*(.text.vectors))
        *(.text*)
        *(.rodata*)
        *(.srodata*)
    } > RAM

    .data : { *(.data*) *(.sdata*) } > RAM
    .bss  : { *(.bss*) *(.sbss*) *(COMMON) } > RAM
    /DISCARD/ : { *(.comment) *(.eh_frame*) *(.note*) }
}
