#pragma once
/*
 * A small JSON reader for the Machine API replies (config, commands, payments, errors).
 *   - no allocation: the caller gives the token array, the text is read in place
 *   - strict about structure (balanced brackets, quoted keys, valid literals and escapes, depth limit), so a half-received or corrupted
 *     reply is refused instead of read wrongly; tolerant of keys it does not know
 *   - strings are decoded on request (\n, \", \uXXXX incl. surrogate pairs -> UTF-8)
 * Plain C++ with no Arduino calls: the same code runs in the firmware and in the host tests (tests/mapi_test.cpp).
 */
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

namespace mj {

enum Type : uint8_t { T_NONE = 0, T_OBJ, T_ARR, T_STR, T_NUM, T_BOOL, T_NULL };

struct Tok {
  Type type;
  uint16_t start, end;     // byte range of the value in the text (strings without their quotes)
  uint16_t next;           // index of the first token after this value and everything inside it
  uint16_t size;           // objects: number of keys, arrays: number of elements
};

struct Doc {
  const char *s;
  size_t n;
  Tok *t;
  int cap;
  int count;
};

namespace detail {
struct P {
  Doc &d;
  size_t i;
  int depth;
};
inline void ws(P &p) { while (p.i < p.d.n && (p.d.s[p.i] == ' ' || p.d.s[p.i] == '\t' || p.d.s[p.i] == '\r' || p.d.s[p.i] == '\n')) p.i++; }
inline int add(P &p, Type ty, size_t st) {
  if (p.d.count >= p.d.cap) return -1;
  Tok &k = p.d.t[p.d.count];
  k.type = ty; k.start = (uint16_t)st; k.end = (uint16_t)st; k.next = 0; k.size = 0;
  return p.d.count++;
}
inline bool hex4(const char *s, uint32_t *out) {
  uint32_t v = 0;
  for (int i = 0; i < 4; i++) {
    char c = s[i];
    v <<= 4;
    if (c >= '0' && c <= '9') v |= (uint32_t)(c - '0');
    else if (c >= 'a' && c <= 'f') v |= (uint32_t)(c - 'a' + 10);
    else if (c >= 'A' && c <= 'F') v |= (uint32_t)(c - 'A' + 10);
    else return false;
  }
  *out = v;
  return true;
}
// A string starting at the opening quote; checks the escapes and that no control character sits inside.
inline bool str(P &p, size_t *st, size_t *en) {
  if (p.i >= p.d.n || p.d.s[p.i] != '"') return false;
  p.i++;
  *st = p.i;
  while (p.i < p.d.n) {
    unsigned char c = (unsigned char)p.d.s[p.i];
    if (c == '"') { *en = p.i; p.i++; return true; }
    if (c < 0x20) return false;
    if (c == '\\') {
      p.i++;
      if (p.i >= p.d.n) return false;
      char e = p.d.s[p.i];
      if (e == 'u') {
        uint32_t u;
        if (p.i + 4 >= p.d.n || !hex4(p.d.s + p.i + 1, &u)) return false;
        p.i += 4;
      } else if (!strchr("\"\\/bfnrt", e) || e == 0) return false;
    }
    p.i++;
  }
  return false;
}
inline bool lit(P &p, const char *w) {
  size_t l = strlen(w);
  if (p.i + l > p.d.n || memcmp(p.d.s + p.i, w, l)) return false;
  p.i += l;
  return true;
}
inline int value(P &p);
inline int object(P &p) {
  int me = add(p, T_OBJ, p.i);
  if (me < 0) return -1;
  p.i++;                                                   // {
  ws(p);
  if (p.i < p.d.n && p.d.s[p.i] == '}') { p.i++; p.d.t[me].end = (uint16_t)p.i; p.d.t[me].next = (uint16_t)p.d.count; return me; }
  for (;;) {
    ws(p);
    size_t ks, ke;
    if (!str(p, &ks, &ke)) return -1;
    int kt = add(p, T_STR, ks);
    if (kt < 0) return -1;
    p.d.t[kt].end = (uint16_t)ke;
    p.d.t[kt].next = (uint16_t)p.d.count;
    ws(p);
    if (p.i >= p.d.n || p.d.s[p.i] != ':') return -1;
    p.i++;
    ws(p);
    if (value(p) < 0) return -1;
    p.d.t[me].size++;
    ws(p);
    if (p.i >= p.d.n) return -1;
    if (p.d.s[p.i] == ',') { p.i++; continue; }
    if (p.d.s[p.i] == '}') { p.i++; break; }
    return -1;
  }
  p.d.t[me].end = (uint16_t)p.i;
  p.d.t[me].next = (uint16_t)p.d.count;
  return me;
}
inline int array(P &p) {
  int me = add(p, T_ARR, p.i);
  if (me < 0) return -1;
  p.i++;                                                   // [
  ws(p);
  if (p.i < p.d.n && p.d.s[p.i] == ']') { p.i++; p.d.t[me].end = (uint16_t)p.i; p.d.t[me].next = (uint16_t)p.d.count; return me; }
  for (;;) {
    ws(p);
    if (value(p) < 0) return -1;
    p.d.t[me].size++;
    ws(p);
    if (p.i >= p.d.n) return -1;
    if (p.d.s[p.i] == ',') { p.i++; continue; }
    if (p.d.s[p.i] == ']') { p.i++; break; }
    return -1;
  }
  p.d.t[me].end = (uint16_t)p.i;
  p.d.t[me].next = (uint16_t)p.d.count;
  return me;
}
inline int value(P &p) {
  ws(p);
  if (p.i >= p.d.n) return -1;
  char c = p.d.s[p.i];
  if (c == '{' || c == '[') {
    if (p.depth >= 8) return -1;
    p.depth++;
    int r = c == '{' ? object(p) : array(p);
    p.depth--;
    return r;
  }
  if (c == '"') {
    size_t st, en;
    if (!str(p, &st, &en)) return -1;
    int k = add(p, T_STR, st);
    if (k < 0) return -1;
    p.d.t[k].end = (uint16_t)en;
    p.d.t[k].next = (uint16_t)p.d.count;
    return k;
  }
  size_t st = p.i;
  Type ty;
  if (c == 't') { if (!lit(p, "true")) return -1; ty = T_BOOL; }
  else if (c == 'f') { if (!lit(p, "false")) return -1; ty = T_BOOL; }
  else if (c == 'n') { if (!lit(p, "null")) return -1; ty = T_NULL; }
  else if (c == '-' || (c >= '0' && c <= '9')) {
    if (c == '-') p.i++;
    size_t digits = 0;
    bool zero = p.i < p.d.n && p.d.s[p.i] == '0';
    while (p.i < p.d.n && p.d.s[p.i] >= '0' && p.d.s[p.i] <= '9') { p.i++; digits++; }
    if (!digits || (zero && digits > 1)) return -1;                              // no digits, or a leading zero (01)
    if (p.i < p.d.n && p.d.s[p.i] == '.') {
      p.i++;
      size_t fr = 0;
      while (p.i < p.d.n && p.d.s[p.i] >= '0' && p.d.s[p.i] <= '9') { p.i++; fr++; }
      if (!fr) return -1;
    }
    if (p.i < p.d.n && (p.d.s[p.i] == 'e' || p.d.s[p.i] == 'E')) {
      p.i++;
      if (p.i < p.d.n && (p.d.s[p.i] == '+' || p.d.s[p.i] == '-')) p.i++;
      size_t ex = 0;
      while (p.i < p.d.n && p.d.s[p.i] >= '0' && p.d.s[p.i] <= '9') { p.i++; ex++; }
      if (!ex) return -1;
    }
    ty = T_NUM;
  } else return -1;
  int k = add(p, ty, st);
  if (k < 0) return -1;
  p.d.t[k].end = (uint16_t)p.i;
  p.d.t[k].next = (uint16_t)p.d.count;
  return k;
}
}  // namespace detail

// Reads the whole text as one JSON value. Returns the number of tokens (the root is token 0), or -1 when the text is not valid JSON,
// is too deep, does not fit the token array, or has anything but spaces after the value.
inline int parse(Doc &d, const char *s, size_t n, Tok *toks, int cap) {
  d.s = s; d.n = n; d.t = toks; d.cap = cap; d.count = 0;
  if (!s || n == 0 || n > 60000) return -1;
  detail::P p = { d, 0, 0 };
  if (detail::value(p) < 0) return -1;
  detail::ws(p);
  if (p.i != n) return -1;
  return d.count;
}

// The value of `key` in object token `obj`, as a token index, or -1.
inline int get(const Doc &d, int obj, const char *key) {
  if (obj < 0 || obj >= d.count || d.t[obj].type != T_OBJ) return -1;
  size_t kl = strlen(key);
  int j = obj + 1;
  for (int n = 0; n < d.t[obj].size; n++) {
    const Tok &k = d.t[j];
    int v = j + 1;
    if ((size_t)(k.end - k.start) == kl && !memcmp(d.s + k.start, key, kl)) return v;
    j = d.t[v].next;
  }
  return -1;
}
// The i-th element of array token `arr`, or -1.
inline int at(const Doc &d, int arr, int i) {
  if (arr < 0 || arr >= d.count || d.t[arr].type != T_ARR || i < 0 || i >= d.t[arr].size) return -1;
  int j = arr + 1;
  for (int n = 0; n < i; n++) j = d.t[j].next;
  return j;
}
inline int len(const Doc &d, int tok) { return (tok >= 0 && tok < d.count && (d.t[tok].type == T_ARR || d.t[tok].type == T_OBJ)) ? d.t[tok].size : 0; }
inline Type type(const Doc &d, int tok) { return (tok >= 0 && tok < d.count) ? d.t[tok].type : T_NONE; }
inline bool isNull(const Doc &d, int tok) { return type(d, tok) == T_NULL; }

inline void putUtf8(uint32_t u, char *out, size_t cap, size_t *o) {
  char b[4]; int n;
  if (u < 0x80) { b[0] = (char)u; n = 1; }
  else if (u < 0x800) { b[0] = (char)(0xC0 | (u >> 6)); b[1] = (char)(0x80 | (u & 0x3F)); n = 2; }
  else if (u < 0x10000) { b[0] = (char)(0xE0 | (u >> 12)); b[1] = (char)(0x80 | ((u >> 6) & 0x3F)); b[2] = (char)(0x80 | (u & 0x3F)); n = 3; }
  else { b[0] = (char)(0xF0 | (u >> 18)); b[1] = (char)(0x80 | ((u >> 12) & 0x3F)); b[2] = (char)(0x80 | ((u >> 6) & 0x3F)); b[3] = (char)(0x80 | (u & 0x3F)); n = 4; }
  if (*o + (size_t)n >= cap) { *o = cap; return; }          // does not fit: mark as full, nothing half written
  for (int i = 0; i < n; i++) out[(*o)++] = b[i];
}

// Copies a string value (escapes decoded) into out, always NUL-terminated. False when the token is not a string or the text did not fit.
inline bool str(const Doc &d, int tok, char *out, size_t cap) {
  if (cap) out[0] = 0;
  if (type(d, tok) != T_STR || !cap) return false;
  size_t o = 0;
  const char *s = d.s + d.t[tok].start, *e = d.s + d.t[tok].end;
  while (s < e) {
    if (o >= cap) break;
    if (*s != '\\') {
      if (o + 1 >= cap) { o = cap; break; }
      out[o++] = *s++;
      continue;
    }
    s++;
    char c = *s++;
    uint32_t u = 0;
    switch (c) {
      case 'n': u = '\n'; break;
      case 't': u = '\t'; break;
      case 'r': u = '\r'; break;
      case 'b': u = '\b'; break;
      case 'f': u = '\f'; break;
      case 'u': {
        detail::hex4(s, &u);
        s += 4;
        if (u >= 0xD800 && u < 0xDC00 && s + 6 <= e && s[0] == '\\' && s[1] == 'u') {          // surrogate pair
          uint32_t lo;
          if (detail::hex4(s + 2, &lo) && lo >= 0xDC00 && lo < 0xE000) { u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00); s += 6; }
        }
        break;
      }
      default: u = (uint32_t)(unsigned char)c;                                                   // \" \\ \/
    }
    putUtf8(u, out, cap, &o);
  }
  bool fit = o < cap;
  out[fit ? o : cap - 1] = 0;
  return fit;
}

