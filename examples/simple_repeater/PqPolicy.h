#pragma once

// PQ-mesh repeater policies, added on top of the DMC packet filter.
//
// Header-only and free of firmware dependencies (only Packet.h), so every
// decision here runs in the `native` unit tests. Filter.cpp wires them in and
// keeps the parts that need firmware (the RTC, the ACL, the channel MAC check).
//
// Every policy is off by default: a repeater flashed with this firmware
// behaves like before until a policy is switched on.

#include <Packet.h>
#include <helpers/RoutingPolicy.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "AdvertTime.h"
#include "AirMeter.h"
#include "FilterStats.h"
#include "ForgedHops.h"
#include "PathLoop.h"

#define PQ_PREFS_FILE          "/pq_prefs"

// Release builds set PQ_PROFILE=1 so a fresh install starts with the
// recommended profile; other builds (and the unit tests) start stock.
#ifndef PQ_PROFILE
  #define PQ_PROFILE 0
#endif

#define PQ_HOPS_SAME           0xFF   // unscoped hop limit: same as `filter hops`
#define PQ_KEY_COUNT           16     // full-key rules
#define PQ_KEY_PREFIX          8      // bytes of a key a rule stores and compares
#define PQ_KEY_MIN_PREFIX      4
#define PQ_CHANNEL_RULES       8      // per-channel scope rules
#define PQ_CHANNEL_ONLY        8      // channels the allowlist keeps
#define PQ_CHANNEL_NAME        24
#define PQ_SCOPE_LIST          32
#define PQ_SCOPE_HOPS          6      // scopes with hop limits of their own
#define PQ_REGION_NAME         31     // as RegionEntry::name
#define PQ_TX_MA               120    // TX current assumed by `filter stats power` until set
#define PQ_TX_MA_MAX           2000

#if defined(STM32_PLATFORM)
  #define PQ_SWEEP_SLOTS       8
  #define PQ_SWEEP_TARGETS     8
  #define PQ_DEAD_SLOTS        16
#else
  #define PQ_SWEEP_SLOTS       32
  #define PQ_SWEEP_TARGETS     16
  #define PQ_DEAD_SLOTS        64
#endif

#define PQ_SWEEP_MAX_TARGETS   PQ_SWEEP_TARGETS
#define PQ_MAX_MINUTES         1440
#define PQ_DEAD_FORGET_MS      (24UL * 3600UL * 1000UL)   // a quiet flow starts over

// One full-key rule: a key prefix, and 0 = block or N = one packet per N s.
struct PqKeyRule {
  uint8_t prefix[PQ_KEY_PREFIX];
  uint8_t len;        // bytes of prefix in use, 0 = empty slot
  uint16_t secs;
};

// One per-channel scope rule. `scopes` is a comma list of region names; "*"
// stands for unscoped floods, "scoped" for any named region (so only unscoped
// floods are dropped), "none" for no scope at all (channel blocked).
struct PqChannelRule {
  char name[PQ_CHANNEL_NAME];   // Public, #name or a watch-list label
  char scopes[PQ_SCOPE_LIST];
};

// Hop limits for the floods of one scope (region). PQ_HOPS_SAME = not set: a
// type then follows `any`, and `any` follows `filter hops`.
struct PqScopeHops {
  char region[PQ_REGION_NAME];   // without a leading '#'; "" = empty slot
  uint8_t any;                   // every type without a limit of its own
  uint8_t max[PAYLOAD_TYPE_COUNT];
};

