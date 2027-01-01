/* STM32F405RG (WeAct STM32F4 Core Board): 1 MB flash, 128 KB SRAM1+2, 64 KB CCM.
 *
 * CCM is fastest for the CPU but the DMA controllers cannot reach it, so:
 *   CCM  : .data, .bss, heap, stack           (everything by default)
 *   SRAM : .sram  (NOLOAD, zeroed at boot)     DMA buffers and big DSP state;
 *          put objects there with  __attribute__((section(".sram")))
 */
ENTRY(Reset_Handler)

MEMORY
{
  /* 64 KB at the start belong to the USB-drive bootloader (../bootloader) and the
   * last 128 KB sector to saved settings (chorus_factory/settings.c). */
  FLASH (rx)  : ORIGIN = 0x08010000, LENGTH = 832K
  SRAM  (rwx) : ORIGIN = 0x20000000, LENGTH = 128K
  CCM   (rw)  : ORIGIN = 0x10000000, LENGTH = 64K
}

_Min_Stack_Size = 0x2000;   /* 8 KB */
_Min_Heap_Size  = 0x1000;   /* 4 KB (snprintf, nothing else allocates) */
_estack = ORIGIN(CCM) + LENGTH(CCM);

SECTIONS
{
  .isr_vector : { . = ALIGN(4); KEEP(*(.isr_vector)) . = ALIGN(4); } > FLASH

  .text :
  {
    . = ALIGN(4);
    *(.text) *(.text*) *(.glue_7) *(.glue_7t) *(.eh_frame)
    KEEP(*(.init)) KEEP(*(.fini))
    . = ALIGN(4);
  } > FLASH

  .rodata : { . = ALIGN(4); *(.rodata) *(.rodata*) . = ALIGN(4); } > FLASH
  .ARM.extab : { *(.ARM.extab* .gnu.linkonce.armextab.*) } > FLASH
  .ARM : { __exidx_start = .; *(.ARM.exidx*) __exidx_end = .; } > FLASH

  .preinit_array : { PROVIDE_HIDDEN(__preinit_array_start = .); KEEP(*(.preinit_array*)) PROVIDE_HIDDEN(__preinit_array_end = .); } > FLASH
  .init_array : { PROVIDE_HIDDEN(__init_array_start = .); KEEP(*(SORT(.init_array.*))) KEEP(*(.init_array*)) PROVIDE_HIDDEN(__init_array_end = .); } > FLASH
  .fini_array : { PROVIDE_HIDDEN(__fini_array_start = .); KEEP(*(SORT(.fini_array.*))) KEEP(*(.fini_array*)) PROVIDE_HIDDEN(__fini_array_end = .); } > FLASH

  _sidata = LOADADDR(.data);
  .data :
  {
    . = ALIGN(4);
    _sdata = .;
    *(.data) *(.data*)
    . = ALIGN(4);
    _edata = .;
  } > CCM AT> FLASH

  .bss (NOLOAD) :
  {
    . = ALIGN(4);
    _sbss = .;
    __bss_start__ = _sbss;
    *(.bss) *(.bss*) *(COMMON)
    . = ALIGN(4);
    _ebss = .;
    __bss_end__ = _ebss;
  } > CCM

  ._user_heap_stack (NOLOAD) :
  {
    . = ALIGN(8);
    PROVIDE(end = .);
    PROVIDE(_end = .);
    . = . + _Min_Heap_Size;
    . = . + _Min_Stack_Size;
    . = ALIGN(8);
  } > CCM

  .sram (NOLOAD) :
  {
    . = ALIGN(8);
    _ssram = .;
    *(.sram) *(.sram*)
    . = ALIGN(4);
    _esram = .;
  } > SRAM

  /DISCARD/ : { libc.a(*) libm.a(*) libgcc.a(*) }
  .ARM.attributes 0 : { *(.ARM.attributes) }
}
