#pragma once
/*
 * Request signing for the Machine API (OpenAPI spec 2026-11-21):
 *   message   = METHOD "\n" PATH_WITH_QUERY "\n" X-Timestamp "\n" X-Nonce "\n" sha256hex(raw body)
 *   signature = hex(HMAC_SHA256(key = bytes.fromhex(device_secret), message))
 * The two hash functions come from the platform: the firmware uses mbedtls (machine_api.cpp), the host tests a portable SHA-256 (tests/sha256_portable.h).
 * The secret is turned into bytes on the stack for the one call and wiped again; nothing here prints or stores it.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace ms {

bool sha256(const uint8_t *data, size_t n, uint8_t out[32]);
bool hmacSha256(const uint8_t *key, size_t keyLen, const uint8_t *msg, size_t msgLen, uint8_t out[32]);

inline void wipe(void *p, size_t n) { volatile uint8_t *v = (volatile uint8_t *)p; while (n--) *v++ = 0; }

inline void toHex(const uint8_t *in, size_t n, char *out) {
  static const char H[] = "0123456789abcdef";
  for (size_t i = 0; i < n; i++) { out[2 * i] = H[in[i] >> 4]; out[2 * i + 1] = H[in[i] & 15]; }
  out[2 * n] = 0;
}
// n bytes from 2n hex digits (either case); false when the text is shorter, longer or not hex.
inline bool fromHex(const char *hex, uint8_t *out, size_t n) {
  if (strlen(hex) != 2 * n) return false;
  for (size_t i = 0; i < n; i++) {
    int v = 0;
    for (int k = 0; k < 2; k++) {
      char c = hex[2 * i + k];
      int d;
      if (c >= '0' && c <= '9') d = c - '0';
      else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
      else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
      else return false;
      v = v * 16 + d;
    }
    out[i] = (uint8_t)v;
  }
  return true;
}

// sig must hold 65 bytes. False when the secret is not 64 hex digits or the path is longer than the message buffer.
inline bool signature(const char *secretHex, const char *method, const char *path, const char *ts, const char *nonce,
                      const uint8_t *body, size_t bodyLen, char sig[65]) {
  sig[0] = 0;
  uint8_t key[32];
  if (!fromHex(secretHex, key, sizeof key)) return false;
  uint8_t bh[32];
  char msg[320];
  size_t need = strlen(method) + strlen(path) + strlen(ts) + strlen(nonce) + 64 + 4;
  bool ok = need < sizeof msg && sha256(body ? body : (const uint8_t *)"", body ? bodyLen : 0, bh);
  if (ok) {
    char bhex[65];
    toHex(bh, 32, bhex);
    int l = snprintf(msg, sizeof msg, "%s\n%s\n%s\n%s\n%s", method, path, ts, nonce, bhex);
    uint8_t mac[32];
    ok = l > 0 && (size_t)l < sizeof msg && hmacSha256(key, sizeof key, (const uint8_t *)msg, (size_t)l, mac);
    if (ok) toHex(mac, 32, sig);
  }
  wipe(key, sizeof key);
  return ok;
}

}  // namespace ms