// Whole numbers; a fraction is cut off (10.5 -> 10). False when the token is not a number or is outside the long range.
inline bool num(const Doc &d, int tok, long *out) {
  if (type(d, tok) != T_NUM) return false;
  char b[24];
  size_t l = d.t[tok].end - d.t[tok].start;
  if (l >= sizeof b) return false;
  memcpy(b, d.s + d.t[tok].start, l);
  b[l] = 0;
  char *endp = NULL;
  double v = strtod(b, &endp);
  if (endp == b || v > 2147483647.0 || v < -2147483648.0) return false;
  *out = (long)v;
  return true;
}
inline bool boolean(const Doc &d, int tok, bool *out) {
  if (type(d, tok) != T_BOOL) return false;
  *out = d.s[d.t[tok].start] == 't';
  return true;
}

// Convenience readers for "key of an object": 0 when the key is missing or has another type.
inline bool getStr(const Doc &d, int obj, const char *key, char *out, size_t cap) { return str(d, get(d, obj, key), out, cap); }
inline bool getNum(const Doc &d, int obj, const char *key, long *out) { return num(d, get(d, obj, key), out); }
inline bool getBool(const Doc &d, int obj, const char *key, bool *out) { return boolean(d, get(d, obj, key), out); }

// JSON text for a string value (the quotes included): what the kiosk writes into request bodies. Control characters become \u00XX.
inline size_t quote(const char *in, char *out, size_t cap) {
  size_t o = 0;
  if (cap < 3) { if (cap) out[0] = 0; return 0; }
  out[o++] = '"';
  for (; *in; in++) {
    unsigned char c = (unsigned char)*in;
    const char *rep = NULL;
    char tmp[8];
    if (c == '"') rep = "\\\"";
    else if (c == '\\') rep = "\\\\";
    else if (c == '\n') rep = "\\n";
    else if (c == '\r') rep = "\\r";
    else if (c == '\t') rep = "\\t";
    else if (c < 0x20) { static const char H[] = "0123456789abcdef"; tmp[0] = '\\'; tmp[1] = 'u'; tmp[2] = '0'; tmp[3] = '0'; tmp[4] = H[c >> 4]; tmp[5] = H[c & 15]; tmp[6] = 0; rep = tmp; }
    size_t l = rep ? strlen(rep) : 1;
    if (o + l + 2 > cap) break;                                // keep room for the closing quote and the NUL
    if (rep) { memcpy(out + o, rep, l); o += l; } else out[o++] = (char)c;
  }
  out[o++] = '"';
  out[o] = 0;
  return o;
}

}  // namespace mj
