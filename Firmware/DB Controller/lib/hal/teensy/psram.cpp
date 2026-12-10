// psram.cpp: the PSRAM chips, wherever a Teensy 4.1 has them. The DB Emulator,
// the DEV's earlier firmware, had the same file until it was retired;
// test/psram tests psram_plan.h.
//
// The Teensy has two footprints under it for memory chips: the smaller pads,
// meant for PSRAM, and the larger pads, meant for flash or a second PSRAM chip.
// Teensys come with either filled or both: PJRC's page has one 8 MB chip, two,
// or one with flash, and Proto Supplies sells them fitted, with 8 or 16 MB
// chips, one or two, and NOR or NAND flash on the larger pads.
//
// The core, Teensyduino 1.59 as PlatformIO's teensy platform installs it, finds
// only AP Memory's 8 MB chip and its equivalents (ID 5D0D), only on the smaller
// pads, and a second only when the first is there. This runs from
// startup_middle_hook, after the core's search and before the C++ constructors,
// and finds what it missed: a chip on the larger pads alone, and ISSI's chips,
// 8 or 16 MB (ID 5D9D), as the core finds them from 1.60 on. A flash chip
// answers with another ID and is left alone: nothing here uses it.
//
// Then the chips are mapped and nothing past them (psram_plan.h): each
// footprint's range is its chip's size, 0 without one, port B's two chip
// selects get none, and the MPU's FlexSPI2 region (the core's region 9, 16 MB)
// covers the chips' total. Port B has no pins: a speculative read that reaches
// it, inside that region, makes FlexSPI2 hold the bus for 2^30 clocks. On the
// DB Controller, with the larger pads' chip moved down and port B left at its
// reset size, that was a 1.78 s stall every 2^32 clocks (AC6502-DEV Bench,
// 2026-12-07 dbc-psram-code); PJRC's forum found the same stall with two chips
// and a 32 MB region (thread 78171), and the core after 1.62 cuts its region
// to the chips the same way.
//
// With no PSRAM, the core's layout stays as it is: its region then holds only
// the two footprints, whose pins answer at once, and a firmware built to put
// its memory there without asking (as the DB Emulator's EXTMEM RAM Card was)
// writes there without a chip.

#include <Arduino.h>
#include "smalloc.h"
#include "psram.h"
#include "psram_plan.h"

#if !defined(TEENSYDUINO) || TEENSYDUINO != 159
#error "psram.cpp follows Teensyduino 1.59's configure_external_ram() (teensy4/startup.c): check it against this core's, which from 1.60 on finds more chips and sets the MPU itself"
#endif

extern "C" {
  extern uint8_t external_psram_size;
  extern struct smalloc_pool extmem_smalloc_pool;
  extern unsigned long _extram_start;
  extern unsigned long _extram_end;
}

uint8_t psramMb[2] = { 0, 0 };

// The core's command table stays loaded: 0 leaves QPI mode, 1 and 2 reset the
// chip, 3 reads its ID, and 4 enters QPI mode.
#define PSRAM_LARGER_ASKED  0x800000  // the larger pads' address while the smaller pads' range is the core's 8 MB
#define PSRAM_WAIT          1000000   // polls before a command is given up

FLASHMEM static bool command(uint32_t index, uint32_t addr) {
  FLEXSPI2_IPCR0 = addr;
  FLEXSPI2_IPCR1 = FLEXSPI_IPCR1_ISEQID(index);
  FLEXSPI2_IPCMD = FLEXSPI_IPCMD_TRG;
  for (uint32_t i = 0; !(FLEXSPI2_INTR & FLEXSPI_INTR_IPCMDDONE); i++) {
    if (i > PSRAM_WAIT) return false;
  }
  FLEXSPI2_INTR = FLEXSPI_INTR_IPCMDDONE;
  return true;
}

FLASHMEM static bool readId(uint32_t addr, uint32_t *id) {
  FLEXSPI2_IPCR0 = addr;
  FLEXSPI2_IPCR1 = FLEXSPI_IPCR1_ISEQID(3) | FLEXSPI_IPCR1_IDATSZ(4);
  FLEXSPI2_IPCMD = FLEXSPI_IPCMD_TRG;
  for (uint32_t i = 0; !(FLEXSPI2_INTR & FLEXSPI_INTR_IPCMDDONE); i++) {
    if (i > PSRAM_WAIT) return false;
  }
  *id = FLEXSPI2_RFDR0;
  FLEXSPI2_INTR = FLEXSPI_INTR_IPCMDDONE | FLEXSPI_INTR_IPRXWA;
  return true;
}

// Resets what is at addr and asks what it is: a PSRAM chip's size, left in QPI
// mode (which the core's read and write sequences use), or 0. These are the
// commands the core gives each footprint it looks at, so a flash chip has had
// them before; it resets on 66/99 or ignores them, and only reads its ID.
FLASHMEM static uint8_t ask(uint32_t addr) {
  uint32_t id;
  if (!command(0, addr) || !command(1, addr) || !command(2, addr) || !readId(addr, &id)) return 0;
  const uint8_t mb = psramChipMb(id);
  if (mb && !command(4, addr)) return 0;
  return mb;
}

FLASHMEM void psramFind(void) {
  const uint8_t coreMb = external_psram_size;
  uint8_t mb[2];
  for (int f = 0; f < 2; f++) mb[f] = psramCoreFound(coreMb, f);
  if (psramAsk(coreMb, 0)) mb[0] = ask(0);
  if (psramAsk(coreMb, 1)) mb[1] = ask(PSRAM_LARGER_ASKED);
  psramMb[0] = mb[0];
  psramMb[1] = mb[1];

  const PsramLayout l = psramLayout(mb[0], mb[1]);
  if (l.mb == 0) return;

  while (!(FLEXSPI2_STS0 & FLEXSPI_STS0_ARBIDLE)) ;
  FLEXSPI2_MCR0 |= FLEXSPI_MCR0_MDIS;
  FLEXSPI2_FLSHA1CR0 = l.rangeKb[0];
  FLEXSPI2_FLSHA2CR0 = l.rangeKb[1];
#ifndef PSRAM_UNSEALED
  FLEXSPI2_FLSHB1CR0 = 0;
  FLEXSPI2_FLSHB2CR0 = 0;
#endif
  FLEXSPI2_MCR0 &= ~FLEXSPI_MCR0_MDIS;

  // What the core does with the chips it finds, for the total found here.
  if (l.mb != coreMb) {
    external_psram_size = l.mb;
    sm_set_pool(&extmem_smalloc_pool, &_extram_end,
      (uint32_t)l.mb * 0x100000 - ((uint32_t)&_extram_end - (uint32_t)&_extram_start),
      1, NULL);
  }

#ifndef PSRAM_UNSEALED
  SCB_MPU_RNR = 9;
  if ((SCB_MPU_RBAR & 0xFFFFFFE0u) == 0x70000000u) {
    SCB_MPU_RASR = (SCB_MPU_RASR & ~(SCB_MPU_RASR_SIZE(0x1F) | SCB_MPU_RASR_SRD(0xFF)))
      | SCB_MPU_RASR_SIZE(l.mpuSize) | SCB_MPU_RASR_SRD(l.mpuSrd);
    __asm__ volatile("dsb\n isb" ::: "memory");
  }
#endif
}
