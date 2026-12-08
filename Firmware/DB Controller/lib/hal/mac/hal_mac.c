/*
 * hal_mac.c: the hardware layer for devsim and the tests, on the Mac.
 *
 * The SD card is a folder. The clock chip is the Mac's clock plus an offset,
 * which hal_clock_set() moves, or a fixed time a test sets. PSRAM is the heap.
 */
#define _DARWIN_C_SOURCE
#include "../hal.h"
#include "hal_mac.h"

#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <malloc/malloc.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#include <util.h>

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

bool hal_mkdir(const char *path) {
  char full[1200];
  return sd_present && host_path(path, full, sizeof(full)) && (mkdir(full, 0755) == 0 || errno == EEXIST);
}

bool hal_rename(const char *from, const char *to) {
  char a[1200], b[1200];
  return sd_present && host_path(from, a, sizeof(a)) && host_path(to, b, sizeof(b)) && rename(a, b) == 0;
}

struct hal_dir {
  DIR *dir;
  char path[1200];
};

hal_dir_t *hal_dir_open(const char *path) {
  static struct hal_dir one;
  if (!sd_present || one.dir != NULL || !host_path(path, one.path, sizeof(one.path))) return NULL;
  one.dir = opendir(one.path);
  return one.dir ? &one : NULL;
}

bool hal_dir_next(hal_dir_t *dir, char *name, uint32_t size) {
  struct dirent *entry;
  while ((entry = readdir(dir->dir)) != NULL) {
    if (entry->d_name[0] == '.') continue;
    char full[1500];
    struct stat st;
    snprintf(full, sizeof(full), "%s/%s", dir->path, entry->d_name);
    if (stat(full, &st) != 0 || !S_ISREG(st.st_mode)) continue;
    if (strlen(entry->d_name) >= size) continue;
    strcpy(name, entry->d_name);
    return true;
  }
  return false;
}

void hal_dir_close(hal_dir_t *dir) {
  if (dir == NULL || dir->dir == NULL) return;
  closedir(dir->dir);
  dir->dir = NULL;
}

/* The ports: a pseudo-terminal each. The master is ours; we hold the slave
 * open too, so a client closing it never hangs the port up. */
static int port_master[HAL_PORTS] = { -1, -1, -1 };
static int port_slave[HAL_PORTS] = { -1, -1, -1 };
static hal_mac_port_fn hook_in = NULL, hook_out = NULL;

bool hal_mac_open_ports(const char *folder) {
  static const char *names[HAL_PORTS] = { "menu", "console", "agent" };
  mkdir(folder, 0755);
  for (int p = 0; p < HAL_PORTS; p++) {
    char slave_name[128];
    struct termios raw;
    memset(&raw, 0, sizeof(raw));
    cfmakeraw(&raw);
    raw.c_cflag |= CREAD | CLOCAL | CS8;
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    cfsetspeed(&raw, B19200);
    if (openpty(&port_master[p], &port_slave[p], slave_name, &raw, NULL) != 0) return false;
    fcntl(port_master[p], F_SETFL, fcntl(port_master[p], F_GETFL) | O_NONBLOCK);
    char link[1200];
    snprintf(link, sizeof(link), "%s/%s", folder, names[p]);
    unlink(link);
    if (symlink(slave_name, link) != 0) return false;
  }
  return true;
}

void hal_mac_hook_ports(hal_mac_port_fn input, hal_mac_port_fn output) {
  hook_in = input;
  hook_out = output;
}

int32_t hal_port_read(int port, uint8_t *buffer, uint32_t length) {
  if (hook_in) return hook_in(port, buffer, length);
  if (port < 0 || port >= HAL_PORTS || port_master[port] < 0) return 0;
  ssize_t n = read(port_master[port], buffer, length);
  return n > 0 ? (int32_t)n : 0;
}