// Persisted on its own in PQ_PREFS_FILE as a raw blob, like FilterPrefs:
// fields are never reordered, resized or removed, new ones go at the end.
struct PqPrefs {
  uint8_t hops_unscoped[PAYLOAD_TYPE_COUNT] = { PQ_HOPS_SAME, PQ_HOPS_SAME, PQ_HOPS_SAME, PQ_HOPS_SAME,
                                                PQ_HOPS_SAME, PQ_HOPS_SAME, PQ_HOPS_SAME, PQ_HOPS_SAME,
                                                PQ_HOPS_SAME, PQ_HOPS_SAME, PQ_HOPS_SAME, PQ_HOPS_SAME };
  uint8_t multipart = false;            // apply hop limits to the wrapped type too
  PqKeyRule keys[PQ_KEY_COUNT] = {};
  uint8_t sweep_targets = 0;            // logins: distinct targets per key per window, 0 = off
  uint16_t sweep_mins = 60;
  uint8_t dead_after = 0;               // requests without a reply before a flow counts as dead, 0 = off
  uint16_t dead_mins = 60;              // a dead flow passes one request per this many minutes
  uint8_t discover_max = 0;             // discovery replies per window, 0 = off (upstream limit only)
  uint16_t discover_secs = 60;
  PqChannelRule channel_rules[PQ_CHANNEL_RULES] = {};
  uint8_t channel_only_on = false;      // incident mode: only the listed channels
  char channel_only[PQ_CHANNEL_ONLY][PQ_CHANNEL_NAME] = {};
  uint8_t advert_time = false;          // drop replayed and future-dated adverts
  uint16_t advert_skew_mins = 60;
  // pq3.2, appended in this order
  uint8_t channel_rule_hash[PQ_CHANNEL_RULES] = {};   // per channel_rules slot: match on the hash byte alone
  uint8_t dead_flood_only = false;      // dead_after looks at flooded requests only
  uint8_t txt_after = 0;                // flooded direct messages without an answer, 0 = off
  uint16_t txt_mins = 60;               // ... counted over this many minutes
  uint16_t txt_probe = 30;              // a dead pair passes one message per this many minutes
  uint8_t unknown_burst = 0;            // own flow budget for channels without a key here, 0 = as `group`
  uint16_t unknown_secs = 600;
  uint16_t lowbat_mv = 0;               // stricter filtering below this, 0 = off
  uint16_t lowbat_resume = 0;
  uint16_t tx_ma = 0;                   // TX current for the energy estimate, 0 = PQ_TX_MA
  // pq3.3, appended in this order
  uint8_t loop_check = false;           // drop floods whose path holds the same 2-/3-byte hop twice
  uint8_t path_first = 0;               // `filter path` looks at the first hops only, 0 = all
  AirPrefs air;                         // airtime per neighbour, 2 bytes
  ForgedPrefs forged;                   // made-up hops, 387 bytes
  uint8_t end33 = 0;                    // where pq3.3 files have a byte of padding, never read
  // pq3.4
  PqScopeHops scope_hops[PQ_SCOPE_HOPS] = {};
};

// Counters, kept apart from FilterStat::Counters; reset with the others.
struct PqCounters {
  uint32_t unscoped[PAYLOAD_TYPE_COUNT] = {};
  uint32_t scope_hops[PQ_SCOPE_HOPS] = {};
  uint32_t multipart = 0;
  uint32_t key[PQ_KEY_COUNT] = {};
  uint32_t sweep = 0;
  uint32_t dead = 0;
  uint32_t discover = 0;
  uint32_t channel_scope = 0;
  uint32_t channel_only = 0;
  uint32_t advert_replay = 0;
  uint32_t advert_future = 0;
  uint32_t dead_txt = 0;
  uint32_t unknown = 0;
  uint32_t lowbat = 0;
  uint32_t loop = 0;
  uint32_t forged = 0;
  uint32_t air = 0;
  uint32_t path_later = 0;  // relayed: a blocked repeater only passed it on
  uint32_t hash_pass = 0;   // known channels a hash-only rule let through
};

namespace Pq {

  inline void bump(uint32_t& c) { if (c != UINT32_MAX) c++; }

  // Unscoped as MeshCore counts it: a plain FLOOD, or a TRANSPORT_FLOOD with
  // transport code 0, which regions treat the same way.
  inline bool pqUnscopedFlood(const mesh::Packet* p) { return mesh::isUnscopedFlood(p); }

  // ---- unscoped hop limits --------------------------------------------------

