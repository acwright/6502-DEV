#include "http.h"

#include <stdio.h>
#include <string.h>

enum { S_REQUEST, S_HEADERS, S_BODY, S_DONE, S_FAILED };

static int fail(http_request_t *r, uint16_t status, const char *why) {
  r->state = S_FAILED;
  r->status = status;
  r->why = why;
  return HTTP_FAIL;
}

void http_begin(http_request_t *r) {
  memset(r, 0, sizeof(*r));
  r->state = S_REQUEST;
}

static bool tchar(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || (c && strchr("!#$%&'*+-.^_`|~", c));
}

static char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }

static bool same(const char *a, const char *b) {
  for (; *a && *b; a++, b++) if (lower(*a) != lower(*b)) return false;
  return *a == *b;
}

/* The request line: METHOD SP TARGET SP VERSION, nothing more. */
static int requestLine(http_request_t *r) {
  char *line = r->line;
  char *sp1 = strchr(line, ' ');
  char *sp2 = sp1 ? strchr(sp1 + 1, ' ') : NULL;
  if (sp1 == NULL || sp2 == NULL || strchr(sp2 + 1, ' ') || sp1 == line || sp2 == sp1 + 1) {
    return fail(r, 400, "The request line isn't METHOD TARGET VERSION.");
  }
  *sp1 = 0;
  *sp2 = 0;
  const char *method = line, *version = sp2 + 1;
  char *target = sp1 + 1;
  for (const char *m = method; *m; m++) if (!tchar(*m)) return fail(r, 400, "The method isn't a word.");
  if (strncmp(version, "HTTP/", 5)) return fail(r, 400, "The request line has no HTTP version.");
  if (strcmp(version, "HTTP/1.1") && strcmp(version, "HTTP/1.0")) return fail(r, 505, "Only HTTP/1.0 and 1.1 are spoken here.");

  r->method = !strcmp(method, "POST") ? HTTP_POST : !strcmp(method, "GET") ? HTTP_GET : HTTP_OTHER;
  /* The absolute form, http://host/path, comes down to its path. */
  if (!strncmp(target, "http://", 7)) {
    target = strchr(target + 7, '/');
    if (target == NULL) target = (char *)"/";
  }
  const size_t path = strcspn(target, "?#");
  r->root = path == 1 && target[0] == '/';
  return HTTP_MORE;
}

/* One header. Only four matter: Content-Length, Transfer-Encoding, Expect and
 * If-None-Match. */
static int header(http_request_t *r) {
  char *line = r->line;
  if (line[0] == ' ' || line[0] == '\t') return fail(r, 400, "A header is folded onto two lines.");
  char *colon = strchr(line, ':');
  if (colon == NULL || colon == line) return fail(r, 400, "A header has no name.");
  *colon = 0;
  for (const char *n = line; *n; n++) if (!tchar(*n)) return fail(r, 400, "A header's name isn't a word.");
  const bool length = same(line, "Content-Length"), te = same(line, "Transfer-Encoding"), expect = same(line, "Expect");
  const bool match = same(line, "If-None-Match");
  if (!length && !te && !expect && !match) return HTTP_MORE;
  if (r->truncated && !match) return fail(r, 400, "A header is too long.");

  char *value = colon + 1;
  while (*value == ' ' || *value == '\t') value++;
  size_t n = strlen(value);
  while (n && (value[n - 1] == ' ' || value[n - 1] == '\t')) value[--n] = 0;

  if (match) {
    /* Kept only if it could be ours; anything else just isn't a match. */
    if (!r->truncated && n <= HTTP_ETAG_MAX) memcpy(r->etag, value, n + 1);
  } else if (te) {
    r->chunked = true;
  } else if (expect) {
    if (!same(value, "100-continue")) return fail(r, 417, "Only Expect: 100-continue is understood.");
    r->expect_continue = true;
  } else {
    if (n == 0) return fail(r, 400, "Content-Length isn't a number.");
    uint64_t v = 0;
    for (const char *d = value; *d; d++) {
      if (*d < '0' || *d > '9') return fail(r, 400, "Content-Length isn't a number.");
      v = v * 10 + (uint64_t)(*d - '0');
      if (v > 0xFFFFFFFFu) v = 0xFFFFFFFFu;
    }
    if (r->has_length && r->content_length != (uint32_t)v) return fail(r, 400, "Two Content-Lengths disagree.");
    r->has_length = true;
    r->content_length = (uint32_t)v;
  }
  return HTTP_MORE;
}

/* The headers are over: is this a request to answer? */
static int headersEnd(http_request_t *r) {
  if (!r->root) return fail(r, 404, "There is only \"/\" here.");
  if (r->method == HTTP_GET) {
    if (r->chunked || (r->has_length && r->content_length)) return fail(r, 400, "A GET has no body.");
    r->state = S_DONE;
    return HTTP_DONE;
  }
  if (r->method != HTTP_POST) return fail(r, 405, "Send a command by POST, or GET the page.");
  if (r->chunked) return fail(r, 501, "A chunked body isn't taken: send a Content-Length.");
  if (!r->has_length) return fail(r, 411, "Send a Content-Length.");
  if (r->content_length > HTTP_BODY_MAX) return fail(r, 413, "The body is one agent line, and this is longer than any.");
  r->body_started = true;
  if (r->content_length == 0) {
    r->state = S_DONE;
    return HTTP_DONE;
  }
  r->state = S_BODY;
  return HTTP_MORE;
}