int32_t hal_port_write(int port, const uint8_t *buffer, uint32_t length) {
  if (hook_out) return hook_out(port, (uint8_t *)buffer, length);
  if (port < 0 || port >= HAL_PORTS || port_master[port] < 0) return (int32_t)length;
  ssize_t n = write(port_master[port], buffer, length);
  return n > 0 ? (int32_t)n : 0;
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
void hal_psram_pads(uint8_t mb[2]) { mb[0] = (uint8_t)(psram_bytes >> 20); mb[1] = 0; }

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

uint32_t hal_heap_used(void) {
  malloc_statistics_t stats;
  malloc_zone_statistics(NULL, &stats);
  return (uint32_t)stats.size_in_use;
}

uint32_t hal_millis(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint32_t)((uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u);
}

uint32_t hal_micros(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint32_t)((uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u);
}

uint32_t hal_cpu_hz(void) { return 600000000u; }
uint32_t hal_bus_hz(void) { return 150000000u; }
bool hal_input_next(uint8_t *kind, uint8_t *value) { (void)kind; (void)value; return false; }
void hal_poll(void) {}
uint8_t hal_buttons(void) { return 0; }

/* The network: a listening socket on 127.0.0.1 and up to HAL_NET_CONNECTIONS
 * accepted ones, every one non-blocking. */
static bool net_begun = false;
static uint32_t net_started = 0, net_delay = 0;
static bool net_renewing = false;
static uint32_t net_renew_at = 0, net_renewed = 0;
static int net_listener = -1;
static uint16_t net_port = 0;
static int net_fd[HAL_NET_CONNECTIONS] = { -1, -1, -1, -1 };

static bool net_stalled = false;

void hal_mac_net_delay(uint32_t ms) { net_delay = ms; }
void hal_mac_net_stall_writes(bool stalled) { net_stalled = stalled; }

int hal_mac_net_open(void) {
  int n = 0;
  for (int c = 0; c < HAL_NET_CONNECTIONS; c++) n += net_fd[c] >= 0;
  return n;
}

bool hal_net_begin(void) {
  signal(SIGPIPE, SIG_IGN);   /* a client gone must never stop devsim */
  net_begun = true;
  net_started = hal_millis();
  return true;
}

void hal_net_poll(void) {}

uint32_t hal_net_address(void) {
  if (!net_begun || hal_millis() - net_started < net_delay) return 0;
  return 0x7F000001u;
}

uint16_t hal_net_listen(uint16_t port) {
  if (net_listener >= 0) return net_port;
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) return 0;
  int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
  setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));   /* and every connection it accepts */
  struct sockaddr_in a;
  memset(&a, 0, sizeof(a));
  a.sin_family = AF_INET;
  a.sin_port = htons(port);
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  socklen_t size = sizeof(a);
  if (bind(fd, (struct sockaddr *)&a, sizeof(a)) != 0 || listen(fd, 16) != 0 ||
      getsockname(fd, (struct sockaddr *)&a, &size) != 0) {
    close(fd);
    return 0;
  }
  fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
  net_listener = fd;
  net_port = ntohs(a.sin_port);
  return net_port;
}

void hal_net_unlisten(void) {
  if (net_listener < 0) return;
  close(net_listener);
  net_listener = -1;
}

int hal_net_accept(void) {
  if (net_listener < 0) return -1;
  int c = 0;
  while (c < HAL_NET_CONNECTIONS && net_fd[c] >= 0) c++;
  if (c == HAL_NET_CONNECTIONS) return -1;   /* the rest wait in the backlog */
  int fd = accept(net_listener, NULL, NULL);
  if (fd < 0) return -1;
  fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
  int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
  setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
  net_fd[c] = fd;
  return c;
}

static bool net_valid(int c) { return c >= 0 && c < HAL_NET_CONNECTIONS && net_fd[c] >= 0; }

int32_t hal_net_read(int c, uint8_t *buffer, uint32_t length) {
  if (!net_valid(c)) return -1;
  ssize_t n = recv(net_fd[c], buffer, length, 0);
  if (n > 0) return (int32_t)n;
  if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return 0;
  return -1;   /* 0: the other end closed; or an error, a reset among them */
}

int32_t hal_net_write(int c, const uint8_t *buffer, uint32_t length) {
  if (!net_valid(c)) return -1;
  if (net_stalled) return 0;
  ssize_t n = send(net_fd[c], buffer, length, 0);
  if (n >= 0) return (int32_t)n;
  if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return 0;
  return -1;
}

void hal_net_shutdown(int c) {
  if (net_valid(c)) shutdown(net_fd[c], SHUT_WR);
}

void hal_net_close(int c) {
  if (!net_valid(c)) return;
  close(net_fd[c]);
  net_fd[c] = -1;
}

/* A renewal is answered as the address came, hal_mac_net_delay's ms after it
 * is asked for, and the address stays. */
bool hal_net_renew(void) {
  if (hal_net_address() == 0) return false;
  net_renewing = true;
  net_renew_at = hal_millis();
  return true;
}

uint32_t hal_net_renewed(void) {
  if (net_renewing && hal_millis() - net_renew_at >= net_delay) {
    net_renewing = false;
    net_renewed++;
  }
  return net_renewed;
}
