ENTRY(_start)
PHDRS { all PT_LOAD FLAGS(7); tls PT_TLS FLAGS(4); }
SECTIONS {
  . = 0x600000000000 + 1M;
  .multiboot : AT(ADDR(.multiboot) - 0x600000000000) { KEEP(*(.multiboot)) } :all
  .text : { *(.text .text.*) } :all
  .rodata : { *(.rodata .rodata.* .data.rel.ro .data.rel.ro.*) } :all
  .eh_frame : { *(.eh_frame) } :all
  .init_array : { __init_start = .; KEEP(*(.init_array .init_array.*)) __init_end = .; } :all
  .got : { *(.got .got.*) } :all
  .data : { *(.data .data.*) } :all
  .tdata : ALIGN(64) { __tdata_start = .; *(.tdata .tdata.*) } :all :tls
  __tdata_end = .;
  .tbss : { *(.tbss .tbss.*) } :all :tls
  __tls_size = ADDR(.tbss) + SIZEOF(.tbss) - __tdata_start;
  _edata = .;
  .bss : ALIGN(4096) { *(.bss .bss.* COMMON) } :all
  _end = .;
  /DISCARD/ : { *(.comment .note .note.* .gcc_except_table*) }
}
