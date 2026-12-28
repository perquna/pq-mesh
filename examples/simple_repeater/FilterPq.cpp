// PQ-mesh additions to the repeater packet filter: the Filter members that
// wire the policies of PqPolicy.h into forwarding, their CLI and their prefs
// file. Kept out of Filter.cpp so a DMC sync touches as little of ours as
// possible. Every policy is off until switched on.

#include "Filter.h"

#include <helpers/DutyCycleLimits.h>

#include <climits>

static const char PQ_KEY_HELP[] =
    "> filter key [ list | clear | add <hex 8-64> [secs 0-65535] | remove <hex> ]";
static const char PQ_CHANNEL_SCOPE_HELP[] =
    "> filter channel scope [ [hash] <channel> <region,...|*|scoped|none> | [hash] <channel> off ]";
static const char PQ_HELP[] =
    "> filter [profile|air|loop|forged|path first|hops unscoped|hops scope|key|channel scope|channel only|flow unknown|"
    "advert time|discover|lowbat|power|stats pq]";
static const char PQ_CHANNEL_ONLY_HELP[] =
    "> filter channel only [ <channel,...> | off ]";
static const char PQ_SCOPE_HOPS_HELP[] =
    "> filter hops scope [ <region> [ <type|*> <max_hops|off> | off ] ]";
static const char PQ_CHANNEL_UNKNOWN[] =
    "> Filter: error channel is Public, #name or a watch label";

static const char PQ_PROFILE_TEXT[] =
    "> Profile: hops 00/01/07/08 12,06 0; unscoped 00/07 2,04 3,05 8; flow+direct,sweep 10/60,dead 6/60,"
    "txt 10/60/30; disc 4/120; adv 40h+time; loop; malf; age 60";

static_assert(sizeof(PQ_PROFILE_TEXT) <= FILTER_REPLY_SIZE, "profile text no longer fits the reply buffer");
static_assert(sizeof(PQ_HELP) <= FILTER_REPLY_SIZE, "PQ help no longer fits the reply buffer");
static_assert(sizeof(PQ_KEY_HELP) <= FILTER_REPLY_SIZE, "key help no longer fits the reply buffer");
static_assert(sizeof(PQ_CHANNEL_SCOPE_HELP) <= FILTER_REPLY_SIZE, "scope help no longer fits the reply buffer");

static long pqNumber(const char* s, long bad = -1) {
  long v;
  return FilterRules::parseLong(s, &v) ? v : bad;
}

// ---- forwarding ---------------------------------------------------------------

bool Filter::pqTrusted(const mesh::Packet* packet) {
  const uint8_t* keys[MAX_CLIENTS];
  int n = trustedKeys(keys, MAX_CLIENTS);
  return n > 0 && FlowLimiter::isTrusted(packet, keys, n);
}

// Ahead of every other check, for flood and direct alike: full-key rules (they
// beat the access list), the cross-target login budget and dead targets.
bool Filter::pqEarly(const mesh::Packet* packet) {
  _key_undo = -1;
  _dead.forgetUndo();
  _dead_txt.forgetUndo();
  _dead.observe(packet);   // a reply clears its flow, whatever happens to it next
  _dead_txt.observe(packet);

  int k = Pq::matchKeyRule(_pq.keys, packet);
  if (k >= 0) {
    uint32_t last = _key_last[k];
    if (!Pq::keyAllows(_pq.keys[k], &_key_last[k], millis())) {
      Pq::bump(_pqc.key[k]);
      return true;
    }
    _key_undo = (int8_t)k;
    _key_undo_last = last;
  }

  uint8_t type = packet->getPayloadType();

  // A flooded direct message that reaches its contact is answered by a flooded
  // PATH, which this repeater hears too. Routed messages are left alone: their
  // acknowledgement carries no identity, and they cost one path, not the mesh.
  if (type == PAYLOAD_TYPE_TXT_MSG) {
    if (_pq.txt_after == 0 || !packet->isRouteFlood() || pqTrusted(packet)) return false;
    if (!_dead_txt.over(packet, _pq.txt_after, _pq.txt_probe, millis(), _pq.txt_mins)) return false;
    Pq::bump(_pqc.dead_txt);
    return true;
  }

  if (type != PAYLOAD_TYPE_REQ && type != PAYLOAD_TYPE_ANON_REQ) return false;
  if (_pq.sweep_targets == 0 && _pq.dead_after == 0) return false;
  if (pqTrusted(packet)) return false;   // the operators' own sessions

  uint32_t now = millis();
  if (_sweep.over(packet, _pq.sweep_targets, _pq.sweep_mins, now)) {
    Pq::bump(_pqc.sweep);
    return true;
  }
  if (_pq.dead_flood_only && !packet->isRouteFlood()) return false;
  if (_dead.over(packet, _pq.dead_after, _pq.dead_mins, now)) {
    Pq::bump(_pqc.dead);
    return true;
  }
  return false;
}

// The packet's channel, among the resolved entries in `chans`, by hash byte
// and then MAC.
static bool pqChannelIs(const mesh::Packet* packet, const mesh::GroupChannel& ch, uint8_t ok) {
  return ok && packet->payload[0] == ch.hash[0] && Filter::channelKeyMatch(packet, ch.secret);
}

// Whether a group packet is on a channel this repeater holds the key of: Public,
// the watch list, or a channel named by a scope rule or the allowlist.
bool Filter::knownChannel(const mesh::Packet* packet) {
  if (packet->payload_len <= PATH_HASH_SIZE + CIPHER_MAC_SIZE) return false;
  if (_pq_stale) {
    resolvePqChannels();
    _pq_stale = false;
  }
  uint8_t hash = packet->payload[0];
  if (hash == PUBLIC_CHANNEL_HASH && channelKeyMatch(packet, PUBLIC_CHANNEL_SECRET)) return true;
  for (int i = 0; i < FILTER_WATCH_COUNT; i++) {
    const FilterChannel& ch = _prefs.watch_channels[i];
    if (ch.name[0] != '\0' && pqChannelIs(packet, ch.channel, 1)) return true;
  }
  for (int i = 0; i < PQ_CHANNEL_RULES; i++) {
    if (!_pq.channel_rule_hash[i] && pqChannelIs(packet, _pq_rule_ch[i], _pq_rule_ok[i])) return true;
  }
  for (int i = 0; i < PQ_CHANNEL_ONLY; i++) {
    if (pqChannelIs(packet, _pq_only_ch[i], _pq_only_ok[i])) return true;
  }
  return false;
}

// A hash-only entry whose byte matches this packet: true when it applies. It
// spares a known channel that merely shares the byte, unless that channel is
// the one the entry names.
bool Filter::hashOnlyHit(const mesh::Packet* packet, const char* name, const uint8_t* secret) {
  if (!Pq::parseHashByte(name, nullptr) && channelKeyMatch(packet, secret)) return true;
  if (!knownChannel(packet)) return true;
  Pq::bump(_pqc.hash_pass);
  return false;
}

