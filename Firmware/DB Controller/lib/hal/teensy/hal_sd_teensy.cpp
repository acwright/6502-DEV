// hal_sd_teensy.cpp: the SD card half of hal.h on the Teensy 4.1 (files and
// folders), apart from the rest of hal_teensy.cpp so the core build's SD rung
// (core/core.h) uses exactly the release's code and nothing else of it.
// Called from loop() and setup(), never from a batch.
#include <Arduino.h>
#include <SD.h>
#include <string.h>

#include "../hal.h"
#include "hal_teensy.h"

//
// The SD card: SdFat through Teensy's SD, on the built-in socket (SDIO).
//

struct hal_file {
  FsFile file;
  bool inUse = false;
};
static hal_file files[HAL_MAX_FILES];
static bool sdBegun = false, sdPresent = false;
static uint32_t sdCheckedAt = 0;

void hal_teensy_sd_begin() {
  sdBegun = SD.begin(BUILTIN_SDCARD);
  sdPresent = sdBegun && SD.mediaPresent();
  sdCheckedAt = millis();
}

// Where a card put in while running is started, inside loop() (each of
// SdFat's steps can take up to 1 s): empty, but a build with a watchdog
// lengthens it here (core/guard.cpp).
__attribute__((weak)) void halSdSlowBegin() {}
__attribute__((weak)) void halSdSlowEnd() {}

// Asking the card costs a command, so the answer is kept for half a second,
// and it isn't asked while a file is open: on the Teensy 4.1 mediaPresent() is
// a SEND_STATUS (CMD13) with no sync before it, and SdFat streams a file's
// sectors as one open multi-block write, which a status command in its middle
// broke (found on the bench, 2026-12-08: every long upload failed part way, at a
// different place each time; the Storage Card, which closes Storage.bin after
// each sector, never did). A card taken out meanwhile fails the file's next
// read or write instead.
static bool anyFileOpen() {
  for (const auto &f : files) if (f.inUse) return true;
  return false;
}

bool hal_sd_present(void) {
  if (millis() - sdCheckedAt >= 500 && !anyFileOpen()) {
    const bool wasAbsent = !sdPresent;
    if (wasAbsent) halSdSlowBegin();
    sdCheckedAt = millis();
    sdPresent = SD.mediaPresent();
    if (wasAbsent) halSdSlowEnd();
  }
  return sdPresent;
}

hal_file_t *hal_open(const char *path, int mode) {
  if (!hal_sd_present()) return nullptr;
  hal_file *f = nullptr;
  for (auto &candidate : files) {
    if (!candidate.inUse) { f = &candidate; break; }
  }
  if (f == nullptr) return nullptr;
  const oflag_t flags = mode == HAL_READ ? O_RDONLY : mode == HAL_UPDATE ? O_RDWR : (O_RDWR | O_CREAT | O_TRUNC);
  if (mode != HAL_CREATE && !SD.sdfs.exists(path)) return nullptr;
  f->file = SD.sdfs.open(path, flags);
  if (!f->file || f->file.isDirectory()) {
    if (f->file) f->file.close();
    return nullptr;
  }
  f->inUse = true;
  return f;
}

int32_t hal_read(hal_file_t *file, void *buffer, uint32_t length) {
  const int n = file->file.read(buffer, length);
  return n < 0 ? -1 : (int32_t)n;
}

int32_t hal_write(hal_file_t *file, const void *buffer, uint32_t length) {
  return file->file.write(buffer, length) == length ? (int32_t)length : -1;
}

bool hal_seek(hal_file_t *file, uint32_t position) { return file->file.seekSet(position); }
uint32_t hal_size(hal_file_t *file) { return (uint32_t)file->file.fileSize(); }

void hal_close(hal_file_t *file) {
  if (file == nullptr) return;
  file->file.close();
  file->inUse = false;
}

bool hal_exists(const char *path) { return hal_sd_present() && SD.sdfs.exists(path); }
bool hal_remove(const char *path) { return hal_sd_present() && SD.sdfs.remove(path); }

// The Storage Card's image: written with zeros, 32 KB at a time, as the DB
// Emulator always made it. About half a minute for 256 MB, once.
bool hal_make_zeroed(const char *path, uint32_t size) {
  if (!hal_sd_present()) return false;
  FsFile f = SD.sdfs.open(path, O_RDWR | O_CREAT | O_TRUNC);
  if (!f) return false;
  static uint8_t zeros[32768] DMAMEM;
  memset(zeros, 0, sizeof(zeros));
  f.preAllocate(size);
  bool ok = true;
  for (uint32_t done = 0; ok && done < size; done += sizeof(zeros)) {
    const uint32_t n = size - done < sizeof(zeros) ? size - done : sizeof(zeros);
    ok = f.write(zeros, n) == n;
  }
  f.close();
  if (!ok) SD.sdfs.remove(path);
  return ok;
}

bool hal_mkdir(const char *path) { return hal_sd_present() && (SD.sdfs.exists(path) || SD.sdfs.mkdir(path)); }

bool hal_rename(const char *from, const char *to) {
  if (!hal_sd_present()) return false;
  if (SD.sdfs.exists(to)) SD.sdfs.remove(to);
  return SD.sdfs.rename(from, to);
}

struct hal_dir {
  FsFile dir;
  bool open = false;
};
static hal_dir oneDir;

hal_dir_t *hal_dir_open(const char *path) {
  if (!hal_sd_present() || oneDir.open) return nullptr;
  oneDir.dir = SD.sdfs.open(path, O_RDONLY);
  if (!oneDir.dir || !oneDir.dir.isDirectory()) {
    if (oneDir.dir) oneDir.dir.close();
    return nullptr;
  }
  oneDir.open = true;
  return &oneDir;
}

bool hal_dir_next(hal_dir_t *dir, char *name, uint32_t size) {
  FsFile entry;
  while (entry.openNext(&dir->dir, O_RDONLY)) {
    char found[256];
    const size_t n = entry.getName(found, sizeof(found));
    const bool file = !entry.isDirectory();
    entry.close();
    if (!file || n == 0 || found[0] == '.' || n >= size) continue;
    memcpy(name, found, n + 1);
    return true;
  }
  return false;
}

void hal_dir_close(hal_dir_t *dir) {
  if (dir == nullptr || !dir->open) return;
  dir->dir.close();
  dir->open = false;
}
