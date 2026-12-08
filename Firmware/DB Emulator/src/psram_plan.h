// psram_plan.h: what psram.cpp decides about the Teensy 4.1's PSRAM chips, kept
// apart from the registers so that it can be tested on a computer (the DB
// Controller's test/psram). Identical in the DB Controller (lib/hal/teensy/)
// and the DB Emulator (src/).
//
// The two footprints under the Teensy: [0] the smaller pads (FlexSPI2 chip
// select 0), meant for PSRAM, and [1] the larger pads (chip select 1), meant
// for flash or a second PSRAM chip. Sizes are in MB.
#ifndef PSRAM_PLAN_H
#define PSRAM_PLAN_H

#include <stdint.h>

// A chip's size from the 32 bits its read-ID command returns, or 0 for
// anything that isn't PSRAM: no chip, or a flash chip. The IDs and sizes are the
// Teensy core's own from Teensyduino 1.60 on (teensy4/startup.c,
// flexspi2_psram_size()): 5D0D is AP Memory's APS6404L and its equivalents
// (Ipus, ESP, Lyontek), 8 MB; 5D9D is ISSI's, whose density bits say 8 or 16 MB
// (the IS66WVS16M8FBLL, 16 MB).
static inline uint8_t psramChipMb(uint32_t id) {
  switch (id & 0xFFFF) {
    case 0x5D0D:
      return 8;
    case 0x5D9D:
      switch ((id >> 21) & 7) {
        case 3: return 8;
        case 4: return 16;
      }
      return 0;
  }
  return 0;
}

// What Teensyduino 1.59's start-up has found by the time startup_middle_hook
// runs, from its external_psram_size. It knows only the 5D0D chips, looks on the
// smaller pads first, and on the larger pads only when the smaller have one:
//   16: a chip on each footprint, both in QPI mode, the pool zeroed
//    8: a chip on the smaller pads, in QPI mode; the larger pads hold no 5D0D chip
//    0: the smaller pads hold no 5D0D chip; the larger pads not looked at
// A footprint whose chip it didn't find is asked again here (psramAsk), since an
// ISSI chip, or a chip on the larger pads alone, is one it can't find.
static inline bool psramAsk(uint8_t coreMb, int footprint) {
  return footprint == 0 ? coreMb == 0 : coreMb < 16;
}
static inline uint8_t psramCoreFound(uint8_t coreMb, int footprint) {
  return footprint == 0 ? (coreMb >= 8 ? 8 : 0) : (coreMb == 16 ? 8 : 0);
}

// The chips mapped and nothing else. FlexSPI2 gives each chip select its range
// straight after the one before: each footprint's range is its chip's size, 0
// without one, so the chips sit together from 0x70000000. The MPU's FlexSPI2
// region (the core's region 9) covers exactly their total: SIZE n is 2^(n+1)
// bytes, and 24 MB is 32 MB with its top two eighths turned off (SRD), as the
// core has it from 1.60 on.
struct PsramLayout {
  uint8_t  mb;          // the total, the core's external_psram_size; 0, nothing changes
  uint32_t rangeKb[2];  // FLSHA1CR0 and FLSHA2CR0, in KB
  uint32_t largerAt;    // the larger pads' chip's address within FlexSPI2
  uint32_t mpuSize;     // the region's SIZE field
  uint32_t mpuSrd;      // its SRD field
};

static inline PsramLayout psramLayout(uint8_t smallerMb, uint8_t largerMb) {
  PsramLayout l = {};
  l.mb = (uint8_t)(smallerMb + largerMb);
  if (l.mb == 0) return l;
  l.rangeKb[0] = (uint32_t)smallerMb << 10;
  l.rangeKb[1] = (uint32_t)largerMb << 10;
  l.largerAt = (uint32_t)smallerMb << 20;
  switch (l.mb) {
    case 8:  l.mpuSize = 22; break;
    case 16: l.mpuSize = 23; break;
    case 24: l.mpuSize = 24; l.mpuSrd = 0xC0; break;
    default: l.mpuSize = 24; break;   // 32
  }
  return l;
}

// Where the Info lines say the chips are. The smaller pads are where a single
// chip belongs, so they go unsaid.
static inline const char *psramWhere(const uint8_t mb[2]) {
  if (mb[1] == 0) return "";
  return mb[0] ? ", on both sets of pads" : ", on the larger pads";
}

#endif
