/*
 * hal_mac.c: the hardware layer for devsim and the tests, on the Mac.
 *
 * The SD card is a folder. The clock chip is the Mac's clock plus an offset,
 * which hal_clock_set() moves, or a fixed time a test sets. PSRAM is the heap.
 */
#define _DARWIN_C_SOURCE
#include "../hal.h"
#include "hal_mac.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

struct hal_file {
  FILE *stream;
  bool in_use;
};

static char sd_root[1024];
static bool sd_present = false;
static struct hal_file files[HAL_MAX_FILES];
static uint32_t psram_bytes = 8u * 1024u * 1024u;
static uint32_t psram_used = 0;
static int64_t clock_offset = 0;
static uint32_t clock_fixed = 0;

void hal_mac_set_sd(const char *folder) {
  if (folder == NULL) {
    sd_present = false;
    return;
  }
  snprintf(sd_root, sizeof(sd_root), "%s", folder);
  size_t n = strlen(sd_root);
  while (n > 1 && sd_root[n - 1] == '/') sd_root[--n] = 0;
  sd_present = true;
}

void hal_mac_set_psram(uint32_t bytes) { psram_bytes = bytes; }
void hal_mac_fix_clock(uint32_t unix_seconds) { clock_fixed = unix_seconds; clock_offset = 0; }
void hal_mac_advance_clock(uint32_t seconds) { clock_offset += seconds; }

/* The Mac's path for a path on the card, or NULL if it would not fit. */
static const char *host_path(const char *path, char *out, size_t size) {
  int n = snprintf(out, size, "%s%s%s", sd_root, path[0] == '/' ? "" : "/", path);
  return (n > 0 && (size_t)n < size) ? out : NULL;
}

bool hal_sd_present(void) { return sd_present; }

hal_file_t *hal_open(const char *path, int mode) {
  if (!sd_present) return NULL;
  char full[1200];
  if (host_path(path, full, sizeof(full)) == NULL) return NULL;

  struct hal_file *file = NULL;
  for (int i = 0; i < HAL_MAX_FILES; i++) {
    if (!files[i].in_use) { file = &files[i]; break; }
  }
  if (file == NULL) return NULL;

  const char *how = mode == HAL_READ ? "rb" : mode == HAL_UPDATE ? "r+b" : "w+b";
  struct stat st;
  if (mode != HAL_CREATE && (stat(full, &st) != 0 || !S_ISREG(st.st_mode))) return NULL;
  file->stream = fopen(full, how);
  if (file->stream == NULL) return NULL;
  file->in_use = true;
  return file;
}

int32_t hal_read(hal_file_t *file, void *buffer, uint32_t length) {
  size_t got = fread(buffer, 1, length, file->stream);
  return ferror(file->stream) ? -1 : (int32_t)got;
}

int32_t hal_write(hal_file_t *file, const void *buffer, uint32_t length) {
  size_t put = fwrite(buffer, 1, length, file->stream);
  return put == length ? (int32_t)put : -1;
}

bool hal_seek(hal_file_t *file, uint32_t position) {
  return fseeko(file->stream, (off_t)position, SEEK_SET) == 0;
}

uint32_t hal_size(hal_file_t *file) {
  struct stat st;
  fflush(file->stream);
  if (fstat(fileno(file->stream), &st) != 0) return 0;
  return (uint32_t)st.st_size;
}

void hal_close(hal_file_t *file) {
  if (file == NULL) return;
  fclose(file->stream);
  file->stream = NULL;
  file->in_use = false;
}

bool hal_exists(const char *path) {
  char full[1200];
  struct stat st;
  return sd_present && host_path(path, full, sizeof(full)) && stat(full, &st) == 0;
}

bool hal_remove(const char *path) {
  char full[1200];
  return sd_present && host_path(path, full, sizeof(full)) && unlink(full) == 0;
}

bool hal_make_zeroed(const char *path, uint32_t size) {
  char full[1200];
  if (!sd_present || !host_path(path, full, sizeof(full))) return false;
  FILE *f = fopen(full, "wb");
  if (f == NULL) return false;
  bool ok = ftruncate(fileno(f), (off_t)size) == 0;  /* sparse: zeros, and no time */
  fclose(f);
  return ok;
}

uint32_t hal_clock_get(void) {
  int64_t now = clock_fixed ? (int64_t)clock_fixed : (int64_t)time(NULL);
  return (uint32_t)(now + clock_offset);
}

void hal_clock_set(uint32_t unix_seconds) {
  int64_t now = clock_fixed ? (int64_t)clock_fixed : (int64_t)time(NULL);
  clock_offset = (int64_t)unix_seconds - now;
}

uint32_t hal_psram_size(void) { return psram_bytes; }

/* Each allocation carries its size in front, so a free gives it back. */
void *hal_psram_alloc(uint32_t size) {
  if (psram_bytes == 0 || psram_used + size > psram_bytes) return NULL;
  uint64_t *block = malloc(sizeof(uint64_t) + size);
  if (block == NULL) return NULL;
  block[0] = size;
  psram_used += size;
  return block + 1;
}

void hal_psram_free(void *memory) {
  if (memory == NULL) return;
  uint64_t *block = (uint64_t *)memory - 1;
  psram_used -= (uint32_t)block[0];
  free(block);
}

uint32_t hal_millis(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint32_t)((uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u);
}
