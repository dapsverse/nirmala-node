#pragma once
/*
 * Summary of the link to the backend of one machine (role), for the Info screen and the tests. Pure logic: no platform code.
 * The numbers come from the worker in machine_api.cpp (mapiLinkInfo); nothing here makes a request.
 */
#include <stdint.h>

#define MAPI_LINK_OK_S 60                    // a heartbeat answered within this many seconds counts as "OK"

struct MapiLinkInfo {
  bool ready;                                // configured and this role has a secret (otherwise it is not served at all)
  bool tried;                                // at least one heartbeat was attempted since the settings were applied
  uint32_t okAgoS;                           // seconds since the last good heartbeat; 0xFFFFFFFF = none yet
  uint16_t hbStatus;                         // HTTP status of the last heartbeat, 0 = no usable reply (network, DNS, TLS, clock)
  uint16_t cfgStatus, cmdStatus;             // the same for the last config / commands request (0 = none yet or failed)
  uint16_t failStreak;                       // heartbeats failed in a row
  uint32_t okCount;                          // good heartbeats since boot
};

enum MapiLinkState : uint8_t { ML_NONE = 0, ML_OK, ML_FAIL };
enum MapiLinkReason : uint8_t { MLR_NONE = 0, MLR_401, MLR_403, MLR_404, MLR_5XX, MLR_NET, MLR_STALE, MLR_OTHER };
struct MapiLinkView { MapiLinkState state; MapiLinkReason reason; };

inline MapiLinkView mapiLinkSummary(const MapiLinkInfo &i) {
  if (!i.ready || !i.tried) return { ML_NONE, MLR_NONE };
  if (i.hbStatus == 200) {
    if (i.okAgoS < MAPI_LINK_OK_S) return { ML_OK, MLR_NONE };
    return { ML_FAIL, MLR_STALE };           // the last one was good but nothing newer: the worker is stuck or paused
  }
  if (i.hbStatus == 0) return { ML_FAIL, MLR_NET };
  if (i.hbStatus == 401) return { ML_FAIL, MLR_401 };
  if (i.hbStatus == 403) return { ML_FAIL, MLR_403 };
  if (i.hbStatus == 404) return { ML_FAIL, MLR_404 };
  if (i.hbStatus >= 500) return { ML_FAIL, MLR_5XX };
  return { ML_FAIL, MLR_OTHER };
}

// Indonesian source texts (the screen runs them through tr())
inline const char *mapiLinkReasonText(MapiLinkReason r) {
  switch (r) {
    case MLR_401: return "401 secret salah";
    case MLR_403: return "403 mesin nonaktif";
    case MLR_404: return "404 tidak ditemukan";
    case MLR_5XX: return "5xx server";
    case MLR_NET: return "tidak ada koneksi";
    case MLR_STALE: return "tidak ada balasan baru";
    case MLR_OTHER: return "balasan tidak dikenal";
    default: return "";
  }
}