// Flood checks after the DMC hop limit: low battery, unscoped and per-scope hop limits, the wrapped type
// of MULTIPART, channel scope rules and the allowlist, and the advert clock.
bool Filter::pqFlood(const mesh::Packet* packet, uint8_t type) {
  if (isLow() && (type == PAYLOAD_TYPE_ADVERT || (Pq::pqUnscopedFlood(packet) && packet->getPathHashCount() >= 1))) {
    Pq::bump(_pqc.lowbat);
    return true;
  }

  if (Pq::overUnscopedHops(_pq, packet, type)) {
    Pq::bump(_pqc.unscoped[type]);
    return true;
  }

  int scope = Pq::overScopeHops(_pq, packet, type, _region);
  if (scope >= 0) {
    Pq::bump(_pqc.scope_hops[scope]);
    return true;
  }

  if (_pq.multipart) {
    uint8_t inner = Pq::multipartInner(packet);
    if (inner != 0xFF && (packet->getPathHashCount() >= _prefs.payload_prefs[inner].hops_max ||
                          Pq::overUnscopedHops(_pq, packet, inner) ||
                          Pq::overScopeHops(_pq, packet, inner, _region) >= 0)) {
      Pq::bump(_pqc.multipart);
      return true;
    }
  }

  if ((type == PAYLOAD_TYPE_GRP_TXT || type == PAYLOAD_TYPE_GRP_DATA) &&
      packet->payload_len > PATH_HASH_SIZE + CIPHER_MAC_SIZE) {
    if (_pq_stale) {
      resolvePqChannels();
      _pq_stale = false;
    }
    if (_pq.channel_only_on) {
      bool listed = false;
      for (int i = 0; i < PQ_CHANNEL_ONLY && !listed; i++) listed = pqChannelIs(packet, _pq_only_ch[i], _pq_only_ok[i]);
      if (!listed) {
        Pq::bump(_pqc.channel_only);
        return true;
      }
    }
    const char* region = _region;
    if (region == nullptr) region = Pq::pqUnscopedFlood(packet) ? "*" : nullptr;
    // the rule that names this channel by key, else one by its hash byte
    int rule = -1;
    for (int i = 0; i < PQ_CHANNEL_RULES && rule < 0; i++) {
      if (_pq.channel_rules[i].name[0] == '\0' || _pq.channel_rule_hash[i]) continue;
      if (pqChannelIs(packet, _pq_rule_ch[i], _pq_rule_ok[i])) rule = i;
    }
    for (int i = 0; i < PQ_CHANNEL_RULES && rule < 0; i++) {
      if (_pq.channel_rules[i].name[0] == '\0' || !_pq.channel_rule_hash[i] || !_pq_rule_ok[i]) continue;
      if (packet->payload[0] != _pq_rule_ch[i].hash[0]) continue;
      if (hashOnlyHit(packet, _pq.channel_rules[i].name, _pq_rule_ch[i].secret)) rule = i;
    }
    if (rule >= 0 && !Pq::scopeAllowed(_pq.channel_rules[rule].scopes, region)) {
      Pq::bump(_pqc.channel_scope);
      return true;
    }
  }

  if (type == PAYLOAD_TYPE_ADVERT && _pq.advert_time) {
    if (packet->payload_len < PUB_KEY_SIZE + 4) return false;
    uint32_t ts;
    memcpy(&ts, &packet->payload[PUB_KEY_SIZE], 4);   // pub_key, then the timestamp
    AdvertTimeVerdict v = _advtime.check(packet->payload, ts, _rtc->getCurrentTime(), _pq.advert_skew_mins);
    if (v != ADVTIME_PASS) {
      Pq::bump(v == ADVTIME_REPLAY ? _pqc.advert_replay : _pqc.advert_future);
      return true;
    }
  }
  return false;
}

// An advert that passed every check: its timestamp becomes the one to beat.
void Filter::pqRelayed(const mesh::Packet* packet, uint8_t type) {
  if (type != PAYLOAD_TYPE_ADVERT || !_pq.advert_time || packet->payload_len < PUB_KEY_SIZE + 4) return;
  uint32_t ts;
  memcpy(&ts, &packet->payload[PUB_KEY_SIZE], 4);
  _advtime.record(packet->payload, ts, _rtc->getCurrentTime(), _pq.advert_skew_mins);
}

// One battery reading. Hysteresis and debounce are the battery gate's.
void Filter::sampleBattery(uint16_t mv, uint32_t uptime_secs) {
  _uptime = uptime_secs;
  if (_pq.lowbat_mv != 0) _low.sample(mv, _pq.lowbat_mv, _pq.lowbat_resume, uptime_secs);
}

bool Filter::allowDiscoverReply() {
  if (!_prefs.filter_enabled) return true;
  if (_discover.allow(_pq.discover_max, _pq.discover_secs, millis())) return true;
  Pq::bump(_pqc.discover);
  return _prefs.dryrun;
}

// ---- channels ----------------------------------------------------------------------

// The key of a channel named on the CLI: Public, a watch-list label (which
// covers private channels by their key) or any #name.
bool Filter::resolveChannelKey(const char* name, mesh::GroupChannel* gc) const {
  if (name == nullptr || name[0] == '\0') return false;
  if (strcmp(name, "Public") == 0 || name[0] == '#') return getChannelHash(name, gc);
  for (int i = 0; i < FILTER_WATCH_COUNT; i++) {
    const FilterChannel& ch = _prefs.watch_channels[i];
    if (ch.name[0] != '\0' && strcmp(ch.name, name) == 0) {
      *gc = ch.channel;
      return true;
    }
  }
  return false;
}

void Filter::resolvePqChannels() {
  for (int i = 0; i < PQ_CHANNEL_RULES; i++) {
    const char* name = _pq.channel_rules[i].name;
    uint8_t raw;
    if (_pq.channel_rule_hash[i] && Pq::parseHashByte(name, &raw)) {
      memset(&_pq_rule_ch[i], 0, sizeof(_pq_rule_ch[i]));
      _pq_rule_ch[i].hash[0] = raw;
      _pq_rule_ok[i] = 1;
      continue;
    }
    _pq_rule_ok[i] = name[0] != '\0' && resolveChannelKey(name, &_pq_rule_ch[i]);
  }
  for (int i = 0; i < PQ_CHANNEL_ONLY; i++) {
    _pq_only_ok[i] = _pq.channel_only[i][0] != '\0' && resolveChannelKey(_pq.channel_only[i], &_pq_only_ch[i]);
  }
}

// ---- recommended profile ----------------------------------------------------------

// Safe enough to flash and forget, effective against the floods seen in the
// field: GRP_DATA stays local, unscoped requests and logins stay within two
// hops while scoped ones (and their replies) reach 12, flows are limited one
// by one, login sweeps are capped, advert loops are slowed down, and flooded
// requests and messages nobody answers are held to a probe now and then. Only
// flooded requests: the reply to a routed one may take another path, so a
// repeater cannot tell that it was never answered. The shared
// per-type rate limits stay at their defaults. Everything else stays stock.
void Filter::applyProfile() {
  resetPrefs();
  _prefs.filter_enabled = true;
  _prefs.dryrun = false;
  _prefs.payload_prefs[PAYLOAD_TYPE_REQ].hops_max = 12;
  _prefs.payload_prefs[PAYLOAD_TYPE_RESPONSE].hops_max = 12;
  _prefs.payload_prefs[PAYLOAD_TYPE_ANON_REQ].hops_max = 12;
  _prefs.payload_prefs[PAYLOAD_TYPE_PATH].hops_max = 12;
  _prefs.payload_prefs[PAYLOAD_TYPE_GRP_DATA].hops_max = 0;
  _prefs.flow_enabled = true;
  _prefs.flow_direct = true;
  _prefs.advert_hours = 40;
  _advert.setWindowHours(_prefs.advert_hours);
  _prefs.filter_malformed = true;
  _prefs.age_mins = 60;
  initLimiters();
  initFlow();

  _pq.hops_unscoped[PAYLOAD_TYPE_REQ] = 2;
  _pq.hops_unscoped[PAYLOAD_TYPE_ANON_REQ] = 2;
  _pq.multipart = true;
  _pq.sweep_targets = 10;
  _pq.sweep_mins = 60;

  _pq.hops_unscoped[PAYLOAD_TYPE_ADVERT] = 3;
  _pq.dead_after = 6;
  _pq.dead_mins = 60;
  _pq.dead_flood_only = true;
  _pq.txt_after = 10;
  _pq.txt_mins = 60;
  _pq.txt_probe = 30;
  _pq.discover_max = 4;
  _pq.discover_secs = 120;
  _pq.advert_time = true;
  // nRF52 nodes on firmware without the millis() wrap fix run 28 h ahead for
  // every 48 days of uptime: three days keeps their adverts.
  _pq.advert_skew_mins = 4320;

  _pq.hops_unscoped[PAYLOAD_TYPE_GRP_TXT] = 8;
  _pq.loop_check = true;
  _profile_applied = true;
}