  // True when an unscoped flood of `type` has made at least the hops allowed.
  inline bool overUnscopedHops(const PqPrefs& prefs, const mesh::Packet* p, uint8_t type) {
    if (!pqUnscopedFlood(p) || type >= PAYLOAD_TYPE_COUNT) return false;
    uint8_t max = prefs.hops_unscoped[type];
    return max != PQ_HOPS_SAME && p->getPathHashCount() >= max;
  }

  // ---- hop limits per scope --------------------------------------------------

  // Region names may be stored with a leading '#'; rules leave it out.
  inline const char* bareRegion(const char* name) { return name != nullptr && name[0] == '#' ? name + 1 : name; }

  inline int findScopeHops(const PqPrefs& prefs, const char* region) {
    region = bareRegion(region);
    if (region == nullptr || region[0] == '\0') return -1;
    for (int i = 0; i < PQ_SCOPE_HOPS; i++) {
      if (strcmp(prefs.scope_hops[i].region, region) == 0) return i;
    }
    return -1;
  }

  // The slot whose limit a scoped flood of `type` has reached, or -1.
  inline int overScopeHops(const PqPrefs& prefs, const mesh::Packet* p, uint8_t type, const char* region) {
    if (type >= PAYLOAD_TYPE_COUNT || pqUnscopedFlood(p)) return -1;
    int i = findScopeHops(prefs, region);
    if (i < 0) return -1;
    uint8_t max = prefs.scope_hops[i].max[type];
    if (max == PQ_HOPS_SAME) max = prefs.scope_hops[i].any;
    return max != PQ_HOPS_SAME && p->getPathHashCount() >= max ? i : -1;
  }

  // A region name as typed, '#' in front allowed. "*" and "scoped" have a
  // meaning of their own elsewhere, so they are refused.
  inline bool validRegionName(const char* s) {
    s = bareRegion(s);
    if (s == nullptr || s[0] == '\0' || strlen(s) >= PQ_REGION_NAME) return false;
    if (strcmp(s, "scoped") == 0 || strcmp(s, "unscoped") == 0 || strcmp(s, "none") == 0) return false;
    return strpbrk(s, "*,") == nullptr;
  }

  // Sets one limit (`type` -1 = any). A slot without limits left is freed.
  // Returns the slot, or -1 when all are in use. `max` PQ_HOPS_SAME = off.
  inline int setScopeHops(PqPrefs& prefs, const char* region, int type, uint8_t max) {
    int i = findScopeHops(prefs, region);
    if (i < 0) {
      if (max == PQ_HOPS_SAME) return 0;   // nothing to remove
      for (int j = 0; j < PQ_SCOPE_HOPS && i < 0; j++) {
        if (prefs.scope_hops[j].region[0] == '\0') i = j;
      }
      if (i < 0) return -1;
      PqScopeHops& s = prefs.scope_hops[i];
      memset(&s, 0, sizeof(s));
      strncpy(s.region, bareRegion(region), PQ_REGION_NAME - 1);
      s.any = PQ_HOPS_SAME;
      memset(s.max, PQ_HOPS_SAME, sizeof(s.max));
    }
    PqScopeHops& s = prefs.scope_hops[i];
    if (type < 0) s.any = max;
    else s.max[type] = max;
    bool used = s.any != PQ_HOPS_SAME;
    for (int t = 0; t < PAYLOAD_TYPE_COUNT; t++) used = used || s.max[t] != PQ_HOPS_SAME;
    if (!used) memset(&s, 0, sizeof(s));
    return i;
  }

  // The payload type a MULTIPART packet wraps, or 0xFF when it has none.
  inline uint8_t multipartInner(const mesh::Packet* p) {
    if (p->getPayloadType() != PAYLOAD_TYPE_MULTIPART || p->payload_len < 1) return 0xFF;
    uint8_t inner = p->payload[0] & 0x0F;
    return inner < PAYLOAD_TYPE_COUNT ? inner : 0xFF;
  }

  // ---- full keys -------------------------------------------------------------

