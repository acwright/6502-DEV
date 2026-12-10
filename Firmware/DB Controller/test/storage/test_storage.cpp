// The Storage Card stand-in, the CompactFlash model, against what a real card
// does, and its busy handshake with loop().
//
// The reference is the SD controller firmware that answers on the bus as a
// card does (AC6502-COB `Firmware/SCP Controller/core/ata.c` and `identify.c`).
// AC6502-EMULATOR's Storage.ts and the PicoCalc's storage.c follow the same card,
// with the same checks. The checks down to the busy ones are the DB Emulator's
// (each one of the five places AC6502-DEV#1 found the model differing from a
// card, or a fault found with them), run here with loop()'s part played by
// settle(). The busy ones are new: the card shows BSY while loop() has the SD
// card's work, as a real card does while it reads its flash.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../../lib/machine/machine.h"
#include "../../lib/hal/mac/hal_mac.h"

static int checks, failures;

static void check(bool ok, const char *what) {
  checks++;
  if (!ok) { failures++; printf("  FAIL  %s\n", what); }
}

static void checkByte(uint8_t got, uint8_t want, const char *what) {
  checks++;
  if (got != want) { failures++; printf("  FAIL  %s: got $%02X, wanted $%02X\n", what, got, want); }
}

static char sd[] = "/tmp/devcontroller-storage-XXXXXX";
static char imagePath[256];
static Machine *machine;
static StorageCard *card;

// loop()'s part: serve whatever the card has asked for, and let it take the
// answer, until it isn't busy.
static void settle() {
  for (int i = 0; i < 4 && card->busy(); i++) {
    machine->service();
    card->tick(1000000);
  }
}

// A fresh card over an empty Storage.bin, as begin() leaves it
static void fresh() {
  hal_mac_set_sd(sd);
  unlink(imagePath);
  delete machine;
  machine = new Machine();
  machine->begin();
  machine->powerOn(1765000000u);
  machine->service();
  card = &machine->storage;
}

static void command(uint32_t lba, uint8_t count, uint8_t cmd) {
  card->write(2, count);
  card->write(3, (uint8_t) lba);
  card->write(4, (uint8_t) (lba >> 8));
  card->write(5, (uint8_t) (lba >> 16));
  card->write(6, (uint8_t) (0xE0 | ((lba >> 24) & 0x0F)));
  card->write(7, cmd);
}

// The status once loop() has done what was asked; rawStatus() is the status now.
static uint8_t status() { settle(); return card->read(7); }
static uint8_t rawStatus() { return card->read(7); }

static uint8_t image(uint32_t sector, uint32_t offset) {
  uint8_t value = 0;
  int fd = open(imagePath, O_RDONLY);
  if (pread(fd, &value, 1, (off_t) sector * 512 + offset) != 1) value = 0xEE;
  close(fd);
  return value;
}

static void poke(uint32_t sector, uint32_t offset, uint8_t value) {
  int fd = open(imagePath, O_WRONLY);
  if (pwrite(fd, &value, 1, (off_t) sector * 512 + offset) != 1) printf("  poke failed\n");
  close(fd);
}

static off_t imageSize() {
  struct stat st;
  return stat(imagePath, &st) == 0 ? st.st_size : -1;
}

// ---------------------------------------------------------------------

