/* Classic ESP32, run from the ROM loader, with no SPI flash mapping. */
ENTRY(start)
MEMORY {
  iram(rx) : ORIGIN = 0x40090000, LENGTH = 0x4000
  dram(rw) : ORIGIN = 0x3ffb0000, LENGTH = 0x4000
}
SECTIONS {
  .text : ALIGN(4) { *(.literal*) *(.text*) . = ALIGN(4); } > iram
  .data : ALIGN(4) { *(.rodata*) *(.data*) . = ALIGN(4); } > dram
  /DISCARD/ : { *(.xtensa.info) *(.comment) *(.xt.*) *(.eh_frame*) }
}
