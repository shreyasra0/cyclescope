ENTRY(_start)
SECTIONS {
    . = 0x10000;
    .text : { *(.text.start) *(.text*) }
    . = ALIGN(4096);
    .rodata : { *(.rodata*) *(.srodata*) }
    . = ALIGN(4096);
    .data : { *(.data*) *(.sdata*) }
    .bss  : { *(.sbss*) *(.bss*) *(COMMON) }
}
