/*
 * http.h: the network's request parser, in plain C, fed a byte at a time.
 *
 * It takes one HTTP/1.0 or HTTP/1.1 request: a POST to "/" whose body is one
 * agent-port line, with a Content-Length, or a GET of "/", the page, with no
 * body. Everything else is answered with an error status, and nothing it is
 * sent can make it hold more than its fixed buffers, or keep reading for ever:
 * past HTTP_HEADERS_MAX bytes of request line and headers it gives up with 431.
 *
 *   http_request_t r;
 *   http_begin(&r);
 *   while (... a byte b ...) {
 *     int result = http_feed(&r, b);
 *     if (result == HTTP_DONE) ...   r.body holds the body, r.body_length long
 *     if (result == HTTP_FAIL) ...   answer r.status, saying r.why
 *   }
 *
 * After HTTP_DONE or HTTP_FAIL it takes no more bytes: each returns the same.
 */
#ifndef HTTP_H
#define HTTP_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HTTP_BODY_MAX     1100   /* one agent line (AGENT_LINE_MAX) */
#define HTTP_LINE_MAX     256    /* a line kept whole: the request line, or a header */
#define HTTP_HEADERS_MAX  4096   /* the request line and every header, together */
#define HTTP_ETAG_MAX     63     /* the longest If-None-Match kept */

enum { HTTP_MORE = 0, HTTP_DONE = 1, HTTP_FAIL = 2 };
enum { HTTP_OTHER = 0, HTTP_POST = 1, HTTP_GET = 2 };

typedef struct {
  /* What was asked: */
  uint8_t method;              /* HTTP_POST, HTTP_GET or HTTP_OTHER */
  bool root;                   /* the target was "/" */
  bool expect_continue;        /* "Expect: 100-continue": the client waits for "100 Continue" before the body */
  bool body_started;           /* the headers are over, and the body is next */
  char etag[HTTP_ETAG_MAX + 1]; /* If-None-Match, as sent: "" if none, or too long to be ours */
  uint32_t content_length;
  char body[HTTP_BODY_MAX + 1];
  uint32_t body_length;

  /* With HTTP_FAIL, the status to answer and why, as a sentence: */
  uint16_t status;
  const char *why;

  /* The parser's own: */
  uint8_t state;
  bool has_length, chunked, cr, truncated;
  char line[HTTP_LINE_MAX + 1];
  uint16_t line_length;
  uint32_t head_bytes;
} http_request_t;

void http_begin(http_request_t *r);
int  http_feed(http_request_t *r, uint8_t byte);

/* The body as one agent line, its one line end taken off: NULL, with r->status
 * 400 and r->why, if it is blank or holds more than one line. */
char *http_command(http_request_t *r);

/* The status's reason phrase: "Not Found". */
const char *http_reason(uint16_t status);
/* An answer's head, for a body of `length` bytes of JSON: its length, or 0 if
 * `size` is too small. */
uint32_t http_head(char *out, uint32_t size, uint16_t status, uint32_t length);
/* The page's head: 200 with its `length` bytes of gzipped HTML, or 304 with
 * none, the browser's copy being this `etag`. The browser asks again each time
 * (no-cache), and keeps its copy while the ETag holds. */
uint32_t http_page_head(char *out, uint32_t size, uint16_t status, uint32_t length, const char *etag);

#ifdef __cplusplus
}
#endif

#endif
