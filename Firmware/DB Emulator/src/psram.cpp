// The PSRAM chip, on either of the Teensy 4.1's two footprints.
//
// The Teensy core looks for PSRAM only on the first footprint (FlexSPI2 chip
// select 0), the smaller set of pads, where the build guide puts it. A chip
// on the second footprint (chip select 1, the larger pads, meant for flash)
// is never found: external_psram_size stays 0, and 0x70000000, where EXTMEM
// puts the RAM Card, has nothing under it.
//
// This finds a chip on the second footprint and moves it to 0x70000000 by
// giving the first footprint a size of 0: FlexSPI2 places each chip select's
// range straight after the one before. Nothing past the chip's 8 MB is left
// mapped. It runs from startup_middle_hook,
// after the core's own search and before the C++ constructors, so the RAM
// Card's constructor already writes to the chip.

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

extern "C" FLASHMEM void startup_middle_hook(void) {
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
  // sequence, where FlexSPI2 can hold the bus: on the DB Controller, a 1.78 s
  // stall every 2^32 clocks (6502-DEV Bench dbc-psram-code). The core's own
  // layout, with the chip on the first footprint, has no such hole.
  while (!(FLEXSPI2_STS0 & FLEXSPI_STS0_ARBIDLE)) ;
  FLEXSPI2_MCR0 |= FLEXSPI_MCR0_MDIS;
  FLEXSPI2_FLSHA1CR0 = 0;
  FLEXSPI2_FLSHA2CR0 = 0x2000;  // 8 MB, in KB
  FLEXSPI2_FLSHB1CR0 = 0;
  FLEXSPI2_FLSHB2CR0 = 0;
  FLEXSPI2_MCR0 &= ~FLEXSPI_MCR0_MDIS;
  if (!flexspi2Command(4, 0)) return;  // QPI mode, which the core's read and write sequences use

  // What the core does when it finds the chip itself.
  external_psram_size = 8;
  sm_set_pool(&extmem_smalloc_pool, &_extram_end,
    external_psram_size * 0x100000 - ((uint32_t)&_extram_end - (uint32_t)&_extram_start),
    1, NULL);
  psramOnSecondFootprint = true;

  // And the MPU's FlexSPI2 region (the core's region 9, 16 MB) cut to the
  // chip's 8 MB, so the processor sees nothing past it.
  SCB_MPU_RNR = 9;
  if ((SCB_MPU_RBAR & 0xFFFFFFE0u) == 0x70000000u) {
    SCB_MPU_RASR = (SCB_MPU_RASR & ~SCB_MPU_RASR_SIZE(0x1F)) | SCB_MPU_RASR_SIZE(22);
    __asm__ volatile("dsb\n isb" ::: "memory");
  }
}