  // The full public key a packet carries in the clear: the origin of an advert,
  // the claimed sender of a login. Other types carry one byte at most.
  inline const uint8_t* fullKey(const mesh::Packet* p) {
    uint8_t t = p->getPayloadType();
    if (t == PAYLOAD_TYPE_ADVERT && p->payload_len >= PUB_KEY_SIZE) return &p->payload[0];
    if (t == PAYLOAD_TYPE_ANON_REQ && p->payload_len >= 1 + PUB_KEY_SIZE) return &p->payload[1];
    return nullptr;
  }

  // 8-64 hex digits, an even count; keeps the first PQ_KEY_PREFIX bytes.
  inline bool parseKeyPrefix(const char* s, uint8_t* out, uint8_t* len) {
    if (s == nullptr) return false;
    size_t n = strlen(s);
    if (n < 2 * PQ_KEY_MIN_PREFIX || n > 2 * PUB_KEY_SIZE || (n & 1)) return false;
    uint8_t buf[PUB_KEY_SIZE];
    for (size_t i = 0; i < n / 2; i++) {
      int hi = -1, lo = -1;
      char a = s[2 * i], b = s[2 * i + 1];
      hi = (a >= '0' && a <= '9') ? a - '0' : (a >= 'a' && a <= 'f') ? a - 'a' + 10 : (a >= 'A' && a <= 'F') ? a - 'A' + 10 : -1;
      lo = (b >= '0' && b <= '9') ? b - '0' : (b >= 'a' && b <= 'f') ? b - 'a' + 10 : (b >= 'A' && b <= 'F') ? b - 'A' + 10 : -1;
      if (hi < 0 || lo < 0) return false;
      buf[i] = (uint8_t)((hi << 4) | lo);
    }
    uint8_t l = (uint8_t)(n / 2);
    if (l > PQ_KEY_PREFIX) l = PQ_KEY_PREFIX;
    memcpy(out, buf, l);
    *len = l;
    return true;
  }

  inline int findKeyRule(const PqKeyRule* rules, const uint8_t* prefix, uint8_t len) {
    for (int i = 0; i < PQ_KEY_COUNT; i++) {
      if (rules[i].len == len && memcmp(rules[i].prefix, prefix, len) == 0) return i;
    }
    return -1;
  }

  // Adds or updates a rule; -1 when the table is full.
  inline int addKeyRule(PqKeyRule* rules, const uint8_t* prefix, uint8_t len, uint16_t secs) {
    int i = findKeyRule(rules, prefix, len);
    if (i < 0) {
      for (int j = 0; j < PQ_KEY_COUNT; j++) {
        if (rules[j].len == 0) { i = j; break; }
      }
    }
    if (i < 0) return -1;
    memset(&rules[i], 0, sizeof(rules[i]));
    memcpy(rules[i].prefix, prefix, len);
    rules[i].len = len;
    rules[i].secs = secs;
    return i;
  }

  inline bool removeKeyRule(PqKeyRule* rules, const uint8_t* prefix, uint8_t len) {
    int i = findKeyRule(rules, prefix, len);
    if (i < 0) return false;
    memset(&rules[i], 0, sizeof(rules[i]));
    return true;
  }

  // The rule a packet's full key matches, or -1.
  // The rule with the longest matching prefix, so a narrow rule can make an
  // exception to a broad one; -1 = none.
  inline int matchKeyRule(const PqKeyRule* rules, const mesh::Packet* p) {
    const uint8_t* key = fullKey(p);
    if (key == nullptr) return -1;
    int best = -1;
    for (int i = 0; i < PQ_KEY_COUNT; i++) {
      if (rules[i].len == 0 || memcmp(rules[i].prefix, key, rules[i].len) != 0) continue;
      if (best < 0 || rules[i].len > rules[best].len) best = i;
    }
    return best;
  }

  // Block (secs 0), or one packet per `secs`. `last` is per-rule RAM state,
  // 0 = nothing passed yet.
  inline bool keyAllows(const PqKeyRule& r, uint32_t* last, uint32_t now) {
    if (r.secs == 0) return false;
    if (*last != 0 && (uint32_t)(now - *last) < (uint32_t)r.secs * 1000UL) return false;
    *last = now ? now : 1;
    return true;
  }

