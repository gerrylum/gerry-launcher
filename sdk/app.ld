/* The program and its constants come first, as one piece. build.py links twice with other addresses to find what must be corrected. */
ENTRY(app_entry)
SECTIONS
{
    .text CODE : { *(.literal .literal.* .text .text.*) . = ALIGN(64); }
    .rodata DATA + SIZEOF(.text) : { *(.rodata .rodata.* .srodata .srodata.*) . = ALIGN(64); }
    .slowbss DATA + SIZEOF(.text) + SIZEOF(.rodata) (NOLOAD) : { *(.slowbss .slowbss.*) . = ALIGN(64); }
    .fast FAST : { *(.fast .fast.*) *(.data .data.* .sdata .sdata.*) . = ALIGN(16); }
    .fastbss FAST + SIZEOF(.fast) (NOLOAD) : { *(.bss .bss.* .sbss .sbss.* COMMON) . = ALIGN(16); }
    /DISCARD/ : { *(.eh_frame .eh_frame.* .init_array .init_array.* .ctors .dtors .init .fini) }
}
