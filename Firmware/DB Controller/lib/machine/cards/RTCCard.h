#ifndef _RTC_CARD_H
#define _RTC_CARD_H

#include <atomic>
#include "IO.h"

/**
 * DS1511Y Real-Time Clock IC Emulation
 * 
 * Register Map (0x00-0x1F):
 * 0x00: Seconds (BCD, 00-59)
 * 0x01: Minutes (BCD, 00-59)
 * 0x02: Hours (BCD, 00-23)
 * 0x03: Day of Week (1-7, 1=Sunday)
 * 0x04: Date (BCD, 01-31)
 * 0x05: Month (BCD, 01-12) + Control bits (EOSC, E32K)
 * 0x06: Year (BCD, 00-99)
 * 0x07: Century (BCD, 00-39)
 * 0x08: Alarm Seconds (BCD, 00-59) + AM1 bit
 * 0x09: Alarm Minutes (BCD, 00-59) + AM2 bit
 * 0x0A: Alarm Hours (BCD, 00-23) + AM3 bit
 * 0x0B: Alarm Day/Date + AM4, DY/DT bits
 * 0x0C: Watchdog (0.1 Second and 0.01 Second)
 * 0x0D: Watchdog (0.1 Second and Second)
 * 0x0E: Control A (BLF1, BLF2, PBS, PAB, TDF, KSF, WDF, IRQF)
 * 0x0F: Control B (TE, CS, BME, TPE, TIE, KIE, WDE, WDS)
 * 0x10: RAM Address (Extended RAM Address pointer)
 * 0x11: Reserved
 * 0x12: Reserved
 * 0x13: RAM Data (Extended RAM Data at address pointed to by 0x10)
 */
class RTCCard: public IO {
  public:
    RTCCard();
    ~RTCCard() {};

    // Power-on: the time from the clock chip, and KSF raised, as the
    // battery-backed chip shows after a cold start.
    void powerOn(uint32_t unixSeconds);

    // loop()'s side. The clock chip's time, posted on every pass: the card
    // counts a second each time it moves. And a time the 6502 has set, which
    // loop() writes to the chip and then acknowledges.
    void setClockSeconds(uint32_t unixSeconds) { this->clockSeconds.store(unixSeconds, std::memory_order_release); }
    // A set is pending while the card's count of sets differs from the count
    // loop() last acknowledged. loop() takes the count, then the time, writes
    // the chip, and acknowledges the count it took; a set made meanwhile stays
    // pending and is written on the next pass.
    bool clockSetPending(uint32_t &sequence, uint32_t &unixSeconds) const;
    void clockSetDone(uint32_t sequence) { this->clockSetAck.store(sequence, std::memory_order_release); }

    uint8_t read(uint16_t address) override;
    void    write(uint16_t address, uint8_t value) override;
    uint8_t tick(uint32_t cpuFrequency) override;
    void    reset() override;

  private:
    // RTC Registers (user-visible)
    uint8_t userSeconds;
    uint8_t userMinutes;
    uint8_t userHours;
    uint8_t userDayOfWeek;
    uint8_t userDate;
    uint8_t userMonth;
    uint8_t monthControl;
    uint8_t userYear;
    uint8_t userCentury;

    // Internal timekeeping registers
    uint8_t internalSeconds;
    uint8_t internalMinutes;
    uint8_t internalHours;
    uint8_t internalDayOfWeek;
    uint8_t internalDate;
    uint8_t internalMonth;
    uint8_t internalYear;
    uint8_t internalCentury;

    // Alarm registers
    uint8_t alarmSeconds;
    uint8_t alarmMinutes;
    uint8_t alarmHours;
    uint8_t alarmDayDate;

    // Watchdog
    uint8_t watchdog1;
    uint8_t watchdog2;
    uint16_t watchdogCounterCentis;
    uint32_t watchdogCycleCounter;

    // Control registers
    uint8_t controlA;
    uint8_t controlB;

    // Extended RAM
    uint8_t ramAddress;
    uint8_t ramData[256];

    // Time tracking. Seconds come from the clock chip (see tick()); the
    // watchdog and the user-to-internal transfer still count cycles, being
    // fractions of a second.
    std::atomic<uint32_t> clockSeconds{0};
    uint32_t lastSecond;
    std::atomic<uint32_t> clockSetCount{0};
    std::atomic<uint32_t> clockSetAck{0};
    std::atomic<uint32_t> clockSetValue{0};
    bool clockSetOutstanding() const { return clockSetCount.load(std::memory_order_acquire) != clockSetAck.load(std::memory_order_acquire); }
    void postClockSet();
    uint32_t cpuFrequency;
    uint32_t transferCycleCounter;
    bool pendingUserToInternal;
    bool userSyncNeeded;
    bool lastTEEnabled;

    // Cached division results (recomputed when cpuFrequency changes)
    uint32_t cachedTransferCycles;
    uint32_t cachedWatchdogCyclesPerCenti;
    uint32_t lastCachedFrequency;

    // Helper methods
    void initializeWithCurrentTime(uint32_t unixSeconds);
    void loadTime(uint32_t unixSeconds);
    uint8_t decimalToBCD(uint8_t decimal);
    uint8_t bcdToDecimal(uint8_t bcd);
    uint8_t getDaysInMonth(uint8_t month, uint8_t year, uint8_t century);
    uint8_t getNextDayOfWeek(uint8_t currentDay);
    void copyInternalToUser();
    void copyUserToInternal();
    uint32_t getTransferCyclesRequired();
    void markUserTimeWrite();
    void incrementTime();
    void checkAlarm();
    void raiseInterruptIfEnabled(uint8_t flagMask, uint8_t enableMask);
    void setKickstartFlag();
    uint16_t decodeWatchdogCentis();
    void reloadWatchdog();
    void stepWatchdog(uint32_t cycles);
    // The cycles counted but not yet worked through (tick()): the card looks
    // at the clock chip every few cycles, and before any access, so what the
    // 6502 reads is exact. One cycle at a time below 16 kHz.
    uint32_t pendingCycles = 0, pollEvery = 1, pollFrequency = 0;
    uint8_t tickBy(uint32_t cpuFrequency, uint32_t cycles);
    void catchUp() { if (pendingCycles) { const uint32_t n = pendingCycles; pendingCycles = 0; tickBy(pollFrequency, n); } }
};

#endif