// ---- prefs ------------------------------------------------------------------------

void Filter::resetPq() {
  // in place, as resetPrefs(): no 1.3 KB temporary on the nRF52's 4 KB stack
  static_assert(std::is_trivially_destructible<PqPrefs>::value, "resetPq() skips the destructor");
  new (&_pq) PqPrefs();
  new (&_pqc) PqCounters();
  _sweep.clear();
  _dead.clear();
  _dead_txt.clear();
  _unknown.clear();
  initUnknown();
  _low.reset(_uptime);
  _low.clearStats();
  _advtime.clear();
  memset(_key_last, 0, sizeof(_key_last));
  resolvePqChannels();
}

void Filter::loadPq(FILESYSTEM* fs) {
  new (&_pq) PqPrefs();   // in place; a shorter file from older firmware leaves the rest at the defaults
  if (fs != nullptr && fs->exists(PQ_PREFS_FILE)) {
#if defined(RP2040_PLATFORM)
    File file = fs->open(PQ_PREFS_FILE, "r");
#else
    File file = fs->open(PQ_PREFS_FILE);
#endif
    if (file) {
      file.read(reinterpret_cast<uint8_t*>(&_pq), sizeof(_pq));
      file.close();
    }
  }
  Pq::sanitize(_pq);
  initUnknown();
  _low.reset(_uptime);
  resolvePqChannels();
}

bool Filter::savePq(FILESYSTEM* fs) const {
  if (fs == nullptr) return false;
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
  fs->remove(PQ_PREFS_FILE);
  File file = fs->open(PQ_PREFS_FILE, FILE_O_WRITE);
#elif defined(RP2040_PLATFORM)
  File file = fs->open(PQ_PREFS_FILE, "w");
#else
  File file = fs->open(PQ_PREFS_FILE, "w", true);
#endif
  if (!file) return false;
  file.write(reinterpret_cast<const uint8_t*>(&_pq), sizeof(_pq));
  file.close();
  return true;
}

// ---- CLI ---------------------------------------------------------------------------

static void onOff(char* reply, const char* what, bool on) {
  snprintf(reply, FILTER_REPLY_SIZE, "> Filter: %s %s", what, on ? "on" : "off");
}

void Filter::formatUnscopedHops(char* reply) const {
  FilterStat::Buf b(reply, FILTER_REPLY_SIZE);
  b.add("[UNSCOPED MAX_HOPS]");
  bool any = false;
  for (int i = 0; i < PAYLOAD_TYPE_COUNT; i++) {
    if (_pq.hops_unscoped[i] == PQ_HOPS_SAME) continue;
    b.add("\n%02d: %u drops %lu", i, (unsigned)_pq.hops_unscoped[i], (unsigned long)_pqc.unscoped[i]);
    any = true;
  }
  if (!any) b.add("\nnone (same as filter hops)");
  b.markTruncated("..");
}

void Filter::formatKeys(char* reply) const {
  FilterStat::Buf b(reply, FILTER_REPLY_SIZE);
  int n = 0;
  for (int i = 0; i < PQ_KEY_COUNT; i++) n += _pq.keys[i].len ? 1 : 0;
  b.add("> Keys %d/%d", n, PQ_KEY_COUNT);
  for (int i = 0; i < PQ_KEY_COUNT; i++) {
    if (_pq.keys[i].len == 0) continue;
    char rule[32];
    Pq::formatKeyRule(rule, sizeof(rule), _pq.keys[i]);
    b.add("\n%s x%lu", rule, (unsigned long)_pqc.key[i]);
  }
  b.markTruncated("..");
}

void Filter::formatScopes(char* reply) const {
  FilterStat::Buf b(reply, FILTER_REPLY_SIZE);
  b.add("> Scope rules, drops %lu", (unsigned long)_pqc.channel_scope);
  bool any = false;
  for (int i = 0; i < PQ_CHANNEL_RULES; i++) {
    if (_pq.channel_rules[i].name[0] == '\0') continue;
    b.add("\n%s%s: %s%s", _pq.channel_rules[i].name, _pq.channel_rule_hash[i] ? " (hash)" : "",
          _pq.channel_rules[i].scopes, _pq_rule_ok[i] ? "" : " (unknown)");
    any = true;
  }
  if (!any) b.add("\nnone");
  b.markTruncated("..");
}

void Filter::formatOnly(char* reply) const {
  FilterStat::Buf b(reply, FILTER_REPLY_SIZE);
  b.add("> Channel only %s, drops %lu", _pq.channel_only_on ? "on" : "off", (unsigned long)_pqc.channel_only);
  for (int i = 0; i < PQ_CHANNEL_ONLY; i++) {
    if (_pq.channel_only[i][0] == '\0') continue;
    b.add("%s%s%s", i == 0 ? ": " : ",", _pq.channel_only[i], _pq_only_ok[i] ? "" : " (unknown)");
  }
  b.markTruncated("..");
}

// Drops per policy; the ones at zero are left out so the reply fits.
// "[SCOPE MAX_HOPS]", then per scope "eu: * 3, 04 1, drops 12".
void Filter::formatScopeHops(char* reply) const {
  FilterStat::Buf b(reply, FILTER_REPLY_SIZE);
  b.add("[SCOPE MAX_HOPS]");
  bool any = false;
  for (int i = 0; i < PQ_SCOPE_HOPS; i++) {
    const PqScopeHops& s = _pq.scope_hops[i];
    if (s.region[0] == '\0') continue;
    any = true;
    b.add("\n%s:", s.region);
    if (s.any != PQ_HOPS_SAME) b.add(" * %u,", (unsigned)s.any);
    for (int t = 0; t < PAYLOAD_TYPE_COUNT; t++) {
      if (s.max[t] != PQ_HOPS_SAME) b.add(" %02d %u,", t, (unsigned)s.max[t]);
    }
    b.add(" drops %lu", (unsigned long)_pqc.scope_hops[i]);
  }
  if (!any) b.add("\nnone (same as filter hops)");
  b.markTruncated("..");
}

// filter hops scope [<region> [<type|*> <max_hops|off> | off]]
void Filter::handleScopeHopsCommand(FILESYSTEM* fs, const char** parts, int n, char* reply) {
  if (n == 3) {
    formatScopeHops(reply);
    return;
  }
  bool clear = n == 5 && strcmp(parts[4], "off") == 0;
  if (!clear && n != 6) {
    strcpy(reply, PQ_SCOPE_HOPS_HELP);
    return;
  }
  if (!Pq::validRegionName(parts[3])) {
    strcpy(reply, "> Filter: error <region> is one region name; for floods without one use 'filter hops unscoped'");
    return;
  }
  int slot = Pq::findScopeHops(_pq, parts[3]);
  if (clear) {
    if (slot < 0) {
      strcpy(reply, "> Filter: error no hop limits for this region");
      return;
    }
    memset(&_pq.scope_hops[slot], 0, sizeof(_pq.scope_hops[slot]));
  } else {
    bool any = strcmp(parts[4], "*") == 0;
    long type = any ? -1 : pqNumber(parts[4]);
    long max = strcmp(parts[5], "off") == 0 ? PQ_HOPS_SAME : pqNumber(parts[5]);
    if (!any && (type < 0 || type >= PAYLOAD_TYPE_COUNT)) {
      strcpy(reply, "> Filter: error <type> range is 0-11, or * for all");
      return;
    }
    if (max != PQ_HOPS_SAME && (max < 0 || max > 64)) {
      strcpy(reply, "> Filter: error <max_hops> range is 0-64, or off");
      return;
    }
    int set = Pq::setScopeHops(_pq, parts[3], (int)type, (uint8_t)max);
    if (set < 0) {
      snprintf(reply, FILTER_REPLY_SIZE, "> Filter: error at most %d regions with hop limits", PQ_SCOPE_HOPS);
      return;
    }
    if (slot < 0) slot = set;
    else if (_pq.scope_hops[slot].region[0] != '\0') slot = -1;   // still in use: keep its counter
  }
  if (slot >= 0) _pqc.scope_hops[slot] = 0;
  savePq(fs);
  strcpy(reply, "> Filter: OK");
}