static void identifyIsLaidOutAsACardSendsIt() {
  fresh();
  card->write(7, 0xEC);
  uint8_t id[512];
  for (int i = 0; i < 512; i++) id[i] = card->read(0);

  checkByte(id[0], 0x8A, "IDENTIFY word 0, low byte ($848A)");
  checkByte(id[1], 0x84, "IDENTIFY word 0, high byte ($848A)");

  // A driver swaps each word of a string back
  struct { int from, words; const char *want, *what; } strings[] = {
    {10, 10, "ACWD6502EMUCF1010101", "serial number, words 10-19"},
    {23, 4, "1.0     ", "firmware revision, words 23-26"},
    {27, 20, "ACWD6502EMUCF                           ", "model, words 27-46"},
  };
  for (auto &s : strings) {
    char text[41];
    int n = s.words * 2;
    for (int i = 0; i < n; i++) text[i] = (char) id[s.from * 2 + (i ^ 1)];
    text[n] = 0;
    if (strcmp(text, s.want) != 0) printf("        got \"%s\"\n", text);
    check(strcmp(text, s.want) == 0, s.what);
  }
  checkByte(id[20], 'C', "the pair \"AC\" is sent C first");
  checkByte(id[21], 'A', "the pair \"AC\" is sent A second");

  uint32_t w7 = id[14] | id[15] << 8, w8 = id[16] | id[17] << 8;
  check((w7 << 16 | w8) == ST_SECTOR_COUNT, "words 7-8, sectors per card, high word first");
  uint32_t w60 = id[120] | id[121] << 8, w61 = id[122] | id[123] << 8;
  check((w61 << 16 | w60) == ST_SECTOR_COUNT, "words 60-61, LBA sectors, low word first");
}

static void readyReadsRdyAndDsc() {
  fresh();
  checkByte(status(), 0x50, "status when ready");
  card->write(7, 0xEF);
  checkByte(status(), 0x50, "status after SET FEATURES");
  card->write(7, 0xFF);
  checkByte(status(), 0x51, "status after an unknown command: DSC kept");
  card->reset();
  checkByte(status(), 0x50, "status after a reset");
}

static void aCountOf0Moves256Sectors() {
  fresh();
  for (uint32_t s = 0; s < 257; s++) { poke(s, 0, (uint8_t) s); poke(s, 1, (uint8_t) (s >> 8)); }
  command(0, 0, 0x20);
  int moved = 0, wrong = 0;
  while ((status() & 0x08) && moved < 300) {
    uint8_t lo = card->read(0), hi = card->read(0);
    if ((lo | hi << 8) != moved) wrong++;
    for (int i = 2; i < 512; i++) card->read(0);
    moved++;
  }
  check(moved == 256, "a read with a count of 0 moves 256 sectors");
  check(wrong == 0, "each sector of the 256 is the right one");

  command(0, 0, 0x30);
  moved = 0;
  while ((status() & 0x08) && moved < 300) {
    for (int i = 0; i < 512; i++) card->write(0, 0xA5);
    moved++;
  }
  check(moved == 256, "a write with a count of 0 takes 256 sectors");
  checkByte(image(255, 511), 0xA5, "the 256th sector written");
  checkByte(image(256, 1), 0x01, "and not the 257th");
}

static void aCommandMidTransferEndsIt() {
  fresh();
  poke(0, 0, 0x11);
  poke(0, 1, 0x22);
  command(0, 1, 0x20);
  settle();
  checkByte(card->read(0), 0x11, "the read's first byte");
  card->write(7, 0x20);
  checkByte(status(), 0x51, "a command mid-read: ERR, DRQ clear");
  checkByte(card->read(1), 0x04, "a command mid-read: ABRT");
  checkByte(card->read(0), 0x00, "the old read moves no more bytes");
  card->write(7, 0x20);
  checkByte(status(), 0x58, "the next command starts afresh");
  checkByte(card->read(0), 0x11, "from the first byte");

  fresh();
  command(3, 1, 0x30);
  for (int i = 0; i < 100; i++) card->write(0, 0x77);
  card->write(7, 0xEC);
  checkByte(status(), 0x51, "a command mid-write: ERR, DRQ clear");
  for (int i = 0; i < 512; i++) card->write(0, 0x77);
  checkByte(image(3, 0), 0x00, "the old write puts nothing on the card");

  fresh();
  card->write(7, 0xEC);
  card->read(0);
  card->write(7, 0xEF);
  checkByte(status(), 0x51, "a command mid-IDENTIFY: ERR, DRQ clear");
  checkByte(card->read(0), 0x00, "the old IDENTIFY moves no more bytes");
}

