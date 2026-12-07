/*
 * The network's request parser (lib/net/http.c), on its own: good requests,
 * each refused one with its status, every request cut off at every byte, and
 * random and mangled input, checked against what the parser promises. Built
 * with the address and undefined-behaviour sanitizers by run.sh.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../lib/net/http.h"

static long failures = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

/* The promises, after any byte: buffers within bounds, and DONE only for a
 * request the server answers. */
static void invariants(const http_request_t *r, int result, const char *what) {
  CHECK(r->line_length <= HTTP_LINE_MAX && r->body_length <= HTTP_BODY_MAX && r->body_length <= r->content_length + 0u,
        "%s: past a buffer", what);
  CHECK(r->head_bytes <= HTTP_HEADERS_MAX + 1, "%s: read more head than allowed", what);
  if (result == HTTP_DONE && r->method == HTTP_GET) {
    CHECK(r->root && !r->chunked && r->content_length == 0 && r->body_length == 0, "%s: DONE for a GET that should be refused", what);
  } else if (result == HTTP_DONE) {
    CHECK(r->method == HTTP_POST && r->root && r->has_length && !r->chunked && r->body_length == r->content_length &&
          r->content_length <= HTTP_BODY_MAX, "%s: DONE for a request that should be refused", what);
  }
  CHECK(strlen(r->etag) <= HTTP_ETAG_MAX, "%s: past the ETag's buffer", what);
  if (result == HTTP_FAIL) CHECK(r->status >= 400 && r->status <= 505 && r->why != NULL, "%s: FAIL without a status", what);
}

/* Feeds the whole of `text`; the result of the last byte. Checks that nothing
 * ended before the last byte if `whole` says the request ends there. */
static int feedAll(http_request_t *r, const char *text, size_t n, const char *what, int *endedAt) {
  http_begin(r);
  int result = HTTP_MORE;
  *endedAt = -1;
  for (size_t i = 0; i < n; i++) {
    const int was = result;
    result = http_feed(r, (uint8_t)text[i]);
    invariants(r, result, what);
    if (was != HTTP_MORE) CHECK(result == was, "%s: a byte after the end changed the result", what);
    if (result != HTTP_MORE && *endedAt < 0) *endedAt = (int)i;
  }
  return result;
}

struct good { const char *request; const char *command; bool expect; };

static void testGood(void) {
  static char longBody[2000], longHeader[600];
  memset(longBody, 0, sizeof(longBody));
  snprintf(longBody, sizeof(longBody), "POST / HTTP/1.1\r\nContent-Length: %d\r\n\r\n", HTTP_BODY_MAX);
  size_t at = strlen(longBody);
  memcpy(longBody + at, "read", 4);
  memset(longBody + at + 4, ' ', HTTP_BODY_MAX - 4);
  snprintf(longHeader, sizeof(longHeader), "POST / HTTP/1.1\r\nX-Long: %0500d\r\nContent-Length: 4\r\n\r\ninfo", 7);

  const struct good cases[] = {
    { "POST / HTTP/1.1\r\nHost: dev\r\nContent-Length: 4\r\n\r\ninfo", "info", false },
    { "POST / HTTP/1.1\nContent-Length: 4\n\ninfo", "info", false },
    { "POST / HTTP/1.0\r\nContent-Length: 4\r\n\r\ninfo", "info", false },
    { "POST / HTTP/1.1\r\ncontent-length:4\r\n\r\ninfo", "info", false },
    { "POST / HTTP/1.1\r\nContent-Length: \t 4 \t\r\n\r\ninfo", "info", false },
    { "POST / HTTP/1.1\r\nContent-Length: 4\r\nContent-Length: 4\r\n\r\ninfo", "info", false },
    { "POST http://6502.local/ HTTP/1.1\r\nContent-Length: 4\r\n\r\ninfo", "info", false },
    { "POST http://6502.local HTTP/1.1\r\nContent-Length: 4\r\n\r\ninfo", "info", false },
    { "POST /?now=1 HTTP/1.1\r\nContent-Length: 4\r\n\r\ninfo", "info", false },
    { "\r\n\r\nPOST / HTTP/1.1\r\nContent-Length: 4\r\n\r\ninfo", "info", false },
    { "POST / HTTP/1.1\r\nExpect: 100-Continue\r\nContent-Length: 4\r\n\r\ninfo", "info", true },
    { "POST / HTTP/1.1\r\nContent-Length: 6\r\n\r\ninfo\r\n", "info", false },
    { "POST / HTTP/1.1\r\nContent-Length: 5\r\n\r\ninfo\n", "info", false },
    { "POST / HTTP/1.1\r\nContent-Length: 15\r\n\r\nread $A000 16\r\n", "read $A000 16", false },
    { "POST / HTTP/1.1\r\nContent-Type: text/plain\r\nUser-Agent: curl\r\nAccept: */*\r\nContent-Length: 4\r\n\r\nhelp", "help", false },
    { longHeader, "info", false },
    { longBody, NULL, false },   /* the longest body taken: its command is "read" and spaces */
  };
  for (size_t c = 0; c < sizeof(cases) / sizeof(cases[0]); c++) {
    const char *text = cases[c].request;
    const size_t n = strlen(text);
    char what[64];
    snprintf(what, sizeof(what), "good request %zu", c);
    http_request_t r;
    int ended;
    const int result = feedAll(&r, text, n, what, &ended);
    CHECK(result == HTTP_DONE && ended == (int)n - 1, "%s: ended %d at byte %d of %zu (status %u: %s)", what, result, ended,
          n, r.status, r.why ? r.why : "");
    CHECK(r.expect_continue == cases[c].expect, "%s: Expect", what);
    char *command = http_command(&r);
    if (cases[c].command) CHECK(command && !strcmp(command, cases[c].command), "%s: the command was \"%s\"", what, command ? command : "(none)");
    else CHECK(command && !strncmp(command, "read ", 5), "%s: the longest body", what);

    /* Cut off at every byte: never an end before the last. */
    for (size_t cut = 0; cut < n; cut++) {
      http_begin(&r);
      int res = HTTP_MORE;
      for (size_t i = 0; i < cut; i++) res = http_feed(&r, (uint8_t)text[i]);
      CHECK(res == HTTP_MORE, "%s cut at %zu: ended early with %d", what, cut, res);
    }
  }
}

