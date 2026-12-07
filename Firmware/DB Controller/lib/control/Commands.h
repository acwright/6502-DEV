/*
 * Commands.h: everything the DEV can be told to do, in one place, with no
 * printing. The menu port, the agent port and the network each turn what they
 * read into these calls, and what comes back into their own words, so none of
 * them can do what the others can't.
 *
 * Called from loop(). A change to the machine (a load, a switch, a reset) is
 * made between batches; on the Teensy the batch interrupt is masked around it.
 * Run, stop, the steps and a change of clock take effect at the next batch, so
 * they end later: settled() says when, and a port waits for it before it
 * answers.
 */
#ifndef _COMMANDS_H
#define _COMMANDS_H

#include <stdint.h>

#include "../bus/BusRunner.h"
#include "../hal/hal.h"
#include "../machine/machine.h"
#include "Control.h"
#include "Settings.h"

#define FILES_MAX      128     // a folder's files the lists hold
#define FILE_NAME_MAX  64      // a name's length, with its end

class Commands {
  public:
    Commands(Machine &machine, BusRunner &runner) : machine(machine), runner(runner) {}

    // Power-on: the settings read (and written, if there were none), the
    // switches and the clock set, the ROM loaded, the machine powered on, and
    // run if the settings say so.
    void begin(uint32_t unixSeconds);
    // loop()'s share: a change of clock waiting for the clock to stop.
    void service();
    // Whatever was last asked has happened.
    bool settled() const;

    // Running
    bool running() const { return wantRunning; }
    CmdStatus run();
    CmdStatus stop();
    CmdStatus toggleRun() { return wantRunning ? stop() : run(); }
    CmdStatus stepInstruction();   // stopped only
    CmdStatus stepCycle();         // stopped only
    // RESB low for 100 ms of cycles (two while stopped), the cards reset.
    CmdStatus reset();

    // The clock
    uint32_t frequency() const { return settings.frequency; }
    CmdStatus setFrequency(uint32_t hertz);   // one of FREQUENCY
    CmdStatus faster();                       // the next, from 1 MHz round to 1 Hz
    CmdStatus slower();                       // the last, from 1 Hz round to 1 MHz

    // The switches: a stand-in, or the bus. IO 1 and IO 2 go together.
    bool internal(Switch s) const { return settings.internal[s]; }
    CmdStatus setSwitch(Switch s, bool internal);
    CmdStatus toggleSwitch(Switch s) { return setSwitch(s, !settings.internal[s]); }

    // The folders, sorted by name. list() reads one; then the names are there.
    CmdStatus list(Folder folder);
    Folder listed() const { return listedFolder; }
    uint16_t fileCount() const { return files; }
    const char *fileName(uint16_t i) const { return i < files ? names[i] : ""; }

    // Loads, by name within the folder.
    CmdStatus loadROM(const char *name);      // and starts with it at the next power-on
    CmdStatus loadCart(const char *name);     // a reset starts it
    CmdStatus loadProgram(const char *name);  // at $0800
    CmdStatus unloadCart();                   // saving what it wrote to itself
    CmdStatus saveCart();
    const char *romName() const { return settings.romImage; }
    const char *programName() const { return program; }
    // "Hozmom-512K.crt (512K, bank $0E, unsaved)", or "None".
    const char *cartLine(char *buffer, unsigned size) const;
    CartStatus cartStatus() const { return lastCart; }

    // Memory as the core would read it, where that has no side effect: RAM,
    // ROM and a cart inside the Teensy. Not the I/O windows or the bus.
    bool readable(uint16_t address) const;
    uint8_t peek(uint16_t address) const;

    // The network: on or off, kept in the settings. lib/net reads network()
    // and follows it, after the answer it may be giving. `net` is null in a
    // build without the network.
    bool network() const { return net != nullptr && settings.network; }
    CmdStatus setNetwork(bool on);
    const NetState *net = nullptr;

    // RAM to /Snapshots/<seconds since 1970>.bin.
    CmdStatus snapshot(char *path, unsigned size);

    // An upload: begin, the pieces in order, end. The file is written beside
    // its place and put there only when it is whole and checked: `size` and
    // `crc` (CRC-32), when known. Not over /Storage.bin or /Settings.ini.
    CmdStatus uploadBegin(const char *path, uint32_t size, bool sizeKnown, uint32_t crc, bool crcKnown);
    CmdStatus uploadData(uint32_t offset, const uint8_t *bytes, uint32_t length);
    CmdStatus uploadEnd();
    void uploadCancel();
    bool uploading() const { return upload != nullptr; }
    uint32_t uploaded() const { return uploadReceived; }
    const char *uploadProblem() const { return uploadWhy; }

    Machine &machine;
    BusRunner &runner;

  private:
    Settings settings;
    bool wantRunning = false;
    bool frequencyWaiting = false;
    uint32_t newFrequency = 0;
    char program[FILE_NAME_MAX] = "None";
    CartStatus lastCart = CART_OK;

    Folder listedFolder = FOLDER_ROMS;
    uint16_t files = 0;
    char names[FILES_MAX][FILE_NAME_MAX];

    hal_file_t *upload = nullptr;
    char uploadPath[128];
    char uploadTemp[136];
    uint32_t uploadReceived = 0, uploadSize = 0, uploadCrc = 0, uploadRunning = 0;
    bool uploadSizeKnown = false, uploadCrcKnown = false;
    const char *uploadWhy = "";

    void applySwitches();
    void save();
    bool sdMissing() const;
    CmdStatus uploadFail(const char *why);
};

uint32_t crc32Update(uint32_t crc, const uint8_t *bytes, uint32_t length);   // start from 0

#endif
