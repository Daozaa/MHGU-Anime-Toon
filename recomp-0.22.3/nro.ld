OUTPUT_FORMAT(elf32-littlearm)
OUTPUT_ARCH(arm)

PHDRS {
  text PT_LOAD FLAGS(5);
  rodata PT_LOAD FLAGS(4);
  data PT_LOAD FLAGS(6);
  dynamic PT_DYNAMIC;
}

SECTIONS {
  . = 0;
  .text : { BYTE(0); . = 0xA0; *(.text .text.*) } :text
  .plt : { *(.plt .plt.*) } :text
  . = ALIGN(0x1000);
  .rodata : { *(.rodata .rodata.*) } :rodata
  .hash : { *(.hash) } :rodata
  .dynsym : { *(.dynsym) } :rodata
  .dynstr : { *(.dynstr) } :rodata
  .rel.dyn : { *(.rel.dyn) } :rodata
  .rel.plt : { *(.rel.plt) } :rodata
  .note.gnu.build-id : { *(.note.gnu.build-id) } :rodata
  . = ALIGN(0x1000);
  .data : { *(.data .data.*) } :data
  .got : { *(.got .got.*) } :data
  .dynamic : { *(.dynamic) } :data :dynamic
  . = ALIGN(0x1000);
  .bss (NOLOAD) : { . += 0x100; *(.bss .bss.*) *(COMMON) } :data
  /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.eh_frame*) *(.comment) }
}