struct bad { const char *request; uint16_t status; size_t length; };   /* length 0: to the first zero */

static void testBad(void) {
  static char longLine[400], manyHeaders[6000], hugeBody[200], longLength[400], hugeBodySent[6000];
  snprintf(longLine, sizeof(longLine), "POST /%0300d HTTP/1.1\r\n\r\n", 0);
  strcpy(manyHeaders, "POST / HTTP/1.1\r\n");
  while (strlen(manyHeaders) < 5000) strcat(manyHeaders, "X-Padding: 0123456789012345678901234567890123456789\r\n");
  snprintf(hugeBody, sizeof(hugeBody), "POST / HTTP/1.1\r\nContent-Length: %d\r\n\r\n", HTTP_BODY_MAX + 1);
  snprintf(hugeBodySent, sizeof(hugeBodySent), "POST / HTTP/1.1\r\nContent-Length: 5000\r\n\r\n");
  memset(hugeBodySent + strlen(hugeBodySent), 'x', 5000);
  snprintf(longLength, sizeof(longLength), "POST / HTTP/1.1\r\nContent-Length: %0300d\r\n\r\n", 4);

  const struct bad cases[] = {
    { "GET / HTTP/1.1\r\nContent-Length: 4\r\n\r\ninfo", 400, 0 },
    { "GET / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n", 400, 0 },
    { "HEAD / HTTP/1.1\r\n\r\n", 405, 0 },
    { "PUT / HTTP/1.1\r\nContent-Length: 4\r\n\r\ninfo", 405, 0 },
    { "post / HTTP/1.1\r\nContent-Length: 4\r\n\r\ninfo", 405, 0 },
    { "POST /info HTTP/1.1\r\nContent-Length: 4\r\n\r\ninfo", 404, 0 },
    { "GET /favicon.ico HTTP/1.1\r\n\r\n", 404, 0 },
    { "GET /index.html HTTP/1.1\r\n\r\n", 404, 0 },
    { "POST // HTTP/1.1\r\nContent-Length: 4\r\n\r\ninfo", 404, 0 },
    { "POST / HTTP/2.0\r\n\r\n", 505, 0 },
    { "POST / HTTP/1.2\r\n\r\n", 505, 0 },
    { "POST / FTP/1.1\r\n\r\n", 400, 0 },
    { "POST /  HTTP/1.1\r\n\r\n", 400, 0 },
    { "POST / HTTP/1.1 more\r\n\r\n", 400, 0 },
    { "POST /\r\n\r\n", 400, 0 },
    { " POST / HTTP/1.1\r\n\r\n", 400, 0 },
    { "PO(ST / HTTP/1.1\r\n\r\n", 400, 0 },
    { "POST / HTTP/1.1\r\n\r\n", 411, 0 },
    { "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n4\r\ninfo\r\n0\r\n\r\n", 501, 0 },
    { "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\nContent-Length: 4\r\n\r\ninfo", 501, 0 },
    { hugeBody, 413, 0 },
    { hugeBodySent, 413, 0 },
    { "POST / HTTP/1.1\r\nContent-Length: 99999999999\r\n\r\n", 413, 0 },
    { "POST / HTTP/1.1\r\nContent-Length: four\r\n\r\n", 400, 0 },
    { "POST / HTTP/1.1\r\nContent-Length: -1\r\n\r\n", 400, 0 },
    { "POST / HTTP/1.1\r\nContent-Length:\r\n\r\n", 400, 0 },
    { "POST / HTTP/1.1\r\nContent-Length: 4, 4\r\n\r\n", 400, 0 },
    { "POST / HTTP/1.1\r\nContent-Length: 4\r\nContent-Length: 5\r\n\r\n", 400, 0 },
    { longLength, 400, 0 },
    { "POST / HTTP/1.1\r\nExpect: 200-ok\r\nContent-Length: 4\r\n\r\n", 417, 0 },
    { "POST / HTTP/1.1\r\nHost: a\r\n folded\r\nContent-Length: 4\r\n\r\ninfo", 400, 0 },
    { "POST / HTTP/1.1\r\nNo colon here\r\n\r\n", 400, 0 },
    { "POST / HTTP/1.1\r\n: no name\r\n\r\n", 400, 0 },
    { "POST / HTTP/1.1\r\nContent-Length : 4\r\n\r\n", 400, 0 },
    { "POST / HTTP/1.1\rContent-Length: 4\r\n\r\n", 400, 0 },
    { "POST / HTTP/1.1\r\nHost: a\0b\r\n\r\n", 400, 30 },
    { longLine, 414, 0 },
    { manyHeaders, 431, 0 },
  };
  for (size_t c = 0; c < sizeof(cases) / sizeof(cases[0]); c++) {
    const char *text = cases[c].request;
    const size_t n = cases[c].length ? cases[c].length : strlen(text);
    char what[64];
    snprintf(what, sizeof(what), "bad request %zu", c);
    http_request_t r;
    int ended;
    const int result = feedAll(&r, text, n, what, &ended);
    CHECK(result == HTTP_FAIL && r.status == cases[c].status, "%s: got %d, status %u (%s), not %u", what, result, r.status,
          r.why ? r.why : "", cases[c].status);
  }

  /* Bodies that aren't one agent line. */
  const char *bodies[] = { "POST / HTTP/1.1\r\nContent-Length: 0\r\n\r\n", "POST / HTTP/1.1\r\nContent-Length: 3\r\n\r\n \t ",
                           "POST / HTTP/1.1\r\nContent-Length: 9\r\n\r\ninfo\nhelp", "POST / HTTP/1.1\r\nContent-Length: 2\r\n\r\n\r\n",
                           "POST / HTTP/1.1\r\nContent-Length: 6\r\n\r\ni\0nfo\n", "POST / HTTP/1.1\r\nContent-Length: 6\r\n\r\ninfo\n\n" };
  const size_t lengths[] = { 0, 0, 0, 0, 44, 0 };
  for (size_t c = 0; c < sizeof(bodies) / sizeof(bodies[0]); c++) {
    http_request_t r;
    int ended;
    const size_t n = lengths[c] ? lengths[c] : strlen(bodies[c]);
    const int result = feedAll(&r, bodies[c], n, "a body", &ended);
    CHECK(result == HTTP_DONE && http_command(&r) == NULL && r.status == 400, "body %zu: not refused as one agent line", c);
  }
}

