// images.S: the memory images the core build carries in flash, so it needs no
// SD card. bench/core.mjs `images` puts them in bench/build/core/ (not kept in
// the repository): Klaus Dormann's functional and 65C02 extended-opcode tests
// (64 KB each, from AC6502-EMULATOR's test-suites, as test/cpu uses them) and
// BIOS 1.8 (32 KB, built from AC6502-BIOS's v1.x branch). Paths are from the
// project folder, where PlatformIO runs the assembler.

  .section .progmem.images, "a"
  .balign 32

  .global coreKlausFunctional
coreKlausFunctional:
  .incbin "bench/build/core/6502_functional_test.bin"

  .global coreKlausExtended
coreKlausExtended:
  .incbin "bench/build/core/65C02_extended_opcodes_test.bin"

  .global coreBios
coreBios:
  .incbin "bench/build/core/bios-1.8.bin"
