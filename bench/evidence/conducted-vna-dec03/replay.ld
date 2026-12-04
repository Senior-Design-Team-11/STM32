ENTRY(replay_start)
MEMORY { CODE (rwx) : ORIGIN = 0x20010000, LENGTH = 32K }
SECTIONS {
 .text : { *(.text*) *(.rodata*) } >CODE
 .data : { *(.data*) } >CODE
 .bss (NOLOAD) : { *(.bss*) *(COMMON) } >CODE
 .report 0x20017C00 (NOLOAD) : { KEEP(*(.report)) } >CODE
}
