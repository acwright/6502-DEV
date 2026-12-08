// psram_plan.h's decisions for every way the two footprints can be filled, with
// Teensyduino 1.59's own search in front of them as startup.c has it, and the
// totals against the core's later search (teensy4/startup.c after 1.62).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../lib/hal/teensy/psram_plan.h"

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); failures++; } } while (0)

// What can be on a footprint, and what its read-ID command returns.
struct Part { const char *name; uint32_t id; uint8_t mb; bool core159; };
static const Part PARTS[] = {
  { "nothing",          0xFFFFFFFFu, 0,  false },   // the pads' pull-ups
  { "nothing (low)",    0x00000000u, 0,  false },
  { "NOR flash",        0x001840EFu, 0,  false },   // W25Q128JV's JEDEC bytes, whatever the dummy clocks do
  { "NAND flash",       0x0021AAEFu, 0,  false },   // W25N01G/W25N02K
  { "APS6404L 8 MB",    0x1E5D5D0Du, 8,  true  },
  { "ISSI 8 MB",        0x00605D9Du, 8,  false },   // density bits 011
  { "ISSI 16 MB",       0x00805D9Du, 16, false },   // density bits 100: IS66WVS16M8FBLL
  { "ISSI, other size", 0x00A05D9Du, 0,  false },   // density bits 101: no size the core knows
};
static const int N = sizeof(PARTS) / sizeof(PARTS[0]);

// Teensyduino 1.59's configure_external_ram(): only 5D0D, smaller pads first.
static uint8_t core159(const Part &smaller, const Part &larger) {
  if ((smaller.id & 0xFFFF) != 0x5D0D) return 0;
  return (larger.id & 0xFFFF) == 0x5D0D ? 16 : 8;
}

// The core after 1.62: flexspi2_psram_size() on the smaller pads, then the
// larger only when the smaller have a chip.
static uint8_t coreLater(const Part &smaller, const Part &larger) {
  const uint8_t s = psramChipMb(smaller.id);
  return s ? (uint8_t)(s + psramChipMb(larger.id)) : 0;
}

int main() {
  // The IDs alone.
  for (const Part &p : PARTS) CHECK(psramChipMb(p.id) == p.mb, "%s: %u MB", p.name, psramChipMb(p.id));

  int configurations = 0;
  for (int a = 0; a < N; a++) {
    for (int b = 0; b < N; b++) {
      const Part &smaller = PARTS[a], &larger = PARTS[b];
      configurations++;

      // psramFind(), without the registers.
      const uint8_t coreMb = core159(smaller, larger);
      uint8_t mb[2];
      bool asked[2];
      for (int f = 0; f < 2; f++) {
        mb[f] = psramCoreFound(coreMb, f);
        asked[f] = psramAsk(coreMb, f);
      }
      if (asked[0]) mb[0] = psramChipMb(smaller.id);
      if (asked[1]) mb[1] = psramChipMb(larger.id);
      const PsramLayout l = psramLayout(mb[0], mb[1]);

      char what[80];
      snprintf(what, sizeof(what), "%s + %s", smaller.name, larger.name);

      // Every chip found, on its own footprint, and nothing else.
      CHECK(mb[0] == smaller.mb && mb[1] == larger.mb, "%s: found %u + %u MB", what, mb[0], mb[1]);
      CHECK(l.mb == smaller.mb + larger.mb, "%s: total %u MB", what, l.mb);

      // A chip the core found is in QPI mode and never asked again; one it
      // didn't find is asked.
      const uint8_t coreFound[2] = { psramCoreFound(coreMb, 0), psramCoreFound(coreMb, 1) };
      for (int f = 0; f < 2; f++) {
        CHECK(!(coreFound[f] && asked[f]), "%s: footprint %d found by the core and asked again", what, f);
        const bool coreSaw = f == 0 ? smaller.core159 : (smaller.core159 && larger.core159);
        CHECK(asked[f] == !coreSaw, "%s: footprint %d asked %d", what, f, asked[f]);
      }

      // The same total as the core's later search wherever it finds anything;
      // where it finds nothing, the larger pads' chip alone.
      const uint8_t later = coreLater(smaller, larger);
      if (later) CHECK(l.mb == later, "%s: %u MB here, %u MB in the later core", what, l.mb, later);
      else CHECK(l.mb == larger.mb && smaller.mb == 0, "%s: %u MB, the later core none", what, l.mb);

      if (l.mb == 0) {
        CHECK(l.rangeKb[0] == 0 && l.rangeKb[1] == 0 && l.mpuSize == 0, "%s: no PSRAM, but a layout", what);
        continue;
      }

      // The ranges: each chip's size, together from 0, the larger pads' chip
      // straight after the smaller pads'.
      CHECK(l.rangeKb[0] == (uint32_t)smaller.mb << 10, "%s: A1 %u KB", what, (unsigned)l.rangeKb[0]);
      CHECK(l.rangeKb[1] == (uint32_t)larger.mb << 10, "%s: A2 %u KB", what, (unsigned)l.rangeKb[1]);
      CHECK(l.largerAt == (uint32_t)smaller.mb << 20, "%s: the larger pads' chip at %X", what, (unsigned)l.largerAt);

      // The MPU's region: exactly the total, from a power of two less the
      // eighths turned off, and the core's own values (SIZE_8M to SIZE_32M).
      CHECK(l.mpuSize >= 22 && l.mpuSize <= 24, "%s: SIZE %u", what, (unsigned)l.mpuSize);
      const uint64_t bytes = 1ull << (l.mpuSize + 1);
      int off = 0;
      for (int i = 0; i < 8; i++) off += (l.mpuSrd >> i) & 1;
      CHECK(bytes / 8 * (8 - off) == (uint64_t)l.mb << 20, "%s: the region is %llu bytes for %u MB", what,
            (unsigned long long)(bytes / 8 * (8 - off)), l.mb);
      CHECK(off == 0 || (l.mpuSrd & 0x80), "%s: an eighth turned off below the top", what);
      const uint32_t sizeFor = l.mb == 8 ? 22 : l.mb == 16 ? 23 : 24;
      const uint32_t srdFor = l.mb == 24 ? 0xC0 : 0;
      CHECK(l.mpuSize == sizeFor && l.mpuSrd == srdFor, "%s: SIZE %u SRD %02X", what,
            (unsigned)l.mpuSize, (unsigned)l.mpuSrd);
    }
  }

  // What the Info lines say.
  const uint8_t s[2] = { 8, 0 }, lg[2] = { 0, 8 }, both[2] = { 8, 16 };
  CHECK(strcmp(psramWhere(s), "") == 0, "smaller: '%s'", psramWhere(s));
  CHECK(strcmp(psramWhere(lg), ", on the larger pads") == 0, "larger: '%s'", psramWhere(lg));
  CHECK(strcmp(psramWhere(both), ", on both sets of pads") == 0, "both: '%s'", psramWhere(both));

  if (failures) { printf("%d failures\n", failures); return 1; }
  printf("psram: %d ways to fill the two footprints, each chip found and mapped, and nothing past them\n", configurations);
  return 0;
}