/* Random input from pieces of requests and random bytes, and good requests
 * mangled: whatever comes, the promises hold, and the head never runs on. */
static unsigned seed = 12345;
static unsigned rnd(void) { seed = seed * 1103515245u + 12345u; return seed >> 8; }

static void testRandom(void) {
  static const char *const pieces[] = { "POST", "GET", " ", "/", "HTTP/1.1", "HTTP/1.0", "\r\n", "\n", "\r", ":",
                                        "Content-Length", "Transfer-Encoding", "Expect", "100-continue", "0", "4", "12",
                                        "1100", "info", "\t", "?", "http://", "x" };
  static char text[8000];
  long streams = 0, done = 0, failed = 0;
  for (int s = 0; s < 300000; s++) {
    const size_t n = rnd() % (s % 100 == 0 ? 7000 : 300);
    size_t len = 0;
    while (len < n) {
      if (rnd() % 3) {
        const char *p = pieces[rnd() % (sizeof(pieces) / sizeof(pieces[0]))];
        const size_t k = strlen(p);
        if (len + k > n) break;
        memcpy(text + len, p, k);
        len += k;
      } else {
        text[len++] = (char)(rnd() & 0xFF);
      }
    }
    http_request_t r;
    int ended;
    const int result = feedAll(&r, text, len, "random input", &ended);
    if (result == HTTP_MORE && len > HTTP_HEADERS_MAX + HTTP_BODY_MAX + 2) {
      CHECK(false, "random input: %zu bytes and still more wanted", len);
    }
    streams++;
    done += result == HTTP_DONE;
    failed += result == HTTP_FAIL;
    if (result == HTTP_DONE) http_command(&r);
  }

  const char *good = "POST / HTTP/1.1\r\nHost: dev\r\nContent-Length: 13\r\n\r\nread $A000 16";
  for (int s = 0; s < 300000; s++) {
    size_t len = strlen(good);
    memcpy(text, good, len);
    for (int m = 1 + (int)(rnd() % 3); m > 0; m--) {
      const size_t at = rnd() % (len + 1);
      switch (rnd() % 4) {
        case 0: if (at < len) text[at] = (char)(rnd() & 0xFF); break;                                    /* change a byte */
        case 1: if (at < len) { memmove(text + at, text + at + 1, len - at - 1); len--; } break;         /* take one out */
        case 2: memmove(text + at + 1, text + at, len - at); text[at] = (char)(rnd() & 0xFF); len++; break;   /* put one in */
        case 3: { const size_t k = rnd() % 20, from = rnd() % len;                                       /* repeat a piece */
                  char piece[20];
                  if (from + k <= len && len + k < sizeof(text)) { memcpy(piece, text + from, k); memmove(text + at + k, text + at, len - at); memcpy(text + at, piece, k); len += k; } } break;
      }
    }
    http_request_t r;
    int ended;
    const int result = feedAll(&r, text, len, "a mangled request", &ended);
    streams++;
    done += result == HTTP_DONE;
    failed += result == HTTP_FAIL;
    if (result == HTTP_DONE) http_command(&r);
  }
  printf("  %ld random and mangled streams: %ld taken, %ld refused, the rest cut off\n", streams, done, failed);
  CHECK(done > 1000 && failed > 100000, "the random input reached too little of the parser");
}

