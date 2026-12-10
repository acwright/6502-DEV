#ifndef _CART_H
#define _CART_H

#include <stdint.h>
#include <string.h>

// The cartridge port's origin: a flat image is indexed from here.
#define CART_START 0x8000UL

// The longest path a cart may have on the SD card.
#define CART_PATH_MAX 128

// A cartridge in the slot: the 32 KB ROM cart this firmware has always taken,
// and the banked Flash Cart.
//
// The contract is AC6502-VCS `PLAN.md` §§1-3, which is the normative copy: three
// emulators and one programmer have to agree bit for bit, so the rules live in
// that plan rather than in any one implementation. The section markers below
// cite it.

// The five lengths an image may legally be (§1). The mapper is decided by the
// file's size and never by its name — the name is for whoever is reading `ls`.
#define CART_SIZE_FLAT 0x8000UL
#define CART_SIZE_128K 0x20000UL
#define CART_SIZE_256K 0x40000UL
#define CART_SIZE_512K 0x80000UL
#define CART_SIZE_1M   0x100000UL

// The switchable window, $C000-$DFFF, and the fixed region above it, which is
// always the primary chip's last 8 KB whatever the bank register holds.
#define CART_BANK_SIZE   0x2000UL
#define CART_WINDOW_BASE 0xC000UL
#define CART_FIXED_BASE  0xE000UL

// The SST39SF0x0's erase unit, and so the granularity of everything that
// tracks what a cartridge has written to itself.
#define CART_SECTOR_SIZE 0x1000UL

// At and above this an image goes to PSRAM rather than to the default heap.
// The Teensy 4.1's OCRAM takes 256 KB without complaint; half a megabyte is
// where that stops being true.
#define CART_PSRAM_FROM CART_SIZE_512K

// Why a load failed, so the library stays silent and main.cpp does the talking
// — as every other class in lib/6502 does.
enum CartStatus : uint8_t {
  CART_OK,
  CART_ERR_OPEN,   // the file is not there, or the SD card is not
  CART_ERR_SIZE,   // not one of the five lengths of §1
  CART_ERR_MEMORY, // the allocation failed
  CART_ERR_PSRAM,  // a 512 KB or 1 MB image on a board with no PSRAM fitted
  CART_ERR_READ    // the file ended early, or the SD card went away mid-read
};

// Where a chip's JEDEC unlock sequence has got to (§3). Each chip has its own:
// the sequence is addressed through /CE and B6 picks the chip, so programming
// U2 does not disturb U1.
enum CartSeq : uint8_t {
  CART_SEQ_IDLE,
  CART_SEQ_UNLOCK1, // 5555<-AA seen
  CART_SEQ_UNLOCK2, // 2AAA<-55 seen
  CART_SEQ_PROGRAM, // 5555<-A0 seen; the next write is the byte
  CART_SEQ_ERASE1,  // 5555<-80 seen
  CART_SEQ_ERASE2,  // 5555<-AA seen again
  CART_SEQ_ERASE3   // 2AAA<-55 seen again; the next write picks chip or sector
};

// What was found beside the .crt when it was loaded (§4).
enum CartSaveStatus : uint8_t {
  CART_SAVE_NONE,     // no sidecar, which is the ordinary case
  CART_SAVE_APPLIED,  // its sectors are laid over the image
  CART_SAVE_MISMATCH, // it belongs to a different build of this cart
  CART_SAVE_BAD       // it is not a .sav
};

// One sentence for each of the above, in the register the serial menu prints in.
const char *cartStatusMessage(CartStatus status);
const char *cartSaveMessage(CartSaveStatus status);

// "32K", "128K", "256K", "512K", "1M" — §1's table — or NULL for a length that
// is not a cartridge at all.
const char *cartTarget(uint32_t size);

class Cart {
  private:
    uint8_t *data = nullptr;
    uint32_t imageSize = 0;
    bool inPsram = false;
    bool nameDisagrees = false;

    // §2's derived constants. All zero while the slot holds a flat cart, which
    // has no mapper at all.
    bool isBanked = false;
    uint8_t chips = 0;
    uint32_t chipSize = 0;
    uint8_t bankMask = 0;

    // The latched bank register: write-only, 8 bits, at any address in
    // $E000-$FFFF. Bit 7 is latched and goes nowhere, which is why the decoded
    // halves are kept beside it rather than re-derived on every access.
    uint8_t bankReg = 0;
    uint8_t selChip = 0;
    uint8_t selBank = 0;

