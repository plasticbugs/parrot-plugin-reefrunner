/* tools/armcount/bench-xip.ld: an XIP plugin's layout (cvcart_plugin ... XIP,
   sdk/.../cvplugin.cmake), for build.sh --xip. The code and its constants
   stay in flash at 0x10000000 and run in place through the XIP cache, as
   they do from the plugin's slot; what the plugin puts in SRAM
   (.time_critical, __not_in_flash_func, the scratch banks), its data and
   its variables are in SRAM. armcount.py loads the ELF as it is, so .data
   needs no copy from flash. */
MEMORY {
  FLASH (rx) : ORIGIN = 0x10000000, LENGTH = 2044K
  RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 512K
}
ENTRY(_start)
SECTIONS {
  .text : { *(.text._start) *(.text*) *(.rodata*) } > FLASH
  .ram_code : { *(.time_critical*) *(.scratch_x*) *(.scratch_y*) } > RAM
  .data : { *(.data*) } > RAM
  .bss (NOLOAD) : { __bss_start = .; *(.bss*) *(COMMON) __bss_end = .; } > RAM
  __stack_top = ORIGIN(RAM) + LENGTH(RAM);
}