void Filter::formatPqStats(char* reply) const {
  uint32_t unscoped = 0, keys = 0, scope_hops = 0;
  for (int i = 0; i < PQ_SCOPE_HOPS; i++) scope_hops += _pqc.scope_hops[i];
  for (int i = 0; i < PAYLOAD_TYPE_COUNT; i++) unscoped += _pqc.unscoped[i];
  for (int i = 0; i < PQ_KEY_COUNT; i++) keys += _pqc.key[i];
  const struct { const char* name; uint32_t n; } list[] = {
    { "unscoped", unscoped }, { "scope hops", scope_hops }, { "multipart", _pqc.multipart }, { "key", keys }, { "sweep", _pqc.sweep },
    { "dead", _pqc.dead }, { "dead txt", _pqc.dead_txt }, { "unknown", _pqc.unknown }, { "lowbat", _pqc.lowbat },
    { "loop", _pqc.loop }, { "forged", _pqc.forged }, { "air", _pqc.air },
    { "discover", _pqc.discover }, { "scope", _pqc.channel_scope }, { "only", _pqc.channel_only },
    { "replay", _pqc.advert_replay }, { "future", _pqc.advert_future },
  };
  FilterStat::Buf out(reply, FILTER_REPLY_SIZE);
  out.add("> PQ drops:");
  bool any = false;
  for (const auto& e : list) {
    if (e.n == 0) continue;
    out.add("%s %s %lu", any ? "," : "", e.name, (unsigned long)e.n);
    any = true;
  }
  if (!any) out.add(" none");
  out.markTruncated("..");
}

void Filter::formatPower(char* reply) const {
  uint16_t ma = _pq.tx_ma ? _pq.tx_ma : PQ_TX_MA;
  uint32_t deci = Pq::txDeciMah(_cnt.air_ms, ma);
  snprintf(reply, FILTER_REPLY_SIZE, "> Filter: %s %lu s of TX, about %lu.%lu mAh at %u mA%s",
           _prefs.dryrun ? "would save" : "saved", (unsigned long)(_cnt.air_ms / 1000UL), (unsigned long)(deci / 10),
           (unsigned long)(deci % 10), (unsigned)ma, _pq.tx_ma ? "" : " (default)");
}

void Filter::formatLowbat(char* reply) const {
  if (_pq.lowbat_mv == 0) {
    strcpy(reply, "> Filter: lowbat off");
    return;
  }
  char mv[24];
  if (_low.hasReading()) snprintf(mv, sizeof(mv), "%u mV", (unsigned)_low.lastMilliVolts());
  else strcpy(mv, "no battery reading");
  snprintf(reply, FILTER_REPLY_SIZE, "> Filter: lowbat %s, %s, below %u/back %u mV, for %lus, low %lux, drops %lu",
           _low.isSuspended() ? "LOW" : "ok", mv, (unsigned)_pq.lowbat_mv, (unsigned)_pq.lowbat_resume,
           (unsigned long)_low.secondsInState(_uptime), (unsigned long)_low.suspendCount(), (unsigned long)_pqc.lowbat);
}

void Filter::formatUnknown(char* reply) const {
  FilterStat::Buf b(reply, FILTER_REPLY_SIZE);
  b.add("> Filter: flow unknown %u/%us%s, drops %lu, %d flows", (unsigned)_pq.unknown_burst, (unsigned)_pq.unknown_secs,
        _pq.unknown_burst == 0 ? " (off)" : _prefs.flow_enabled ? "" : " (flow off)", (unsigned long)_pqc.unknown,
        _unknown.count());
  const FlowEntry* worst[4];
  int n = _unknown.top(worst, 4);
  for (int i = 0; i < n; i++) {
    char key[24];
    FlowLimiter::formatKey(key, sizeof(key), *worst[i]);
    b.add("\n%s x%u %lus", key, (unsigned)worst[i]->drops, (unsigned long)(worst[i]->iv / 1000));
  }
  b.markTruncated("..");
}

// filter flow dead txt [<messages> <minutes> [<probe minutes>] | off]
void Filter::handleDeadTxtCommand(FILESYSTEM* fs, const char** parts, int n, char* reply) {
  if (n == 4) {
    snprintf(reply, FILTER_REPLY_SIZE, "> Filter: flow dead txt after %u unanswered in %u min, 1 per %u min%s, drops %lu, dead %d",
             (unsigned)_pq.txt_after, (unsigned)_pq.txt_mins, (unsigned)_pq.txt_probe, _pq.txt_after ? "" : " (off)",
             (unsigned long)_pqc.dead_txt, _dead_txt.dead(_pq.txt_after));
  } else if (n == 5 && strcmp(parts[4], "off") == 0) {
    _pq.txt_after = 0;
    savePq(fs);
    strcpy(reply, "> Filter: OK");
  } else if (n == 6 || n == 7) {
    long c = pqNumber(parts[4]);
    long m = pqNumber(parts[5]);
    long probe = n == 7 ? pqNumber(parts[6]) : 30;
    if (c < 0 || c > 255) {
      strcpy(reply, "> Filter: error <messages> range is 0-255");
    } else if (m < 1 || m > PQ_MAX_MINUTES || probe < 1 || probe > PQ_MAX_MINUTES) {
      strcpy(reply, "> Filter: error <minutes> range is 1-1440");
    } else {
      _pq.txt_after = (uint8_t)c;
      _pq.txt_mins = (uint16_t)m;
      _pq.txt_probe = (uint16_t)probe;
      _dead_txt.clear();
      savePq(fs);
      strcpy(reply, "> Filter: OK");
    }
  } else {
    strcpy(reply, "> Filter: syntax error 'filter flow dead txt [<messages> <minutes> [<probe minutes>] | off]'");
  }
}