    // The whole design, in two arrays.
    //
    // A banked cart *executes from the cart*: every opcode fetch in
    // $C000-$FFFF is a cart read, and on a 512 KB or 1 MB image the bytes are
    // in PSRAM, which is a great deal slower than internal RAM. Serving fetches
    // out of PSRAM would slow the emulated CPU down across the board, and the
    // slowdown would be blamed on banking rather than on where the bytes live.
    //
    // So the two 8 KB regions the CPU can actually see are held in internal
    // RAM. A read is then two branches and an array index with no PSRAM access
    // at all; a bank change costs one 8 KB copy, and happens far less often
    // than a fetch. 16 KB against the Teensy 4.1's 512 KB of OCRAM is not a
    // constraint.
    uint8_t fixedWindow[CART_BANK_SIZE];
    uint8_t bankWindow[CART_BANK_SIZE];

    // One JEDEC state machine per chip (§3), and the software ID the part
    // answers with, derived from CHIP_SIZE so that `id` here and `id` over the
    // Flash Helper return the same pair.
    uint8_t seq[2] = { CART_SEQ_IDLE, CART_SEQ_IDLE };
    bool idMode[2] = { false, false };
    uint8_t deviceId = 0;

    // Which 4 KB sectors the cartridge has written to itself since it was
    // loaded — one bit each, 256 of them at 1 MB. This is the difference
    // between the .crt on the SD card and what the machine is running, and it
    // is what a .sav sidecar is made of.
    uint8_t dirtyBits[CART_SIZE_1M / CART_SECTOR_SIZE / 8];

    void release();
    bool allocate(uint32_t size);
    void refillFixed();
    void refillWindow();
    void fillId(uint8_t *window);
    void latchBank(uint8_t value);
    void command(uint8_t chip, uint32_t at, uint8_t value);
    void program(uint8_t chip, uint32_t at, uint8_t value);
    void eraseSector(uint8_t chip, uint32_t at);
    void eraseChip(uint8_t chip);
    void cacheStore(uint8_t chip, uint32_t at, uint8_t value);
    void markDirty(uint32_t sector);
    bool sectorDirty(uint32_t sector) const;
    uint32_t sectorCount() const;
    CartSaveStatus applySave();

    // The .crt this cart came from and the <stem>.sav beside it. The .crt is
    // opened read-only and nothing in this firmware ever opens one for writing.
    char imagePath[CART_PATH_MAX] = "";
    char sidecarPath[CART_PATH_MAX] = "";

    // CRC-32 of the image as it was **loaded**, not as it now stands. It is the
    // cart's identity and it does not move when the cartridge programs itself:
    // it is what a .sav header carries, so taking it from the current contents
    // would make a cart stop matching its own saves the moment it wrote one.
    uint32_t imageCrc = 0;

    CartSaveStatus saveStatus = CART_SAVE_NONE;

  public:
    Cart();
    ~Cart();

    // The .crt's path on the SD card, or "" with the slot empty.
    const char *path() const { return imagePath; }

    // Reads an image off the SD card, sizing the allocation from the file's own
    // length. Replaces the byte-at-a-time loader, which could only be right for
    // one length and silently overran the buffer for any other.
    CartStatus load(const char *path);

    // Empties the slot and gives the image's memory back. The caller clears
    // `cartLoaded` first — the bus must stop asking before the bytes go away.
    void unload();

    // RESB: the bank register clears to 0 and both chips go back to read mode.
    // Flash contents are untouched. The one place where forgetting produces a
    // cart that boots the first time and not the second — the register's /MR is
    // on RESB, so a warm reset clears it too.
    void reset();

    // Both take a **CPU** address, $8000-$FFFF. The cart does its own
    // translation, which is what keeps main.cpp from having to know whether it
    // is holding a flat image or a banked one.
    uint8_t read(uint32_t addr);
    void write(uint32_t addr, uint8_t value);

    // Writes the dirty sectors to <stem>.sav beside the .crt, in the container
    // of AC6502-VCS PLAN.md §4, so a save can be carried to the desktop emulator
    // or merged onto a real chip with `6502-flash merge`. Returns false if the
    // file could not be written; a cart with nothing dirty writes nothing and
    // returns true.
    bool saveDirty();

    // True when the cartridge has written to itself since it was loaded — which
    // includes sectors that came back out of a sidecar, since those are still a
    // difference from the .crt on the card.
    bool dirty() const;

    // What was beside the .crt when this cart was loaded.
    CartSaveStatus save() const { return saveStatus; }

    uint32_t size() const { return imageSize; }
    uint8_t bank() const { return bankReg; }
    bool banked() const { return isBanked; }

    // Rule 3: the name must agree with the size, and a disagreement is a
    // warning, not an error. `Foo-512K.crt` that is 262,144 bytes long loads as
    // a 256K cart and says so.
    bool nameMismatch() const { return nameDisagrees; }
};

#endif
