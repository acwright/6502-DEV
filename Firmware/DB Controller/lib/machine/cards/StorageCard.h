#ifndef _STORAGE_CARD_H
#define _STORAGE_CARD_H

#include <atomic>
#include "IO.h"

/*                                REGISTERS                           */
/* ------------------------------------------------------------------ */
/* | # |            READ             |             WRITE            | */
/* ------------------------------------------------------------------ */
/* | 0 |                        DATA REGISTER                       | */
/* ------------------------------------------------------------------ */
/* | 1 |       ERROR REGISTER        |        FEATURE REGISTER      | */
/* ------------------------------------------------------------------ */
/* | 2 |                   SECTOR COUNT REGISTER                    | */
/* ------------------------------------------------------------------ */
/* | 3 |                        LBA 0 [0:7]                         | */
/* ------------------------------------------------------------------ */
/* | 4 |                        LBA 1 [8:15]                        | */
/* ------------------------------------------------------------------ */
/* | 5 |                        LBA 2 [16:23]                       | */
/* ------------------------------------------------------------------ */
/* | 6 |                     LBA 3 [24:27 (LSB)]                    | */
/* ------------------------------------------------------------------ */
/* | 7 |      STATUS REGISTER        |        COMMAND REGISTER      | */
/* ------------------------------------------------------------------ */
/*                                                                    */
/* ERROR REGISTER                                                     */
/* | 7   | 6   | 5  | 4    | 3 | 2    | 1 | 0    |                    */
/* | BBK | UNC | X  | IDNF | X | ABRT | X | AMNF |                    */
/* | 0   | 0   | 0  | 0    | 0 | 0    | 0 |  0   |  <- Default Values */
/*                                                                    */
/* BBK  - Bad Block Detected                                          */
/* UNC  - Uncorrectable Error                                         */
/* IDNF - Sector ID Not Found                                         */
/* ABRT - Aborted Command                                             */
/* AMNF - Address Mark Not Found (General Error)                      */
/*                                                                    */
/* LBA 3 REGISTER                                                     */
/* | 7 | 6   | 5 | 4   | 3 | 2 | 1 | 0 |                              */
/* | X | LBA | X | DRV |   LBA[24:27]  |                              */
/* | 1 | 1   | 1 | 0   | 0 | 0 | 0 | 0 |  <- Default Values           */
/*                                                                    */
/* Only True IDE mode with LBA is supported so we ignore bits 4-7     */
/*                                                                    */
/*                                                                    */
/* STATUS REGISTER                                                    */
/* | 7   | 6   | 5   | 4   | 3   | 2    | 1   | 0   |                 */
/* | BSY | RDY | DWF | DSC | DRQ | CORR | IDX | ERR |                 */
/* | 0   | 1   | 0   | 1   | 0   | 0    | 0   |  0  |  <- Default Val */
/*                                                                    */
/* Ready reads $50, RDY and DSC, as a real card does. While the SD    */
/* card is being read or written the status is $80, BSY alone, and   */
/* the other registers are not taken: see StorageRequest below.      */
/*                                                                    */
/* BSY  - Drive Busy                                                  */
/* RDY  - Drive Ready                                                 */
/* DWF  - Drive Write Full                                            */
/* DSC  - Drive Seek Complete                                         */
/* DRQ  - Data Request (Data can be transferred)                      */
/* CORR - Data has been corrected                                     */
/* DSC  - Drive Seek Complete                                         */
/* ERR  - Error occurred                                              */
/*                                                                    */

#define ST_ERR_AMNF       0b00000001
#define ST_ERR_ABRT       0b00000100
#define ST_ERR_IDNF       0b00010000
#define ST_ERR_UNC        0b01000000
#define ST_ERR_BBK        0b10000000

#define ST_STATUS_ERR     0b00000001
#define ST_STATUS_IDX     0b00000010
#define ST_STATUS_CORR    0b00000100
#define ST_STATUS_DRQ     0b00001000
#define ST_STATUS_DSC     0b00010000
#define ST_STATUS_DWF     0b00100000
#define ST_STATUS_RDY     0b01000000
#define ST_STATUS_BSY     0b10000000

#define ST_STORAGE_SIZE   0x10000000    // 256MB (268435456 bytes) - 256 BIOS disk banks
#define ST_SECTOR_SIZE    0x200         // 512 bytes
#define ST_SECTOR_COUNT   0x80000       // 524288 512 byte sectors
#define ST_INIT_BLOCK     0x1000        // 4096 byte block used to initialize the backing file

#define ST_STORAGE_FILE_NAME    "Storage.bin"

// The SD card's work, done by loop() and never inside a bus cycle. The card
// posts a request and shows BSY; loop() sees it, reads or writes the sectors
// (with the hardware layer's files), and marks it done; on its next cycle the
// card takes the answer, clears BSY and raises DRQ, or ERR. Only the card moves
// IDLE to POSTED and DONE to IDLE, and only loop() moves POSTED to DONE, so the
// two sides never write the same field at the same time. While a request is
// out, the card's buffer belongs to loop().
enum StorageOp : uint8_t { ST_OP_READ, ST_OP_WRITE, ST_OP_ERASE };
enum StorageState : uint8_t { ST_REQ_IDLE, ST_REQ_POSTED, ST_REQ_DONE };

struct StorageRequest {
  std::atomic<uint8_t> state{ST_REQ_IDLE};
  uint8_t  op = ST_OP_READ;
  uint32_t sector = 0;      // the first sector
  uint32_t count = 1;       // sectors: 1, but for an erase
  uint8_t *buffer = nullptr;  // 512 bytes, for a read or a write
  bool     ok = false;      // loop()'s answer
};

class StorageCard: public IO {
  private:
    uint8_t buffer[0x200]; // 512 bytes
    uint16_t bufferIndex;
    uint32_t commandDataSize; // up to 256 sectors: a count of 0 is 256
    uint32_t sectorOffset;
    
    uint8_t error;
    uint8_t feature;
    uint8_t sectorCount;
    uint8_t lba0;
    uint8_t lba1;
    uint8_t lba2;
    uint8_t lba3;
    uint8_t status;
    uint8_t command;

    bool isIdentifying;
    bool isTransferring;
    bool isWaiting;           // a request is out, and BSY shows
    bool abandoned;           // a reset came while the request was out

    StorageRequest request;
    std::atomic<bool> mediaPresent{false};
    void post(uint8_t op, uint32_t sector, uint32_t count);
    void answer();

    void executeCommand();
    void fail(uint8_t error);
    uint32_t transferSectors();
    bool isReading();
    bool isWriting();
    uint8_t readBuffer();
    void writeBuffer(uint8_t value);
    uint32_t sectorIndex();
    bool sectorValid();
    void identityText(uint8_t *identity, int word, int words, const char *text);
    void generateIdentity(uint8_t *identity);

  public:
    StorageCard();
    ~StorageCard() {};

    // loop()'s side: whether the SD card is there, and the request to serve.
    void setMediaPresent(bool present) { this->mediaPresent.store(present); }
    StorageRequest &pending() { return this->request; }

    uint8_t read(uint16_t address) override;
    void    write(uint16_t address, uint8_t value) override;
    uint8_t tick(uint32_t cpuFrequency) override;
    void    reset() override;

    bool busy() const { return this->isWaiting; }
};

#endif