// filter channel scope [[hash] <channel> <regions|off>]; with `hash` the
// channel is a hash byte ("62") or any name, matched on its hash byte alone.
void Filter::handleScopeCommand(FILESYSTEM* fs, const char** parts, int n, char* reply) {
  if (n == 3) {
    formatScopes(reply);
    return;
  }
  bool hash = n == 6 && strcmp(parts[3], "hash") == 0;
  if (n != 5 && !hash) {
    strcpy(reply, PQ_CHANNEL_SCOPE_HELP);
    return;
  }
  const char* ch = parts[hash ? 4 : 3];
  const char* list = parts[hash ? 5 : 4];
  char raw[3];
  bool is_raw = hash && Pq::parseHashByte(ch, nullptr, raw);
  if (is_raw) ch = raw;

  int i = Pq::findChannelRule(_pq, ch, hash);
  mesh::GroupChannel gc;
  if (strcmp(list, "off") == 0) {
    if (i < 0) {
      strcpy(reply, "> Filter: error no such scope rule");
      return;
    }
    memset(&_pq.channel_rules[i], 0, sizeof(_pq.channel_rules[i]));
    _pq.channel_rule_hash[i] = 0;
  } else if (!is_raw && (strlen(ch) >= PQ_CHANNEL_NAME || !resolveChannelKey(ch, &gc))) {
    strcpy(reply, hash ? "> Filter: error channel is 2 hex digits, Public, #name or a watch label" : PQ_CHANNEL_UNKNOWN);
    return;
  } else if (!Pq::validScopeList(list)) {
    strcpy(reply, "> Filter: error <regions> is a comma list of region names, * or scoped, or none");
    return;
  } else {
    for (int j = 0; j < PQ_CHANNEL_RULES && i < 0; j++) {
      if (_pq.channel_rules[j].name[0] == '\0') i = j;
    }
    if (i < 0) {
      strcpy(reply, "> Filter: error scope rules full");
      return;
    }
    memset(&_pq.channel_rules[i], 0, sizeof(_pq.channel_rules[i]));
    strcpy(_pq.channel_rules[i].name, ch);
    strcpy(_pq.channel_rules[i].scopes, list);
    _pq.channel_rule_hash[i] = hash;
  }
  resolvePqChannels();
  savePq(fs);
  strcpy(reply, "> Filter: OK");
}

// A later rule dropped the packet: put back what it used up in pqEarly().
void Filter::pqUndo() {
  if (_key_undo >= 0) _key_last[_key_undo] = _key_undo_last;
  _key_undo = -1;
  _dead.undo();
  _dead_txt.undo();
}

// ---- path checks: loops, made-up hops, airtime per neighbour (from DMC) -------------

// Floods only, ahead of the path block list, hop limits and rate limits, so
// such a packet uses up nobody else's budget.
bool Filter::pqGate(const mesh::Packet* packet, uint8_t type) {
  uint8_t size = packet->getPathHashSize(), count = packet->getPathHashCount();
  if (_pq.loop_check && FilterLoop::hasRepeat(packet->path, size, count)) {
    Pq::bump(_pqc.loop);
    return true;
  }
  if (_pq.path_first > 0 &&
      FilterPath::matchesLater(packet->path, size, count, _pq.path_first, _prefs.path_block, FILTER_PATH_COUNT)) {
    Pq::bump(_pqc.path_later);
  }
  // channel traffic only: other types over a real route of listed repeaters pass
  if ((type == PAYLOAD_TYPE_GRP_TXT || type == PAYLOAD_TYPE_GRP_DATA) &&
      FilterForged::matches(_pq.forged, packet->path, size, count)) {
    Pq::bump(_pqc.forged);
    return true;
  }
  if (airGateDrops(packet, type)) {
    Pq::bump(_pqc.air);
    return true;
  }
  return false;
}

// A tenth of a percent of an hour, the unit of airLimit().
static const uint32_t AIR_TENTH_MS = AIR_HOUR_MS / 1000;

void Filter::recordHeard(const mesh::Packet* packet, uint32_t airtime_ms) {
  uint16_t id;
  uint8_t size = packet->getPathHashSize(), count = packet->getPathHashCount();
  if (!packet->isRouteFlood() || !AirMeter::lastHop(packet->path, size, count, &id)) return;
  // Channel spam heard from the spammer itself: every hop is made up, so the
  // last one names a repeater that sent nothing.
  uint8_t type = packet->getPayloadType();
  if ((type == PAYLOAD_TYPE_GRP_TXT || type == PAYLOAD_TYPE_GRP_DATA) && count >= _pq.forged.run) {
    uint8_t h = 0;
    while (h < count && FilterForged::find(_pq.forged, packet->path + (size_t)h * size, size) >= 0) h++;
    if (h == count) return;
  }
  _air.record(id, airtime_ms, millis());
}

uint32_t Filter::airLimit() const {
  if (_pq.air.limit != AIR_LIMIT_AUTO) return _pq.air.limit * 10u;
  float legal = _freq != nullptr ? getMaxDutyCyclePercent(*_freq) : DUTY_CYCLE_UNLIMITED;
  return legal >= DUTY_CYCLE_UNLIMITED ? 0 : (uint32_t)(legal * 10.0f + 0.5f);
}

// "10%", "0.1%" or "none"
void Filter::formatAirLimit(char* out, size_t cap) const {
  uint32_t limit = airLimit();
  if (limit == 0) snprintf(out, cap, "none");
  else if (limit % 10 == 0) snprintf(out, cap, "%lu%%", (unsigned long)(limit / 10));
  else snprintf(out, cap, "%lu.%lu%%", (unsigned long)(limit / 10), (unsigned long)(limit % 10));
}

// Channel traffic and adverts only: messages, logins and their replies still
// pass, so nobody is locked out of a repeater behind a busy neighbour. So do
// the channels of an active allowlist.
bool Filter::airGateDrops(const mesh::Packet* packet, uint8_t type) {
  uint32_t limit = _pq.air.gate ? airLimit() : 0;
  if (limit == 0) return false;
  bool group = type == PAYLOAD_TYPE_GRP_TXT || type == PAYLOAD_TYPE_GRP_DATA;
  if (!group && type != PAYLOAD_TYPE_ADVERT) return false;
  uint16_t id;
  if (!AirMeter::lastHop(packet->path, packet->getPathHashSize(), packet->getPathHashCount(), &id)) return false;
  if (_air.usedMs(id, millis()) < limit * AIR_TENTH_MS) return false;
  if (group && _pq.channel_only_on && packet->payload_len > PATH_HASH_SIZE + CIPHER_MAC_SIZE) {
    for (int i = 0; i < PQ_CHANNEL_ONLY; i++) {
      if (pqChannelIs(packet, _pq_only_ch[i], _pq_only_ok[i])) return false;
    }
  }
  return true;
}

// "> Air: limit 10%, gate off", then the neighbours, busiest first, as many as fit.
void Filter::formatAir(char* reply) {
  char item[48];
  formatAirLimit(item, sizeof(item));
  size_t len = snprintf(reply, FILTER_REPLY_SIZE, "> Air: limit %s, gate %s\n", item, _pq.air.gate ? "on" : "off");
  uint32_t limit = airLimit(), used, now = millis();
  uint16_t id;
  int rank = 0;
  for (; _air.top(rank, now, &id, &used); rank++) {
    uint32_t tenths = used / AIR_TENTH_MS;
    int n = snprintf(item, sizeof(item), "%s%04X %lu.%lu%%%s", rank > 0 ? ", " : "", (unsigned)id,
                     (unsigned long)(tenths / 10), (unsigned long)(tenths % 10),
                     limit > 0 && used >= limit * AIR_TENTH_MS ? " over" : "");
    if (len + n >= FILTER_REPLY_SIZE) break;
    memcpy(reply + len, item, n + 1);
    len += n;
  }
  if (rank == 0) strcpy(reply + len, "no neighbours heard");
}

// "> Air gate: on, limit 10%, dropped 17, over limit 2: A1B2, C3D4"
void Filter::formatAirGateStats(char* reply) {
  uint32_t limit = airLimit(), used, now = millis();
  uint16_t id;
  int over = 0;
  while (limit > 0 && _air.top(over, now, &id, &used) && used >= limit * AIR_TENTH_MS) over++;
  char text[16];
  formatAirLimit(text, sizeof(text));
  size_t len = snprintf(reply, FILTER_REPLY_SIZE, "> Air gate: %s, limit %s, dropped %lu, over limit %d",
                        _pq.air.gate ? "on" : "off", text, (unsigned long)_pqc.air, over);
  for (int i = 0; i < over && len + 7 <= FILTER_REPLY_SIZE; i++) {
    if (!_air.top(i, now, &id, &used)) break;
    len += snprintf(reply + len, FILTER_REPLY_SIZE - len, "%s%04X", i == 0 ? ": " : ", ", (unsigned)id);
  }
}