static void theDataRegisterIsIgnoredOutsideATransfer() {
  fresh();
  for (int i = 0; i < 512; i++) card->write(0, 0x99);
  checkByte(image(0, 0), 0x00, "512 data writes with no command put nothing on the card");
}

static void eraseErasesCountSectors() {
  fresh();
  for (uint32_t s = 0; s < 300; s++) poke(s, 0, 0xEE);
  command(10, 3, 0xC0);
  checkByte(status(), 0x50, "erase of 3: no error");
  checkByte(image(9, 0), 0xEE, "erase leaves the sector before");
  checkByte(image(10, 0), 0x00, "erase clears the first");
  checkByte(image(12, 0), 0x00, "erase clears the third");
  checkByte(image(13, 0), 0xEE, "erase leaves the sector after");
  command(20, 0, 0xC0);
  settle();
  checkByte(image(275, 0), 0x00, "erase of 0 clears 256 sectors");
  checkByte(image(276, 0), 0xEE, "and not the 257th");
}

static void aTransferStopsAtTheEndOfTheCard() {
  const uint32_t last = ST_SECTOR_COUNT - 1;
  fresh();
  command(last, 2, 0x20);
  settle();
  for (int i = 0; i < 512; i++) card->read(0);
  checkByte(status() & 0x09, 0x01, "a read past the end: ERR, DRQ clear");
  checkByte(card->read(1), 0x14, "a read past the end: ABRT and IDNF");

  command(last, 2, 0x30);
  for (int i = 0; i < 1024; i++) { card->write(0, 0x55); if (i == 511) settle(); }
  checkByte(status() & 0x09, 0x01, "a write past the end: ERR, DRQ clear");
  checkByte(image(last, 511), 0x55, "the last sector is written");
  check(imageSize() == (off_t) ST_STORAGE_SIZE, "and nothing past it");

  command(last, 2, 0xC0);
  checkByte(status() & 0x01, 0x01, "an erase past the end: ERR");
  checkByte(image(last, 0), 0x00, "the last sector is erased");
}

static void noMediaIsAGeneralError() {
  fresh();
  hal_mac_set_sd(NULL);
  machine->service();
  command(0, 1, 0x20);
  checkByte(status() & 0x09, 0x01, "no SD card: ERR, DRQ clear");
  checkByte(card->read(1), 0x01, "no SD card: AMNF");
  hal_mac_set_sd(sd);
}

// ---------------------------------------------------------------------
// Busy: what the 6502 sees while loop() has the SD card's work

static void aReadIsBusyUntilLoopHasTheSector() {
  fresh();
  poke(5, 0, 0x42);
  command(5, 1, 0x20);
  checkByte(rawStatus(), 0x80, "a read: BSY alone until loop() has read the sector");
  checkByte(card->read(1), 0x80, "while busy, the error register reads as status");
  checkByte(card->read(0), 0x80, "while busy, the data register reads as status");
  card->write(3, 0x99);
  card->tick(1000000);
  checkByte(rawStatus(), 0x80, "still busy: the card doesn't answer itself");
  machine->service();
  checkByte(rawStatus(), 0x80, "loop() has answered, but the card takes it on its next cycle");
  card->tick(1000000);
  checkByte(rawStatus(), 0x58, "then RDY, DSC and DRQ");
  checkByte(card->read(3), 0x05, "a register write while busy was ignored");
  checkByte(card->read(0), 0x42, "and the sector's first byte is there");
}

