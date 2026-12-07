/*
 * Menu.h: the menu port, for a person at a terminal. One key a command, as the
 * DB Emulator's menu has always been, with Configure I/O back.
 *
 * Every key calls the command layer and prints what comes back. A command that
 * ends later (run, stop, a step) is printed when it has; meanwhile the menu
 * reads no more keys, and they wait in the port.
 */
#ifndef _MENU_H
#define _MENU_H

#include <stdint.h>

#include "Commands.h"
#include "Output.h"
#include "Xmodem.h"

class Menu {
  public:
    Menu(Commands &commands, Output &out) : cmd(commands), out(out) {}

    void begin();                  // the Info screen
    bool ready() const;            // ready for the next byte
    void feed(uint8_t byte);       // a byte typed
    void service();                // loop(): a command ending, the upload's clock
    // A button on the board, as its key: ignored while the menu is busy.
    void button(char key);

  private:
    enum Context : uint8_t { CTX_ROM, CTX_CART, CTX_PROG, CTX_MEM, CTX_IO };
    enum Mode : uint8_t { KEYS, UPLOAD_FOLDER, UPLOAD_NAME, UPLOAD_XMODEM };
    enum Waiting : uint8_t { W_NONE, W_RUN, W_STEP, W_TICK, W_SELFTEST };

    Commands &cmd;
    Output &out;
    Context context = CTX_ROM;
    Mode mode = KEYS;
    Waiting waiting = W_NONE;
    uint32_t traceBefore = 0;
    uint16_t filePage = 0;
    uint8_t memoryPage = 0;
    Folder uploadFolder = FOLDER_ROMS;
    char name[FILE_NAME_MAX];
    uint8_t nameLength = 0;
    XmodemReceiver xmodem;

    void key(char c);
    void info();
    void keys();
    void configureIO();
    void listFiles(Folder folder);
    void showFiles();
    void loadFile(uint8_t digit);
    void dump();
    void log(uint32_t count);
    void logLine(const TraceEntry &e);
    void registers();
    void networkLine();
    void selftest();
    void problem(CmdStatus status);
    void uploadName(uint8_t byte);
    void uploadXmodem(uint8_t byte);
    void finished();
};

#endif