  inline void formatKeyRule(char* out, size_t cap, const PqKeyRule& r) {
    char hex[2 * PQ_KEY_PREFIX + 1];
    for (int i = 0; i < r.len; i++) snprintf(&hex[2 * i], 3, "%02X", r.prefix[i]);
    hex[2 * r.len] = '\0';
    if (r.secs == 0) snprintf(out, cap, "%s block", hex);
    else snprintf(out, cap, "%s 1/%us", hex, (unsigned)r.secs);
  }

  // ---- cross-target login budget ---------------------------------------------

  // Remembers, per claimed login key, which nodes it logged in to and when. A
  // key may log in to `limit` distinct nodes per window; logins to a node it
  // already used in the window always count as known.
  class LoginSweep {
    struct Slot {
      uint8_t key[6];
      uint8_t used;
      uint32_t last;
      uint8_t dst[PQ_SWEEP_TARGETS];
      uint32_t at[PQ_SWEEP_TARGETS];
    };
    Slot _s[PQ_SWEEP_SLOTS];

  public:
    LoginSweep() { clear(); }
    void clear() { memset(_s, 0, sizeof(_s)); }

    int count() const {
      int n = 0;
      for (int i = 0; i < PQ_SWEEP_SLOTS; i++) n += _s[i].used ? 1 : 0;
      return n;
    }

    // True = this login goes to one target too many in the window.
    bool over(const mesh::Packet* p, uint8_t limit, uint16_t mins, uint32_t now) {
      if (limit == 0 || p->getPayloadType() != PAYLOAD_TYPE_ANON_REQ || p->payload_len < 7) return false;
      const uint8_t* key = &p->payload[1];
      uint8_t dst = p->payload[0];
      uint32_t window = (uint32_t)mins * 60000UL;

      Slot* s = nullptr;
      int pick = -1;   // a free slot, else the one quiet the longest
      for (int i = 0; i < PQ_SWEEP_SLOTS; i++) {
        if (_s[i].used && memcmp(_s[i].key, key, 6) == 0) { s = &_s[i]; break; }
        if (!_s[i].used) { if (pick < 0 || _s[pick].used) pick = i; continue; }
        if (pick < 0 || (_s[pick].used && (uint32_t)(now - _s[i].last) > (uint32_t)(now - _s[pick].last))) pick = i;
      }
      if (s == nullptr) {
        s = &_s[pick];
        memset(s, 0, sizeof(*s));
        memcpy(s->key, key, 6);
        s->used = 1;
      }
      s->last = now;

      int distinct = 0, free_i = -1, same = -1, stale = -1;
      for (int i = 0; i < PQ_SWEEP_TARGETS; i++) {
        bool live = s->at[i] != 0 && (uint32_t)(now - s->at[i]) < window;
        if (!live) {
          if (free_i < 0) free_i = i;
          continue;
        }
        distinct++;
        if (s->dst[i] == dst) same = i;
        if (stale < 0 || (uint32_t)(now - s->at[i]) > (uint32_t)(now - s->at[stale])) stale = i;
      }
      if (same >= 0) {
        s->at[same] = now ? now : 1;
        return false;
      }
      if (distinct >= limit) return true;
      int put = free_i >= 0 ? free_i : stale;
      s->dst[put] = dst;
      s->at[put] = now ? now : 1;
      return false;
    }
  };

  // ---- dead-target suppression -------------------------------------------------

  // Counts requests that see no reply (or, built with `txt`, direct messages
  // that see no answer). A request or login flow A->B whose last
  // `after` requests saw nothing come back from B to A is held to one request
  // per `mins`; any reply heard from B to A clears it at once.
  class DeadTargets {
    struct Slot {
      uint8_t src, dst, used, unanswered;
      uint32_t last_req;     // last request seen, for forgetting quiet flows
      uint32_t last_pass;    // last request let through while dead
      uint32_t first;        // start of the counting window
    };
    Slot _s[PQ_DEAD_SLOTS];
    Slot _before;          // the slot over() changed, as it was
    int8_t _undo = -1;     // its index, -1 = nothing to put back
    bool _txt;

