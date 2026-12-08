// startup.cpp: before the C++ constructors, from the Teensy core's
// startup_middle_hook: the PSRAM chips found and mapped (psram.cpp), so the
// RAM Card's constructor already writes to them.

#include <Arduino.h>
#include "psram.h"

extern "C" FLASHMEM void startup_middle_hook(void) {
  psramFind();
}