static void eachSectorOfARunIsBusyInTurn() {
  fresh();
  poke(7, 0, 0x07);
  poke(8, 0, 0x08);
  command(7, 2, 0x20);
  settle();
  checkByte(card->read(0), 0x07, "the first sector");
  for (int i = 1; i < 512; i++) card->read(0);
  checkByte(rawStatus(), 0x80, "between sectors: BSY while loop() reads the next");
  checkByte(status(), 0x58, "then DRQ for the second");
  checkByte(card->read(0), 0x08, "the second sector");
  for (int i = 1; i < 512; i++) card->read(0);
  checkByte(status(), 0x50, "the end of the run: ready, DRQ clear");
}

static void aWriteReachesTheCardWhenLoopHasIt() {
  fresh();
  command(9, 2, 0x30);
  checkByte(rawStatus(), 0x58, "a write asks for data at once: no SD card needed yet");
  for (int i = 0; i < 512; i++) card->write(0, 0x33);
  checkByte(rawStatus(), 0x80, "the sector is whole: BSY while loop() writes it");
  checkByte(image(9, 0), 0x00, "not on the card before loop() has it");
  settle();
  checkByte(image(9, 511), 0x33, "on the card after");
  checkByte(rawStatus(), 0x58, "DRQ for the second sector");
  for (int i = 0; i < 512; i++) card->write(0, 0x44);
  checkByte(status(), 0x50, "the end of the run: ready, DRQ clear");
  checkByte(image(10, 0), 0x44, "the second sector on the card");
}

static void anEraseIsBusyUntilDone() {
  fresh();
  poke(30, 0, 0xEE);
  command(30, 1, 0xC0);
  checkByte(rawStatus(), 0x80, "an erase: BSY until loop() has done it");
  checkByte(image(30, 0), 0xEE, "not erased yet");
  checkByte(status(), 0x50, "then ready");
  checkByte(image(30, 0), 0x00, "erased");
}

static void aResetWhileBusyWaitsAndDropsTheAnswer() {
  fresh();
  poke(2, 0, 0x22);
  command(2, 1, 0x20);
  card->reset();
  checkByte(rawStatus(), 0x80, "a reset while loop() has the request: still BSY");
  settle();
  checkByte(rawStatus(), 0x50, "then ready, with nothing to transfer");
  checkByte(card->read(0), 0x00, "the dropped read moves no bytes");
  command(2, 1, 0x20);
  checkByte(status(), 0x58, "the next command works");
  checkByte(card->read(0), 0x22, "and reads the sector");
}

static void theSdCardGoingAwayFailsTheRequest() {
  fresh();
  command(4, 1, 0x20);
  hal_mac_set_sd(NULL);
  settle();
  checkByte(rawStatus() & 0x89, 0x01, "the SD card gone mid-request: ERR, not BSY, not DRQ");
  checkByte(card->read(1), 0x01, "AMNF");
  hal_mac_set_sd(sd);
}

int main() {
  if (!mkdtemp(sd)) { perror("mkdtemp"); return 1; }
  snprintf(imagePath, sizeof(imagePath), "%s/Storage.bin", sd);

  identifyIsLaidOutAsACardSendsIt();
  readyReadsRdyAndDsc();
  aCountOf0Moves256Sectors();
  aCommandMidTransferEndsIt();
  theDataRegisterIsIgnoredOutsideATransfer();
  eraseErasesCountSectors();
  aTransferStopsAtTheEndOfTheCard();
  noMediaIsAGeneralError();

  aReadIsBusyUntilLoopHasTheSector();
  eachSectorOfARunIsBusyInTurn();
  aWriteReachesTheCardWhenLoopHasIt();
  anEraseIsBusyUntilDone();
  aResetWhileBusyWaitsAndDropsTheAnswer();
  theSdCardGoingAwayFailsTheRequest();

  printf("storage: %d checks, %d failed\n", checks, failures);
  delete machine;
  char rm[300];
  snprintf(rm, sizeof(rm), "rm -rf '%s'", sd);
  if (system(rm) != 0) printf("couldn't remove %s\n", sd);
  return failures ? 1 : 0;
}
