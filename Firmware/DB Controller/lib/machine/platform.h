#ifndef _PLATFORM_H
#define _PLATFORM_H

// Where code and data go on the Teensy 4.1, without the Arduino headers:
// FASTRUN puts a function in the tightly coupled instruction memory, and
// DMAMEM puts data in RAM2, where the SD card's DMA and the cache don't meet.
// Elsewhere they mean nothing.
#if defined(__IMXRT1062__)
#ifndef FASTRUN
#define FASTRUN __attribute__((section(".fastrun"), noinline, noclone))
#endif
#ifndef DMAMEM
#define DMAMEM  __attribute__((section(".dmabuffers"), used))
#endif
#else
#define FASTRUN
#define DMAMEM
#endif

#endif
