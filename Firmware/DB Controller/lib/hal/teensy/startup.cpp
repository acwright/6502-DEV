// startup.cpp: before the C++ constructors, from the core's
// startup_middle_hook: the bus's RESB and PHI2 driven low, and the PSRAM chip
// found on either of the Teensy 4.1's footprints.
//
// RESB and PHI2: the core's start-up waits about 300 ms for USB after this
// hook, and the pins float until something drives them. Here they are low
// within a few milliseconds of power-on; BusPins::begin() takes them over in
// setup(). The fast GPIO ports are already chosen (the core does it just
// before this hook).
//
// PSRAM: the Teensy core looks for it only on the first footprint (FlexSPI2
// chip select 0), the smaller set of pads, where the build guide puts it. A
// chip on the second footprint (chip select 1, the larger pads, meant for
// flash) is never found: external_psram_size stays 0. This finds a chip there
// and moves it to 0x70000000 by giving the first footprint a size of 0:
// FlexSPI2 places each chip select's range straight after the one before. The
// same as the DB Emulator's src/psram.cpp.

#include <Arduino.h>
#include "smalloc.h"

extern "C" {
  extern uint8_t external_psram_size;
  extern struct smalloc_pool extmem_smalloc_pool;
  extern unsigned long _extram_start;
  extern unsigned long _extram_end;
}

bool psramOnSecondFootprint = false;

// The core's command table stays loaded: 0 leaves QPI mode, 1 and 2 reset
// the chip, 3 reads its ID, and 4 enters QPI mode.
#define PSRAM_SECOND        0x800000  // the second footprint's address while the first is 8 MB
#define PSRAM_ID            0x5D0D    // the ID the core accepts: APS6404L, or PJRC's chip
#define PSRAM_WAIT          1000000   // polls before a command is given up

FLASHMEM static bool flexspi2Command(uint32_t index, uint32_t addr) {
  FLEXSPI2_IPCR0 = addr;
  FLEXSPI2_IPCR1 = FLEXSPI_IPCR1_ISEQID(index);
  FLEXSPI2_IPCMD = FLEXSPI_IPCMD_TRG;
  for (uint32_t i = 0; !(FLEXSPI2_INTR & FLEXSPI_INTR_IPCMDDONE); i++) {
    if (i > PSRAM_WAIT) return false;
  }
  FLEXSPI2_INTR = FLEXSPI_INTR_IPCMDDONE;
  return true;
}

FLASHMEM static uint32_t flexspi2Id(uint32_t addr) {
  FLEXSPI2_IPCR0 = addr;
  FLEXSPI2_IPCR1 = FLEXSPI_IPCR1_ISEQID(3) | FLEXSPI_IPCR1_IDATSZ(4);
  FLEXSPI2_IPCMD = FLEXSPI_IPCMD_TRG;
  for (uint32_t i = 0; !(FLEXSPI2_INTR & FLEXSPI_INTR_IPCMDDONE); i++) {
    if (i > PSRAM_WAIT) return 0;
  }
  uint32_t id = FLEXSPI2_RFDR0;
  FLEXSPI2_INTR = FLEXSPI_INTR_IPCMDDONE | FLEXSPI_INTR_IPRXWA;
  return id & 0xFFFF;
}

// RESB (pin 38, GPIO6 bit 28) and PHI2 (pin 13, GPIO7 bit 3): GPIO, low, out.
FLASHMEM static void busLinesLow() {
  static const uint8_t pins[2] = { 38, 13 };
  for (uint8_t pin : pins) {
    const struct digital_pin_bitband_and_config_table_struct *p = digital_pin_to_info_PGM + pin;
    *p->pad = IOMUXC_PAD_DSE(7) | IOMUXC_PAD_SPEED(2);
    *p->mux = 5 | 0x10;
    *(p->reg + 34) = p->mask;     // DR_CLEAR: low first...
    *(p->reg + 1) |= p->mask;     // ...then out (GDIR)
  }
}

extern "C" FLASHMEM void startup_middle_hook(void) {
  busLinesLow();
#ifdef DBC_NO_PSRAM
  return;   // a diagnostic build (devboard_nopsram): the chip on the second footprint left alone
#endif
  if (external_psram_size) return;  // the core found the chip on the first footprint

  // Reset whatever is on the second footprint, then ask it what it is. A flash
  // chip there answers with another ID and is left alone.
  if (!flexspi2Command(0, PSRAM_SECOND)) return;
  if (!flexspi2Command(1, PSRAM_SECOND)) return;
  if (!flexspi2Command(2, PSRAM_SECOND)) return;
  if (flexspi2Id(PSRAM_SECOND) != PSRAM_ID) return;

  // The first footprint gets no addresses, so the second starts at 0x70000000.
  // Port B's two chip selects get none either: they keep their reset size of
  // 64 MB otherwise, and the 8 MB above the chip, still in the MPU's 16 MB
  // FlexSPI2 region, would decode to a chip select with no pins and no read
  // sequence. Something reaches there (no ordinary access: with the region cut
  // to 8 MB nothing faults), and FlexSPI2 holds the bus: the 1.78 s stall every
  // 2^32 clocks, phase 8's Q12. The core's own layout, with the chip on the
  // first footprint, has no such hole.
  while (!(FLEXSPI2_STS0 & FLEXSPI_STS0_ARBIDLE)) ;
  FLEXSPI2_MCR0 |= FLEXSPI_MCR0_MDIS;
  FLEXSPI2_FLSHA1CR0 = 0;
  FLEXSPI2_FLSHA2CR0 = 0x2000;  // 8 MB, in KB
#ifndef DBC_PSRAM_UNSEALED
  FLEXSPI2_FLSHB1CR0 = 0;
  FLEXSPI2_FLSHB2CR0 = 0;
#endif
  FLEXSPI2_MCR0 &= ~FLEXSPI_MCR0_MDIS;
  if (!flexspi2Command(4, 0)) return;  // QPI mode, which the core's read and write sequences use

  // What the core does when it finds the chip itself.
  external_psram_size = 8;
  sm_set_pool(&extmem_smalloc_pool, &_extram_end,
    external_psram_size * 0x100000 - ((uint32_t)&_extram_end - (uint32_t)&_extram_start),
    1, NULL);
  psramOnSecondFootprint = true;

#ifndef DBC_PSRAM_UNSEALED
  // And the MPU's FlexSPI2 region (the core's region 9, 16 MB) cut to the
  // chip's 8 MB, so the processor sees nothing past it: an access there faults
  // and the crash record names it. Either half alone ends the stall.
  SCB_MPU_RNR = 9;
  if ((SCB_MPU_RBAR & 0xFFFFFFE0u) == 0x70000000u) {
    SCB_MPU_RASR = (SCB_MPU_RASR & ~SCB_MPU_RASR_SIZE(0x1F)) | SCB_MPU_RASR_SIZE(22);
    __asm__ volatile("dsb\n isb" ::: "memory");
  }
#endif
}
