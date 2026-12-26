/* TN-Watch-1 SmartFusion2/QEMU development linker script.
 *
 * Scope: QEMU `emcraft-sf2` machine model only (M2S010 emulation: 256 KiB
 * eNVM at 0x00000000, 64 KiB eSRAM at 0x20000000).  This is NOT a
 * KRYTEN-M3+ board linker script and carries no flight qualification. */

ENTRY(Reset_Handler)

MEMORY
{
  ENVM  (rx)  : ORIGIN = 0x00000000, LENGTH = 256K
  ESRAM (rwx) : ORIGIN = 0x20000000, LENGTH = 64K
}

/* Initial MSP at the top of emulated eSRAM.  The boot/scheduler stack grows
 * down from here and is checked against the end of .bss below. */
_estack = ORIGIN(ESRAM) + LENGTH(ESRAM);

SECTIONS
{
  .isr_vector :
  {
    KEEP(*(.isr_vector))
  } > ENVM

  .text :
  {
    *(.text.Reset_Handler)
    *(.text*)
    *(.rodata*)
    . = ALIGN(4);
  } > ENVM

  .data :
  {
    . = ALIGN(4);
    _sdata = .;
    *(.data*)
    . = ALIGN(4);
    _edata = .;
  } > ESRAM AT > ENVM
  _sidata = LOADADDR(.data);

  .bss (NOLOAD) :
  {
    . = ALIGN(4);
    _sbss = .;
    *(.bss*)
    *(COMMON)
    . = ALIGN(8);
    _ebss = .;
  } > ESRAM

  /DISCARD/ :
  {
    *(.comment)
    *(.note*)
    *(.ARM.exidx*)
  }

  ASSERT(_sidata + SIZEOF(.data) <= ORIGIN(ENVM) + LENGTH(ENVM),
         "eNVM overflow: text plus data load image exceeds 256 KiB")
  ASSERT(_ebss + 4096 <= _estack,
         "eSRAM overflow: scheduler stack requires 4 KiB above .bss")
}
