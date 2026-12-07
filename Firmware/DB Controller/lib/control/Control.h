/*
 * Control.h: what the command layer and its three faces (the menu, the agent
 * port and, later, the network) share: the answers a command gives, the clock's
 * speeds, and the names of the switches and folders.
 */
#ifndef _CONTROL_H
#define _CONTROL_H

#include <stdint.h>

#define DBC_VERSION "1.0.0"

// What a command says back. Each has a word for the agent port and a sentence
// for the menu.
enum CmdStatus : uint8_t {
  CMD_OK,
  CMD_RUNNING,          // the clock must be stopped first
  CMD_NO_SD,            // no SD card
  CMD_NOT_FOUND,        // no such file
  CMD_BAD,              // a command or value not understood
  CMD_NO_CART,          // no cart loaded
  CMD_NOTHING_TO_SAVE,  // the cart has written nothing to itself
  CMD_FAILED,           // the SD card wouldn't read or write it
  CMD_CART,             // the cart wouldn't load: Commands::cartStatus() says why
  CMD_UPLOAD,           // an upload went wrong: Commands::uploadProblem() says how
  CMD_BUSY,             // still doing the last one (a step, or a change of clock)
};
const char *cmdWord(CmdStatus status);
const char *cmdSentence(CmdStatus status);

// PHI2's speeds, 1 Hz to 1 MHz in steps of 1, 2 and 5. Each divides the
// Teensy's 600 MHz exactly.
#define FREQUENCIES 19
extern const uint32_t FREQUENCY[FREQUENCIES];
int frequencyIndex(uint32_t hertz);                 // -1 if not one of them
const char *frequencyLabel(uint32_t hertz, char *buffer, unsigned size);   // "500 kHz"

// What can be switched between the stand-in (internal) and the bus.
enum Switch : uint8_t { SW_RAM, SW_ROM, SW_RAMCARD, SW_RTC, SW_STORAGE, SW_SERIAL, SW_GPIO, SWITCHES };
extern const char *const SWITCH_WORD[SWITCHES];    // "ramcard": for the agent port and the settings
extern const char *const SWITCH_NAME[SWITCHES];    // "RAM Card": for people
int switchFromWord(const char *word);              // -1 if none

// The SD card's folders the menu lists.
enum Folder : uint8_t { FOLDER_ROMS, FOLDER_CARTS, FOLDER_PROGRAMS, FOLDERS };
extern const char *const FOLDER_PATH[FOLDERS];     // "/ROMs"

#endif