// filter air [gate on|off | limit <1-100|auto> | clear]
void Filter::handleAirCommand(FILESYSTEM* fs, const char** parts, int n, char* reply) {
  static const char HELP[] = "> filter air [ gate on|off | limit <1-100 | auto> | clear ]";
  if (n == 2) {
    formatAir(reply);
    return;
  }
  const char* arg = parts[2];
  const char* value = n >= 4 ? parts[3] : nullptr;
  if (strcmp(arg, "gate") == 0) {
    if (value != nullptr) {
      bool on = strcmp(value, "on") == 0;
      if (!on && strcmp(value, "off") != 0) {
        strcpy(reply, HELP);
        return;
      }
      _pq.air.gate = on;
      savePq(fs);
    }
    if (_pq.air.gate && airLimit() == 0) {
      strcpy(reply, "> Filter: air gate on, but this frequency has no limit: set 'filter air limit <1-100>'");
    } else {
      sprintf(reply, "> Filter: air gate %s", _pq.air.gate ? "on" : "off");
    }
  } else if (strcmp(arg, "limit") == 0) {
    if (value != nullptr) {
      bool is_auto = strcmp(value, "auto") == 0;
      long limit = is_auto ? AIR_LIMIT_AUTO : pqNumber(value);
      if (!is_auto && (limit < 1 || limit > AIR_LIMIT_MAX)) {
        strcpy(reply, "> Filter: error air limit is auto or 1-100");
        return;
      }
      _pq.air.limit = (uint8_t)limit;
      savePq(fs);
    }
    char text[16];
    formatAirLimit(text, sizeof(text));
    bool is_auto = _pq.air.limit == AIR_LIMIT_AUTO;
    sprintf(reply, "> Filter: air limit %s%s%s", is_auto ? "auto (" : "", text, is_auto ? ")" : "");
  } else if (strcmp(arg, "clear") == 0) {
    _air.clear();
    strcpy(reply, "> Filter: air meter cleared");
  } else {
    strcpy(reply, HELP);
  }
}

// filter forged [list [from] | clear | add <hash,...> | remove <hash,...> | run <2-8>]
void Filter::handleForgedCommand(FILESYSTEM* fs, const char** parts, int n, char* reply) {
  static const char HELP[] =
      "> filter forged [ list [from] | clear | add <hash,hash,...> | remove <hash,...> | run <2-8> ]";
  if (n == 2) {
    strcpy(reply, HELP);
    return;
  }
  const char* arg = parts[2];
  ForgedPrefs& p = _pq.forged;
  if (strcmp(arg, "list") == 0) {
    long from = n >= 4 ? pqNumber(parts[3]) : 1;
    FilterForged::formatList(reply, FILTER_REPLY_SIZE, p, from < 1 ? 1 : from);
  } else if (strcmp(arg, "clear") == 0) {
    FilterForged::clear(p);
    savePq(fs);
    strcpy(reply, "> Filter: forged list cleared");
  } else if (strcmp(arg, "run") == 0) {
    long run = n >= 4 ? pqNumber(parts[3]) : p.run;
    if (run < FILTER_FORGED_RUN_MIN || run > FILTER_FORGED_RUN_MAX) {
      strcpy(reply, "> Filter: error forged run is 2-8");
      return;
    }
    if (n >= 4) {
      p.run = (uint8_t)run;
      savePq(fs);
    }
    sprintf(reply, "> Filter: forged run %u", (unsigned)p.run);
  } else if ((strcmp(arg, "add") == 0 || strcmp(arg, "remove") == 0) && n == 4) {   // n > 4: a list with spaces
    bool add = strcmp(arg, "add") == 0;
    int other;
    if (!FilterForged::valid(parts[3])) {
      strcpy(reply, "> Filter: error forged hash is 4 or 6 hex digits, comma separated");
      return;
    }
    int changed = add ? FilterForged::add(p, parts[3], &other) : FilterForged::remove(p, parts[3], &other);
    if (changed < 0) {
      snprintf(reply, FILTER_REPLY_SIZE, "> Filter: error forged list is full (%d/%d), nothing added",
               FilterForged::count(p), FILTER_FORGED_COUNT);
      return;
    }
    if (changed > 0) savePq(fs);
    snprintf(reply, FILTER_REPLY_SIZE, "> Filter: forged %s %d, %s listed %d, total %d/%d", add ? "added" : "removed",
             changed, add ? "already" : "not", other, FilterForged::count(p), FILTER_FORGED_COUNT);
  } else {
    strcpy(reply, HELP);
  }
}

void Filter::formatPathFirst(char* reply) const {
  if (_pq.path_first == 0) {
    strcpy(reply, "> Filter: path match any hop");
  } else {
    sprintf(reply, "> Filter: path match first %u hop%s", (unsigned)_pq.path_first, _pq.path_first == 1 ? "" : "s");
  }
}

// Under `filter stats path`: what the first-hops mode let through.
void Filter::appendPathFirstStats(char* reply) const {
  if (_pq.path_first == 0) return;
  char line[72];
  int n = snprintf(line, sizeof(line), "\n  First %u hop%s: relayed %lu with a match further on", (unsigned)_pq.path_first,
                   _pq.path_first == 1 ? "" : "s", (unsigned long)_pqc.path_later);
  if (strlen(reply) + n < FILTER_REPLY_SIZE) strcat(reply, line);
}