    bool requestIds(const mesh::Packet* p, uint8_t* src, uint8_t* dst) const {
      uint8_t t = p->getPayloadType();
      if (_txt) {
        if (t != PAYLOAD_TYPE_TXT_MSG || p->payload_len < 2) return false;
        *dst = p->payload[0];
        *src = p->payload[1];
        return true;
      }
      if (t == PAYLOAD_TYPE_REQ && p->payload_len >= 2) { *dst = p->payload[0]; *src = p->payload[1]; return true; }
      if (t == PAYLOAD_TYPE_ANON_REQ && p->payload_len >= 2) { *dst = p->payload[0]; *src = p->payload[1]; return true; }
      return false;
    }

    Slot* find(uint8_t src, uint8_t dst) {
      for (int i = 0; i < PQ_DEAD_SLOTS; i++) {
        if (_s[i].used && _s[i].src == src && _s[i].dst == dst) return &_s[i];
      }
      return nullptr;
    }

  public:
    explicit DeadTargets(bool txt = false) : _txt(txt) { clear(); }
    void clear() { memset(_s, 0, sizeof(_s)); _undo = -1; }

    // The filter calls undo() when a later rule drops a packet over() passed,
    // so only relayed packets count as unanswered.
    void forgetUndo() { _undo = -1; }
    void undo() {
      if (_undo >= 0) _s[_undo] = _before;
      _undo = -1;
    }

    int dead(uint8_t after) const {
      int n = 0;
      for (int i = 0; i < PQ_DEAD_SLOTS; i++) n += (_s[i].used && after > 0 && _s[i].unanswered >= after) ? 1 : 0;
      return n;
    }

    // A reply travelling B->A (RESPONSE, PATH or TXT_MSG: dst byte, src byte)
    // clears the flow A->B.
    void observe(const mesh::Packet* p) {
      uint8_t t = p->getPayloadType();
      if ((t != PAYLOAD_TYPE_RESPONSE && t != PAYLOAD_TYPE_PATH && t != PAYLOAD_TYPE_TXT_MSG) || p->payload_len < 2) return;
      Slot* s = find(p->payload[0], p->payload[1]);   // reply dst = requester, src = target
      if (s) s->unanswered = 0;
    }

    // True = drop this request: its flow is dead and already had its one
    // request this window. With `count_mins`, only packets within that many
    // minutes of each other add up; a flow already dead stays dead.
    bool over(const mesh::Packet* p, uint8_t after, uint16_t mins, uint32_t now, uint16_t count_mins = 0) {
      uint8_t src, dst;
      if (after == 0 || !requestIds(p, &src, &dst)) return false;
      Slot* s = find(src, dst);
      if (s) _before = *s;
      if (s && (uint32_t)(now - s->last_req) > PQ_DEAD_FORGET_MS) {
        s->unanswered = 0;
        s->last_pass = 0;
      }
      if (s == nullptr) {
        int pick = -1;
        for (int i = 0; i < PQ_DEAD_SLOTS; i++) {
          if (!_s[i].used) { pick = i; break; }
          if (pick < 0 || (uint32_t)(now - _s[i].last_req) > (uint32_t)(now - _s[pick].last_req)) pick = i;
        }
        s = &_s[pick];
        _before = *s;
        memset(s, 0, sizeof(*s));
        s->src = src;
        s->dst = dst;
        s->used = 1;
      }
      if (count_mins > 0 && s->unanswered < after && (uint32_t)(now - s->first) >= (uint32_t)count_mins * 60000UL) {
        s->unanswered = 0;
      }
      if (s->unanswered == 0) s->first = now;
      s->last_req = now;
      if (s->unanswered >= after) {
        uint32_t window = (uint32_t)mins * 60000UL;
        if (s->last_pass != 0 && (uint32_t)(now - s->last_pass) < window) return true;
        s->last_pass = now ? now : 1;
      }
      if (s->unanswered < 255) s->unanswered++;
      _undo = (int8_t)(s - _s);
      return false;
    }
  };

  // ---- discovery replies --------------------------------------------------------

