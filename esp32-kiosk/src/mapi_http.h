#pragma once
/*
 * A small HTTP/1.1 client for the Machine API, written against a Transport so the same code runs on the kiosk (TLS over WiFiClientSecure,
 * machine_api.cpp) and in the host tests (a scripted fake, tests/mapi_test.cpp).
 *   - one request, one whole reply into the caller's buffer; Content-Length, chunked and read-until-close bodies
 *   - a reply longer than the buffer is read to the end and dropped (flag `truncated`), so a kept-alive connection stays in step
 *   - every wait ends at the deadline the caller gives; any failure marks the connection as to be closed
 * No allocation, no Arduino calls.
 */
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace mh {

struct Transport {
  virtual ~Transport() {}
  virtual bool open(const char *host, uint16_t port, bool tls, uint32_t timeoutMs) = 0;
  virtual bool isOpen() = 0;
  virtual int send(const uint8_t *b, size_t n) = 0;                 // bytes sent (all of them), or -1
  virtual int recv(uint8_t *b, size_t max, uint32_t waitMs) = 0;    // bytes read (> 0), 0 = nothing within waitMs, -1 = closed or failed
  virtual void close() = 0;
  virtual uint32_t now() = 0;                                       // milliseconds, wraps
};

struct Reply {
  int status;               // HTTP status; 0 = no usable reply (network error, timeout, not HTTP)
  bool close;               // the connection must not be used again
  bool truncated;           // the body was longer than the buffer
  size_t bodyLen;
  char etag[32];
  uint32_t retryAfterS;
};

namespace detail {
struct Reader {
  Transport &t;
  uint32_t deadline;
  uint8_t buf[192];
  size_t pos, len;
  bool closed;              // the peer closed the connection (or the transport failed)
  Reader(Transport &tr, uint32_t dl) : t(tr), deadline(dl), pos(0), len(0), closed(false) {}
  int get() {                                                        // next byte, or -1 on timeout / close
    if (pos >= len) {
      for (;;) {
        int32_t left = (int32_t)(deadline - t.now());
        if (left <= 0) return -1;
        int n = t.recv(buf, sizeof buf, left > 250 ? 250 : (uint32_t)left);
        if (n < 0) { closed = true; return -1; }
        if (n > 0) { pos = 0; len = (size_t)n; break; }
      }
    }
    return buf[pos++];
  }
};
inline bool ieq(const char *a, const char *b, size_t n) {
  for (size_t i = 0; i < n; i++) {
    char x = a[i], y = b[i];
    if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
    if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
    if (x != y) return false;
  }
  return true;
}
// A line without its CRLF into line[cap] (a longer line is cut but fully consumed). False on timeout / close.
inline bool readLine(Reader &r, char *line, size_t cap, size_t *outLen) {
  size_t n = 0;
  for (;;) {
    int c = r.get();
    if (c < 0) return false;
    if (c == '\n') break;
    if (c == '\r') continue;
    if (n + 1 < cap) line[n++] = (char)c;
  }
  line[n] = 0;
  *outLen = n;
  return true;
}
inline bool appendf(char *buf, size_t cap, size_t *len, const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(buf + *len, cap - *len, fmt, ap);
  va_end(ap);
  if (n < 0 || (size_t)n >= cap - *len) return false;
  *len += (size_t)n;
  return true;
}
}  // namespace detail

// Sends `method path` with the extra header lines (each ending in "\r\n") and an optional body, and reads the reply.
// Returns r.status (0 when there was no usable reply: the caller must then close the connection, r.close is set).
inline int exchange(Transport &t, const char *host, const char *method, const char *path, const char *headers,
                    const char *body, size_t bodyLen, char *out, size_t cap, Reply &r, uint32_t deadlineMs) {
  memset(&r, 0, sizeof r);
  r.close = true;
  if (cap) out[0] = 0;
  if (!t.isOpen()) return 0;

  char req[900];
  size_t rl = 0;
  bool ok = detail::appendf(req, sizeof req, &rl, "%s %s HTTP/1.1\r\nHost: %s\r\nAccept: application/json\r\nAccept-Encoding: identity\r\nConnection: keep-alive\r\n%s",
                            method, path, host, headers ? headers : "");
  if (ok && body) ok = detail::appendf(req, sizeof req, &rl, "Content-Type: application/json\r\nContent-Length: %u\r\n", (unsigned)bodyLen);
  if (ok && !body && !strcmp(method, "POST")) ok = detail::appendf(req, sizeof req, &rl, "Content-Length: 0\r\n");
  if (ok) ok = detail::appendf(req, sizeof req, &rl, "\r\n");
  if (!ok) return 0;
  if (t.send((const uint8_t *)req, rl) != (int)rl) return 0;
  if (body && bodyLen && t.send((const uint8_t *)body, bodyLen) != (int)bodyLen) return 0;

  detail::Reader rd(t, t.now() + deadlineMs);
  char line[160];
  size_t ll;
  if (!detail::readLine(rd, line, sizeof line, &ll)) return 0;
  if (ll < 12 || memcmp(line, "HTTP/1.", 7) || (line[7] != '0' && line[7] != '1') || line[8] != ' ') return 0;
  int status = atoi(line + 9);
  if (status < 100 || status > 599) return 0;
  bool closeHdr = line[7] == '0';                                // HTTP/1.0: closes after the reply unless told otherwise

  long clen = -1;
  bool chunked = false;
  for (int n = 0;; n++) {
    if (n > 40 || !detail::readLine(rd, line, sizeof line, &ll)) return 0;
    if (ll == 0) break;
    char *colon = (char *)memchr(line, ':', ll);
    if (!colon) continue;
    size_t nl = (size_t)(colon - line);
    char *v = colon + 1;
    while (*v == ' ' || *v == '\t') v++;
    if (nl == 14 && detail::ieq(line, "content-length", 14)) clen = atol(v);
    else if (nl == 17 && detail::ieq(line, "transfer-encoding", 17)) chunked = strstr(v, "chunked") != NULL;
    else if (nl == 10 && detail::ieq(line, "connection", 10)) closeHdr = strstr(v, "close") != NULL || strstr(v, "Close") != NULL;
    else if (nl == 4 && detail::ieq(line, "etag", 4)) { size_t k = strlen(v); if (k >= sizeof r.etag) k = sizeof r.etag - 1; memcpy(r.etag, v, k); r.etag[k] = 0; }
    else if (nl == 11 && detail::ieq(line, "retry-after", 11)) r.retryAfterS = (uint32_t)atol(v);
  }
  r.status = status;

  size_t o = 0;
  auto put = [&](int c) { if (o + 1 < cap) out[o++] = (char)c; else r.truncated = true; };
  bool bodyless = status == 204 || status == 304 || status < 200 || !strcmp(method, "HEAD");
  if (bodyless) {
    // nothing to read
  } else if (chunked) {
    for (;;) {
      if (!detail::readLine(rd, line, sizeof line, &ll)) { r.status = 0; return 0; }
      char *e = NULL;
      unsigned long sz = strtoul(line, &e, 16);
      if (e == line || sz > 1000000UL) { r.status = 0; return 0; }
      if (sz == 0) {                                           // last chunk, then optional trailers up to the empty line
        for (int n = 0; n < 20; n++) {
          if (!detail::readLine(rd, line, sizeof line, &ll)) { r.status = 0; return 0; }
          if (ll == 0) break;
        }
        break;
      }
      for (unsigned long k = 0; k < sz; k++) { int c = rd.get(); if (c < 0) { r.status = 0; return 0; } put(c); }
      if (!detail::readLine(rd, line, sizeof line, &ll)) { r.status = 0; return 0; }     // the CRLF after the data
    }
  } else if (clen >= 0) {
    if (clen > 1000000L) { r.status = 0; return 0; }
    for (long k = 0; k < clen; k++) { int c = rd.get(); if (c < 0) { r.status = 0; return 0; } put(c); }
  } else {                                                     // no length given: the body ends when the server closes the connection
    for (;;) { int c = rd.get(); if (c < 0) break; put(c); }
    if (!rd.closed) { r.status = 0; return 0; }                // it was a timeout, not an end
    closeHdr = true;
  }
  if (cap) out[o] = 0;
  r.bodyLen = o;
  r.close = closeHdr || rd.pos < rd.len;                       // bytes we did not ask for: the stream is out of step
  return r.status;
}

}  // namespace mh