/* A whole line has come. */
static int lineEnd(http_request_t *r) {
  r->line[r->line_length] = 0;
  const bool empty = r->line_length == 0 && !r->truncated;
  int result = HTTP_MORE;
  if (r->state == S_REQUEST) {
    if (empty) return HTTP_MORE;   /* blank lines before the request are allowed */
    if (r->truncated) return fail(r, 414, "The request line is too long.");
    result = requestLine(r);
    if (result == HTTP_MORE) r->state = S_HEADERS;
  } else if (empty) {
    result = headersEnd(r);
  } else {
    result = header(r);
  }
  r->line_length = 0;
  r->truncated = false;
  return result;
}

int http_feed(http_request_t *r, uint8_t byte) {
  if (r->state == S_DONE) return HTTP_DONE;
  if (r->state == S_FAILED) return HTTP_FAIL;

  if (r->state == S_BODY) {
    r->body[r->body_length++] = (char)byte;
    if (r->body_length < r->content_length) return HTTP_MORE;
    r->body[r->body_length] = 0;
    r->state = S_DONE;
    return HTTP_DONE;
  }

  if (++r->head_bytes > HTTP_HEADERS_MAX) return fail(r, 431, "The headers are too long.");
  if (r->cr) {
    r->cr = false;
    if (byte != '\n') return fail(r, 400, "A carriage return without a line feed.");
    return lineEnd(r);
  }
  if (byte == '\r') {
    r->cr = true;
    return HTTP_MORE;
  }
  if (byte == '\n') return lineEnd(r);
  if (byte == 0) return fail(r, 400, "A zero byte in the headers.");
  if (r->line_length < HTTP_LINE_MAX) r->line[r->line_length++] = (char)byte;
  else r->truncated = true;
  return HTTP_MORE;
}

char *http_command(http_request_t *r) {
  uint32_t n = r->body_length;
  if (n && r->body[n - 1] == '\n') n--;
  if (n && r->body[n - 1] == '\r') n--;
  r->body[n] = 0;
  bool blank = true;
  for (uint32_t i = 0; i < n; i++) {
    const char c = r->body[i];
    if (c == '\r' || c == '\n' || c == 0) {
      r->status = 400;
      r->why = "The body is one agent line, and this has more.";
      return NULL;
    }
    if (c != ' ' && c != '\t') blank = false;
  }
  if (blank) {
    r->status = 400;
    r->why = "The body is one agent line, and this is blank.";
    return NULL;
  }
  return r->body;
}

const char *http_reason(uint16_t status) {
  switch (status) {
    case 100: return "Continue";
    case 200: return "OK";
    case 304: return "Not Modified";
    case 400: return "Bad Request";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 411: return "Length Required";
    case 413: return "Content Too Large";
    case 414: return "URI Too Long";
    case 417: return "Expectation Failed";
    case 431: return "Request Header Fields Too Large";
    case 500: return "Internal Server Error";
    case 501: return "Not Implemented";
    case 505: return "HTTP Version Not Supported";
    default:  return "Error";
  }
}

uint32_t http_head(char *out, uint32_t size, uint16_t status, uint32_t length) {
  const int n = snprintf(out, size,
                         "HTTP/1.1 %u %s\r\n"
                         "Content-Type: application/json\r\n"
                         "Content-Length: %u\r\n"
                         "Cache-Control: no-store\r\n"
                         "%s"
                         "Connection: close\r\n"
                         "\r\n",
                         (unsigned)status, http_reason(status), (unsigned)length, status == 405 ? "Allow: GET, POST\r\n" : "");
  return n > 0 && (uint32_t)n < size ? (uint32_t)n : 0;
}

uint32_t http_page_head(char *out, uint32_t size, uint16_t status, uint32_t length, const char *etag) {
  const int n = status == 304
    ? snprintf(out, size,
               "HTTP/1.1 304 Not Modified\r\n"
               "ETag: %s\r\n"
               "Cache-Control: no-cache\r\n"
               "Connection: close\r\n"
               "\r\n", etag)
    : snprintf(out, size,
               "HTTP/1.1 200 OK\r\n"
               "Content-Type: text/html; charset=utf-8\r\n"
               "Content-Encoding: gzip\r\n"
               "Content-Length: %u\r\n"
               "ETag: %s\r\n"
               "Cache-Control: no-cache\r\n"
               "Connection: close\r\n"
               "\r\n", (unsigned)length, etag);
  return n > 0 && (uint32_t)n < size ? (uint32_t)n : 0;
}