  // At most `max` discovery replies per `secs`, on top of the upstream limit.
  class DiscoverGate {
    uint32_t _start = 0;
    uint8_t _used = 0;
  public:
    bool allow(uint8_t max, uint16_t secs, uint32_t now) {
      if (max == 0) return true;
      if (_start == 0 || (uint32_t)(now - _start) >= (uint32_t)secs * 1000UL) {
        _start = now ? now : 1;
        _used = 0;
      }
      if (_used >= max) return false;
      _used++;
      return true;
    }
  };

  // ---- advert clock (replays and future dates) ----------------------------------

  // ---- channel scope lists -------------------------------------------------------

  // A channel hash byte typed as two hex digits ("62"); `canon` (3 bytes, may
  // be null) receives it in upper case.
  inline bool parseHashByte(const char* s, uint8_t* out, char* canon = nullptr) {
    if (s == nullptr || strlen(s) != 2) return false;
    uint8_t v = 0;
    for (int i = 0; i < 2; i++) {
      char c = s[i];
      int d = (c >= '0' && c <= '9') ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
      if (d < 0) return false;
      v = (uint8_t)((v << 4) | d);
    }
    if (out) *out = v;
    if (canon) snprintf(canon, 3, "%02X", v);
    return true;
  }

  // `list`: comma list of region names; "*" = unscoped; "scoped" = any named
  // region; "none" = nothing.
  // `region`: the packet's region name ("*" for an unscoped flood).
  inline bool scopeAllowed(const char* list, const char* region) {
    if (list == nullptr || list[0] == '\0') return true;   // no rule
    if (strcmp(list, "none") == 0 || region == nullptr) return false;
    size_t rl = strlen(region);
    const char* p = list;
    while (*p) {
      const char* e = strchr(p, ',');
      size_t l = e ? (size_t)(e - p) : strlen(p);
      if (l == rl && strncmp(p, region, l) == 0) return true;
      if (l == 6 && strncmp(p, "scoped", 6) == 0 && strcmp(region, "*") != 0) return true;
      if (!e) break;
      p = e + 1;
    }
    return false;
  }

  // A scope list as typed: region names of letters, digits, '-', '_' and '.',
  // or "*", comma-separated without spaces; or "none".
  inline bool validScopeList(const char* s) {
    if (s == nullptr || s[0] == '\0' || strlen(s) >= PQ_SCOPE_LIST) return false;
    if (strcmp(s, "none") == 0) return true;
    bool empty_item = true;
    for (const char* p = s; ; p++) {
      char c = *p;
      if (c == ',' || c == '\0') {
        if (empty_item) return false;
        if (c == '\0') return true;
        empty_item = true;
        continue;
      }
      bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                c == '-' || c == '_' || c == '.' || c == '*';
      if (!ok) return false;
      empty_item = false;
    }
  }

  // A channel may have one rule by key and one by hash byte.
  inline int findChannelRule(const PqPrefs& prefs, const char* name, bool hash) {
    for (int i = 0; i < PQ_CHANNEL_RULES; i++) {
      const PqChannelRule& r = prefs.channel_rules[i];
      if (r.name[0] != '\0' && (prefs.channel_rule_hash[i] != 0) == hash && strcmp(r.name, name) == 0) return i;
    }
    return -1;
  }

  // Tenths of a mAh spent transmitting for `air_ms` at `ma`.
  inline uint32_t txDeciMah(uint32_t air_ms, uint16_t ma) {
    return (uint32_t)((uint64_t)air_ms * ma / 360000ULL);
  }

  // Splits a comma list of channel names into the allowlist; false when a name
  // is too long or there are too many.
  inline bool parseOnlyList(const char* s, char (*out)[PQ_CHANNEL_NAME]) {
    char tmp[PQ_CHANNEL_ONLY][PQ_CHANNEL_NAME];
    memset(tmp, 0, sizeof(tmp));
    int n = 0;
    const char* p = s;
    while (p && *p) {
      const char* e = strchr(p, ',');
      size_t l = e ? (size_t)(e - p) : strlen(p);
      if (l == 0 || l >= PQ_CHANNEL_NAME || n >= PQ_CHANNEL_ONLY) return false;
      memcpy(tmp[n++], p, l);
      p = e ? e + 1 : nullptr;
    }
    if (n == 0) return false;
    memcpy(out, tmp, sizeof(tmp));
    return true;
  }

