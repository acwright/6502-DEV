/*
 * Control.h: what the command layer and its three faces (the menu, the agent
 * port and the network) share: the answers a command gives, the clock's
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
  CMD_NO_NETWORK,       // this build has no network
  CMD_NO_ADDRESS,       // the network is off, or has no address yet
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

// The network, as the faces show it: lib/net keeps it up to date.
struct NetState {
  uint16_t port = 0;        // listened on, when on
  uint32_t address = 0;     // IPv4 as 0xaabbccdd; 0 while there is none
  bool listening = false;
  uint32_t answered = 0;    // requests answered, commands and refusals
  uint32_t refused = 0;     // of those, refused with an HTTP error
  uint32_t dropped = 0;     // connections dropped: too slow, or gone before the answer
  uint32_t renewals = 0;    // DHCP renewals sent (`network renew`)
  uint32_t renewed = 0;     // renewals the DHCP server answered: those, and its own at half the lease
};
// "192.168.1.5"
const char *addressText(uint32_t address, char *buffer, unsigned size);

// The SD card's folders the menu lists.
enum Folder : uint8_t { FOLDER_ROMS, FOLDER_CARTS, FOLDER_PROGRAMS, FOLDERS };
extern const char *const FOLDER_PATH[FOLDERS];     // "/ROMs"

#endif