// Handles the PQ-mesh commands; false leaves the command to the DMC filter.
bool Filter::handlePqCommand(FILESYSTEM* fs, const char** parts, int n, char* reply) {
  if (n < 2) return false;
  const char* a = parts[1];
  const char* b = n >= 3 ? parts[2] : "";

  // a watch-list change may rename or re-key a channel the PQ rules name;
  // the DMC filter handles the command itself
  if (strcmp(a, "watch") == 0) {
    _pq_stale = true;
    return false;
  }

  if (n == 3 && strcmp(a, "help") == 0 && strcmp(b, "pq") == 0) {
    strcpy(reply, PQ_HELP);
    return true;
  }

  // filter profile [apply]
  if (strcmp(a, "profile") == 0) {
    if (n == 2) {
      strcpy(reply, PQ_PROFILE_TEXT);
    } else if (n == 3 && strcmp(b, "apply") == 0) {
      applyProfile();
      save(fs);
      strcpy(reply, "> Filter: recommended profile applied");
    } else {
      strcpy(reply, "> Filter: syntax error 'filter profile [apply]'");
    }
    return true;
  }

  // filter hops unscoped [<type> <max|off>]
  if (strcmp(a, "hops") == 0 && strcmp(b, "unscoped") == 0) {
    if (n == 3) {
      formatUnscopedHops(reply);
    } else if (n == 5) {
      long type = pqNumber(parts[3]);
      long max = strcmp(parts[4], "off") == 0 ? PQ_HOPS_SAME : pqNumber(parts[4]);
      if (type < 0 || type >= PAYLOAD_TYPE_COUNT) {
        strcpy(reply, "> Filter: error <type> range is 0-11");
      } else if (max != PQ_HOPS_SAME && (max < 0 || max > 64)) {
        strcpy(reply, "> Filter: error <max_hops> range is 0-64, or off");
      } else {
        _pq.hops_unscoped[type] = (uint8_t)max;
        savePq(fs);
        strcpy(reply, "> Filter: OK");
      }
    } else {
      strcpy(reply, "> Filter: syntax error 'filter hops unscoped [<type> <max_hops|off>]'");
    }
    return true;
  }

  // filter hops scope ...
  if (strcmp(a, "hops") == 0 && strcmp(b, "scope") == 0) {
    handleScopeHopsCommand(fs, parts, n, reply);
    return true;
  }

  // filter multipart [on|off]
  if (strcmp(a, "multipart") == 0) {
    if (n == 2) {
      snprintf(reply, FILTER_REPLY_SIZE, "> Filter: multipart check %s, drops %lu", _pq.multipart ? "on" : "off",
               (unsigned long)_pqc.multipart);
    } else if (n == 3 && (strcmp(b, "on") == 0 || strcmp(b, "off") == 0)) {
      _pq.multipart = strcmp(b, "on") == 0;
      savePq(fs);
      onOff(reply, "multipart check", _pq.multipart);
    } else {
      strcpy(reply, "> Filter: syntax error 'filter multipart [on | off]'");
    }
    return true;
  }

  // filter key ...
  if (strcmp(a, "key") == 0) {
    if (n == 2) {
      strcpy(reply, PQ_KEY_HELP);
    } else if (n == 3 && strcmp(b, "list") == 0) {
      formatKeys(reply);
    } else if (n == 3 && strcmp(b, "clear") == 0) {
      memset(_pq.keys, 0, sizeof(_pq.keys));
      memset(_key_last, 0, sizeof(_key_last));
      savePq(fs);
      strcpy(reply, "> Filter: keys cleared");
    } else if ((n == 4 || n == 5) && strcmp(b, "add") == 0) {
      uint8_t pre[PQ_KEY_PREFIX];
      uint8_t len = 0;
      long secs = n == 5 ? pqNumber(parts[4]) : 0;
      if (!Pq::parseKeyPrefix(parts[3], pre, &len)) {
        strcpy(reply, "> Filter: error <hex> is 8-64 hex digits");
      } else if (secs < 0 || secs > 65535) {
        strcpy(reply, "> Filter: error <secs> range is 0-65535");
      } else {
        int i = Pq::addKeyRule(_pq.keys, pre, len, (uint16_t)secs);
        if (i < 0) {
          strcpy(reply, "> Filter: error key list full");
        } else {
          _key_last[i] = 0;
          savePq(fs);
          strcpy(reply, "> Filter: OK");
        }
      }
    } else if (n == 4 && strcmp(b, "remove") == 0) {
      uint8_t pre[PQ_KEY_PREFIX];
      uint8_t len = 0;
      if (Pq::parseKeyPrefix(parts[3], pre, &len) && Pq::removeKeyRule(_pq.keys, pre, len)) {
        savePq(fs);
        strcpy(reply, "> Filter: OK");
      } else {
        strcpy(reply, "> Filter: error no such key");
      }
    } else {
      strcpy(reply, PQ_KEY_HELP);
    }
    return true;
  }

  // filter stats key | pq
  if (strcmp(a, "stats") == 0 && n == 3 && strcmp(b, "key") == 0) {
    formatKeys(reply);
    return true;
  }
  if (strcmp(a, "stats") == 0 && n == 3 && strcmp(b, "pq") == 0) {
    formatPqStats(reply);
    return true;
  }

  if (strcmp(a, "stats") == 0 && n == 3 && strcmp(b, "loop") == 0) {
    snprintf(reply, FILTER_REPLY_SIZE, "> Loop check %s: dropped %lu", _pq.loop_check ? "on" : "off",
             (unsigned long)_pqc.loop);
    return true;
  }
  if (strcmp(a, "stats") == 0 && n == 3 && strcmp(b, "forged") == 0) {
    if (FilterForged::count(_pq.forged) == 0) {
      strcpy(reply, "> Filter: forged list empty, inactive");
    } else {
      snprintf(reply, FILTER_REPLY_SIZE, "> Forged: %d hashes, run %u, dropped %lu", FilterForged::count(_pq.forged),
               (unsigned)_pq.forged.run, (unsigned long)_pqc.forged);
    }
    return true;
  }
  if (strcmp(a, "air") == 0) {
    handleAirCommand(fs, parts, n, reply);
    return true;
  }
  if (strcmp(a, "forged") == 0) {
    handleForgedCommand(fs, parts, n, reply);
    return true;
  }

  // filter loop [on | off]
  if (strcmp(a, "loop") == 0) {
    if (n > 3 || (n == 3 && strcmp(b, "on") != 0 && strcmp(b, "off") != 0)) {
      strcpy(reply, "> Filter: syntax error 'filter loop <on | off>'");
      return true;
    }
    if (n == 3) {
      _pq.loop_check = strcmp(b, "on") == 0;
      savePq(fs);
    }
    sprintf(reply, "> Filter: loop check %s", _pq.loop_check ? "on" : "off");
    return true;
  }

  // filter path first [<1-3> | off]
  if (strcmp(a, "path") == 0 && n >= 3 && strcmp(b, "first") == 0) {
    long first = n < 4 ? _pq.path_first : strcmp(parts[3], "off") == 0 ? 0 : pqNumber(parts[3]);
    if (first < 0 || first > FILTER_PATH_FIRST_MAX) {
      strcpy(reply, "> Filter: error path first is 1-3 or off");
      return true;
    }
    if (n >= 4) {
      _pq.path_first = (uint8_t)first;
      savePq(fs);
    }
    formatPathFirst(reply);
    return true;
  }

  if (strcmp(a, "stats") == 0 && n == 4 && strcmp(b, "air") == 0 && strcmp(parts[3], "gate") == 0) {
    formatAirGateStats(reply);
    return true;
  }

  // filter stats power, filter power <mA|off>
  if (strcmp(a, "stats") == 0 && n == 3 && strcmp(b, "power") == 0) {
    formatPower(reply);
    return true;
  }
  if (strcmp(a, "power") == 0) {
    if (n == 2) {
      formatPower(reply);
    } else {
      long ma = strcmp(b, "off") == 0 ? 0 : pqNumber(b);
      if (n != 3 || ma < 0 || ma > PQ_TX_MA_MAX) {
        strcpy(reply, "> Filter: error <mA> range is 1-2000, or off for the default");
      } else {
        _pq.tx_ma = (uint16_t)ma;
        savePq(fs);
        strcpy(reply, "> Filter: OK");
      }
    }
    return true;
  }

  // filter lowbat [<mV> <resume mV> | off]
  if (strcmp(a, "lowbat") == 0) {
    if (n == 2) {
      formatLowbat(reply);
    } else if (n == 3 && strcmp(b, "off") == 0) {
      _pq.lowbat_mv = 0;
      _pq.lowbat_resume = 0;
      _low.reset(_uptime);
      savePq(fs);
      strcpy(reply, "> Filter: OK");
    } else if (n == 4) {
      long low = pqNumber(parts[2]);
      long resume = pqNumber(parts[3]);
      if (low < 0 || low > 65535 || resume < 0 || resume > 65535 ||
          !BatteryGate::validThresholds((uint16_t)low, (uint16_t)resume)) {
        strcpy(reply, "> Filter: error <mV> is 2000 or more, <resume mV> above it, at most 30000");
      } else {
        _pq.lowbat_mv = (uint16_t)low;
        _pq.lowbat_resume = (uint16_t)resume;
        _low.reset(_uptime);
        savePq(fs);
        strcpy(reply, "> Filter: OK");
      }
    } else {
      strcpy(reply, "> Filter: syntax error 'filter lowbat [<mV> <resume mV> | off]'");
    }
    return true;
  }

  // filter flow unknown [<burst> <secs> | off]
  if (strcmp(a, "flow") == 0 && strcmp(b, "unknown") == 0) {
    if (n == 3) {
      formatUnknown(reply);
    } else if (n == 4 && strcmp(parts[3], "off") == 0) {
      _pq.unknown_burst = 0;
      initUnknown();
      savePq(fs);
      strcpy(reply, "> Filter: OK");
    } else if (n == 5) {
      long burst = pqNumber(parts[3]);
      long secs = pqNumber(parts[4]);
      if (burst < 0 || burst > FLOW_MAX_BURST) {
        strcpy(reply, "> Filter: error <burst> range is 0-255");
      } else if (secs < 1 || secs > FLOW_MAX_SECS) {
        strcpy(reply, "> Filter: error <secs> range is 1-3600");
      } else {
        _pq.unknown_burst = (uint8_t)burst;
        _pq.unknown_secs = (uint16_t)secs;
        _unknown.clear();
        initUnknown();
        savePq(fs);
        strcpy(reply, "> Filter: OK");
      }
    } else {
      strcpy(reply, "> Filter: syntax error 'filter flow unknown [<burst> <secs> | off]'");
    }
    return true;
  }

  // filter flow dead txt ... | flood | all
  if (strcmp(a, "flow") == 0 && strcmp(b, "dead") == 0 && n >= 4) {
    if (strcmp(parts[3], "txt") == 0) {
      handleDeadTxtCommand(fs, parts, n, reply);
      return true;
    }
    if (n == 4 && (strcmp(parts[3], "flood") == 0 || strcmp(parts[3], "all") == 0)) {
      _pq.dead_flood_only = strcmp(parts[3], "flood") == 0;
      _dead.clear();
      savePq(fs);
      strcpy(reply, "> Filter: OK");
      return true;
    }
  }

  // filter flow sweep | dead
  if (strcmp(a, "flow") == 0 && (strcmp(b, "sweep") == 0 || strcmp(b, "dead") == 0)) {
    bool sweep = strcmp(b, "sweep") == 0;
    uint8_t& count = sweep ? _pq.sweep_targets : _pq.dead_after;
    uint16_t& mins = sweep ? _pq.sweep_mins : _pq.dead_mins;
    if (n == 3) {
      if (sweep) {
        snprintf(reply, FILTER_REPLY_SIZE, "> Filter: flow sweep %u targets per %u min%s, drops %lu, keys %d",
                 (unsigned)count, (unsigned)mins, count ? "" : " (off)", (unsigned long)_pqc.sweep, _sweep.count());
      } else {
        snprintf(reply, FILTER_REPLY_SIZE, "> Filter: flow dead after %u unanswered, 1 per %u min%s%s, drops %lu, dead %d",
                 (unsigned)count, (unsigned)mins, count ? "" : " (off)", _pq.dead_flood_only ? ", floods only" : "",
                 (unsigned long)_pqc.dead, _dead.dead(count));
      }
    } else if (n == 4 && strcmp(parts[3], "off") == 0) {
      count = 0;
      savePq(fs);
      strcpy(reply, "> Filter: OK");
    } else if (n == 5) {
      long c = pqNumber(parts[3]);
      long m = pqNumber(parts[4]);
      long cmax = sweep ? PQ_SWEEP_MAX_TARGETS : 255;
      if (c < 0 || c > cmax) {
        snprintf(reply, FILTER_REPLY_SIZE, "> Filter: error <%s> range is 0-%ld", sweep ? "targets" : "requests", cmax);
      } else if (m < 1 || m > PQ_MAX_MINUTES) {
        strcpy(reply, "> Filter: error <minutes> range is 1-1440");
      } else {
        count = (uint8_t)c;
        mins = (uint16_t)m;
        if (sweep) _sweep.clear(); else _dead.clear();
        savePq(fs);
        strcpy(reply, "> Filter: OK");
      }
    } else {
      snprintf(reply, FILTER_REPLY_SIZE, "> Filter: syntax error 'filter flow %s [<%s> <minutes> | off]'", b,
               sweep ? "targets" : "requests");
    }
    return true;
  }

  // filter discover [<max> <secs> | off]
  if (strcmp(a, "discover") == 0) {
    if (n == 2) {
      snprintf(reply, FILTER_REPLY_SIZE, "> Filter: discover replies %u per %us%s, held %lu", (unsigned)_pq.discover_max,
               (unsigned)_pq.discover_secs, _pq.discover_max ? "" : " (off)", (unsigned long)_pqc.discover);
    } else if (n == 3 && strcmp(b, "off") == 0) {
      _pq.discover_max = 0;
      savePq(fs);
      strcpy(reply, "> Filter: OK");
    } else if (n == 4) {
      long m = pqNumber(parts[2]);
      long s = pqNumber(parts[3]);
      if (m < 0 || m > 60) {
        strcpy(reply, "> Filter: error <max> range is 0-60");
      } else if (s < 1 || s > 3600) {
        strcpy(reply, "> Filter: error <secs> range is 1-3600");
      } else {
        _pq.discover_max = (uint8_t)m;
        _pq.discover_secs = (uint16_t)s;
        savePq(fs);
        strcpy(reply, "> Filter: OK");
      }
    } else {
      strcpy(reply, "> Filter: syntax error 'filter discover [<max> <secs> | off]'");
    }
    return true;
  }

  // filter channel scope ...
  if (strcmp(a, "channel") == 0 && strcmp(b, "scope") == 0) {
    handleScopeCommand(fs, parts, n, reply);
    return true;
  }

  // filter channel only ...
  if (strcmp(a, "channel") == 0 && strcmp(b, "only") == 0) {
    if (n == 3) {
      formatOnly(reply);
    } else if (n == 4 && strcmp(parts[3], "off") == 0) {
      _pq.channel_only_on = false;
      savePq(fs);
      strcpy(reply, "> Filter: channel only off");
    } else if (n == 4) {
      char list[PQ_CHANNEL_ONLY][PQ_CHANNEL_NAME];
      if (!Pq::parseOnlyList(parts[3], list)) {
        strcpy(reply, "> Filter: error <channels> is a comma list of up to 8 channels");
        return true;
      }
      for (int i = 0; i < PQ_CHANNEL_ONLY; i++) {
        mesh::GroupChannel gc;
        if (list[i][0] != '\0' && !resolveChannelKey(list[i], &gc)) {
          snprintf(reply, FILTER_REPLY_SIZE, "> Filter: error unknown channel %s", list[i]);
          return true;
        }
      }
      memcpy(_pq.channel_only, list, sizeof(list));
      _pq.channel_only_on = true;
      resolvePqChannels();
      savePq(fs);
      strcpy(reply, "> Filter: channel only on");
    } else {
      strcpy(reply, PQ_CHANNEL_ONLY_HELP);
    }
    return true;
  }

  // filter advert time [on | off | <skew minutes>]
  if (strcmp(a, "advert") == 0 && strcmp(b, "time") == 0) {
    if (n == 3) {
      snprintf(reply, FILTER_REPLY_SIZE, "> Filter: advert time check %s, skew %u min, replays %lu, future %lu",
               _pq.advert_time ? "on" : "off", (unsigned)_pq.advert_skew_mins, (unsigned long)_pqc.advert_replay,
               (unsigned long)_pqc.advert_future);
    } else if (n == 4 && (strcmp(parts[3], "on") == 0 || strcmp(parts[3], "off") == 0)) {
      _pq.advert_time = strcmp(parts[3], "on") == 0;
      if (!_pq.advert_time) _advtime.clear();
      savePq(fs);
      onOff(reply, "advert time check", _pq.advert_time);
    } else if (n == 4) {
      long m = pqNumber(parts[3]);
      if (m < 1 || m > ADVTIME_SKEW_MAX) {
        strcpy(reply, "> Filter: error <skew minutes> range is 1-10080");
      } else {
        _pq.advert_skew_mins = (uint16_t)m;
        savePq(fs);
        strcpy(reply, "> Filter: OK");
      }
    } else {
      strcpy(reply, "> Filter: syntax error 'filter advert time [on | off | <skew minutes>]'");
    }
    return true;
  }

  return false;
}