  // Clamps values read from an older or edited prefs file.
  inline void sanitize(PqPrefs& p) {
    for (int i = 0; i < PAYLOAD_TYPE_COUNT; i++) {
      if (p.hops_unscoped[i] != PQ_HOPS_SAME && p.hops_unscoped[i] > 64) p.hops_unscoped[i] = PQ_HOPS_SAME;
    }
    p.multipart = p.multipart ? 1 : 0;
    for (int i = 0; i < PQ_KEY_COUNT; i++) {
      if (p.keys[i].len > PQ_KEY_PREFIX || (p.keys[i].len > 0 && p.keys[i].len < PQ_KEY_MIN_PREFIX)) {
        memset(&p.keys[i], 0, sizeof(p.keys[i]));
      }
    }
    if (p.sweep_targets > PQ_SWEEP_MAX_TARGETS) p.sweep_targets = PQ_SWEEP_MAX_TARGETS;
    if (p.sweep_mins < 1 || p.sweep_mins > PQ_MAX_MINUTES) p.sweep_mins = 60;
    if (p.dead_mins < 1 || p.dead_mins > PQ_MAX_MINUTES) p.dead_mins = 60;
    if (p.discover_max > 60) p.discover_max = 60;
    if (p.discover_secs < 1 || p.discover_secs > 3600) p.discover_secs = 60;
    for (int i = 0; i < PQ_CHANNEL_RULES; i++) {
      p.channel_rules[i].name[PQ_CHANNEL_NAME - 1] = '\0';
      p.channel_rules[i].scopes[PQ_SCOPE_LIST - 1] = '\0';
    }
    p.channel_only_on = p.channel_only_on ? 1 : 0;
    for (int i = 0; i < PQ_CHANNEL_ONLY; i++) p.channel_only[i][PQ_CHANNEL_NAME - 1] = '\0';
    p.advert_time = p.advert_time ? 1 : 0;
    if (p.advert_skew_mins < 1 || p.advert_skew_mins > ADVTIME_SKEW_MAX) p.advert_skew_mins = 60;
    for (int i = 0; i < PQ_CHANNEL_RULES; i++) p.channel_rule_hash[i] = p.channel_rule_hash[i] ? 1 : 0;
    p.dead_flood_only = p.dead_flood_only ? 1 : 0;
    if (p.txt_mins < 1 || p.txt_mins > PQ_MAX_MINUTES) p.txt_mins = 60;
    if (p.txt_probe < 1 || p.txt_probe > PQ_MAX_MINUTES) p.txt_probe = 30;
    if (p.unknown_secs < 1 || p.unknown_secs > 3600) p.unknown_secs = 600;
    if (p.lowbat_mv != 0 && (p.lowbat_mv < 2000 || p.lowbat_resume > 30000 || p.lowbat_resume <= p.lowbat_mv)) {
      p.lowbat_mv = 0;
      p.lowbat_resume = 0;
    }
    if (p.tx_ma > PQ_TX_MA_MAX) p.tx_ma = 0;
    p.loop_check = p.loop_check ? 1 : 0;
    if (p.path_first > FILTER_PATH_FIRST_MAX) p.path_first = 0;
    p.air.gate = p.air.gate ? 1 : 0;
    if (p.air.limit > AIR_LIMIT_MAX) p.air.limit = AIR_LIMIT_AUTO;
    FilterForged::sanitize(p.forged);
    p.end33 = 0;
    for (int i = 0; i < PQ_SCOPE_HOPS; i++) {
      PqScopeHops& s = p.scope_hops[i];
      s.region[PQ_REGION_NAME - 1] = '\0';
      if (s.any > 64) s.any = PQ_HOPS_SAME;
      for (int t = 0; t < PAYLOAD_TYPE_COUNT; t++) {
        if (s.max[t] > 64) s.max[t] = PQ_HOPS_SAME;
      }
    }
  }
}