/* The page's GETs: the browser's copy named, or not. */
static void testGets(void) {
  struct { const char *request, *etag; } cases[] = {
    { "GET / HTTP/1.1\r\nHost: 6502.local\r\nAccept-Encoding: gzip, deflate\r\n\r\n", "" },
    { "GET / HTTP/1.1\r\nIf-None-Match: \"1.0.0-0badf00d\"\r\n\r\n", "\"1.0.0-0badf00d\"" },
    { "GET /?x HTTP/1.0\r\nif-none-match:   W/\"a\"  \r\nContent-Length: 0\r\n\r\n", "W/\"a\"" },
    { "GET / HTTP/1.1\r\nIf-None-Match: \"0123456789012345678901234567890123456789012345678901234567890123456789\"\r\n\r\n", "" },
  };
  for (size_t c = 0; c < sizeof(cases) / sizeof(cases[0]); c++) {
    http_request_t r;
    int ended;
    const size_t n = strlen(cases[c].request);
    const int result = feedAll(&r, cases[c].request, n, "a GET", &ended);
    CHECK(result == HTTP_DONE && ended == (int)n - 1 && r.method == HTTP_GET && !strcmp(r.etag, cases[c].etag),
          "GET %zu: %d, ETag [%s]", c, result, r.etag);
  }
  char head[256];
  CHECK(http_page_head(head, sizeof(head), 200, 1234, "\"v-1\"") && strstr(head, "HTTP/1.1 200 OK\r\n") &&
        strstr(head, "Content-Encoding: gzip\r\n") && strstr(head, "Content-Length: 1234\r\n") && strstr(head, "ETag: \"v-1\"\r\n") &&
        strstr(head, "Cache-Control: no-cache\r\n"), "the page's head: %s", head);
  CHECK(http_page_head(head, sizeof(head), 304, 1234, "\"v-1\"") && strstr(head, "HTTP/1.1 304 Not Modified\r\n") &&
        !strstr(head, "Content-Length"), "the 304's head: %s", head);
}

static void testHead(void) {
  char head[256];
  uint32_t n = http_head(head, sizeof(head), 200, 42);
  CHECK(n && !strcmp(head, "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: 42\r\n"
                           "Cache-Control: no-store\r\nConnection: close\r\n\r\n"), "the head of an answer: %s", head);
  n = http_head(head, sizeof(head), 405, 10);
  CHECK(n && strstr(head, "HTTP/1.1 405 Method Not Allowed\r\n") && strstr(head, "Allow: GET, POST\r\n"), "405 names GET and POST");
  CHECK(http_head(head, 20, 200, 1) == 0, "a head too long for its buffer");
}

int main(void) {
  testGood();
  testBad();
  testHead();
  testGets();
  testRandom();
  printf("http: %ld checks, %ld failures\n", checks, failures);
  return failures ? 1 : 0;
}
