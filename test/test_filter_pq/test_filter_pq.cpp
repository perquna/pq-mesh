#include <gtest/gtest.h>

#include <memory>
#include <string>

// The PQ-mesh policies wired into the repeater filter: commands, persistence
// in their own prefs file, and where each check sits in allowPacketForward().
#include <helpers/ChannelDetails.h>
#include "../../examples/simple_repeater/Filter.h"

mesh::Identity::Identity() { memset(pub_key, 0, sizeof(pub_key)); }

namespace {

const uint32_t NOW_2026 = 1797000000UL;

class FixedClock : public mesh::RTCClock {
  uint32_t _now = NOW_2026;
public:
  uint32_t getCurrentTime() override { return _now; }
  void setCurrentTime(uint32_t time) override { _now = time; }
};

mesh::Packet make(uint8_t route, uint8_t type, uint8_t hops = 0) {
  mesh::Packet p;
  p.header = route | (type << PH_TYPE_SHIFT);
  p.setPathHashSizeAndCount(1, hops);
  memset(p.path, 0, sizeof(p.path));
  for (int i = 0; i < hops; i++) p.path[i] = (uint8_t)(0xA0 + i);
  memset(p.payload, 0, sizeof(p.payload));
  memset(p.transport_codes, 0, sizeof(p.transport_codes));
  p.payload_len = 20;
  p._snr = 40;
  if (route == ROUTE_TYPE_TRANSPORT_FLOOD) p.transport_codes[0] = 0x1234;   // a real region
  return p;
}

mesh::Packet req(uint8_t dst, uint8_t src, uint8_t route, uint8_t hops = 0) {
  mesh::Packet p = make(route, PAYLOAD_TYPE_REQ, hops);
  p.payload[0] = dst;
  p.payload[1] = src;
  return p;
}

mesh::Packet reply(uint8_t dst, uint8_t src) {
  mesh::Packet p = make(ROUTE_TYPE_DIRECT, PAYLOAD_TYPE_RESPONSE);
  p.payload[0] = dst;
  p.payload[1] = src;
  return p;
}

mesh::Packet login(uint8_t dst, uint8_t key_first, uint8_t route = ROUTE_TYPE_FLOOD, uint8_t hops = 0) {
  mesh::Packet p = make(route, PAYLOAD_TYPE_ANON_REQ, hops);
  p.payload[0] = dst;
  for (int i = 0; i < PUB_KEY_SIZE; i++) p.payload[1 + i] = (uint8_t)(key_first + i);
  p.payload_len = 1 + PUB_KEY_SIZE + 16;
  return p;
}

mesh::Packet advert(uint8_t key_first, uint32_t ts, uint8_t hops = 1) {
  mesh::Packet p = make(ROUTE_TYPE_FLOOD, PAYLOAD_TYPE_ADVERT, hops);
  for (int i = 0; i < PUB_KEY_SIZE; i++) p.payload[i] = (uint8_t)(key_first + i);
  memcpy(&p.payload[PUB_KEY_SIZE], &ts, 4);
  p.payload_len = PUB_KEY_SIZE + 4 + 64 + 6;
  return p;
}

// A real group text on `channel` (Public or #name), so the MAC checks out.
mesh::Packet groupText(const char* channel, uint8_t route = ROUTE_TYPE_FLOOD, uint8_t type = PAYLOAD_TYPE_GRP_TXT) {
  mesh::GroupChannel gc;
  Filter::getChannelHash(channel, &gc);
  mesh::Packet p = make(route, type, 2);
  uint8_t plain[32] = {};
  uint32_t ts = NOW_2026;
  memcpy(plain, &ts, 4);
  const char* text = "Bob: hello";
  memcpy(&plain[5], text, strlen(text));
  p.payload[0] = gc.hash[0];
  int len = mesh::Utils::encryptThenMAC(gc.secret, &p.payload[1], plain, 5 + (int)strlen(text));
  p.payload_len = 1 + len;
  if (route == ROUTE_TYPE_TRANSPORT_FLOOD) p.transport_codes[0] = 0x1234;
  return p;
}

struct AclMirror {
  FILESYSTEM* fs;
  ClientInfo clients[MAX_CLIENTS];
  int num_clients;
};
static_assert(sizeof(AclMirror) == sizeof(ClientACL), "ClientACL layout changed: update AclMirror");

void addClient(ClientACL& acl, uint8_t first_byte, uint8_t perms) {
  AclMirror* m = reinterpret_cast<AclMirror*>(&acl);
  ClientInfo& c = m->clients[m->num_clients++];
  memset(&c, 0, sizeof(c));
  for (int i = 0; i < PUB_KEY_SIZE; i++) c.id.pub_key[i] = (uint8_t)(first_byte + i);
  c.permissions = perms;
}

class PqFilterTest : public ::testing::Test {
protected:
  ClientACL acl;
  FixedClock clock;
  FsMock fs{true};
  std::unique_ptr<Filter> filter;

  void SetUp() override {
    g_mock_millis = 1000;
    filter.reset(new Filter(acl, clock));
    ASSERT_TRUE(filter->load(&fs));
    run("filter on");
  }

  std::string run(const char* cmd) {
    char buf[128];
    char out[FILTER_REPLY_SIZE] = "";
    strncpy(buf, cmd, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    filter->handleCommand(&fs, buf, out);
    return out;
  }

  bool pass(const mesh::Packet& p) { return filter->allowPacketForward(&p); }

  int forward(const mesh::Packet& p, int n, uint32_t gap_ms) {
    int ok = 0;
    for (int i = 0; i < n; i++) {
      if (pass(p)) ok++;
      g_mock_millis += gap_ms;
    }
    return ok;
  }

  void reload() {
    filter.reset(new Filter(acl, clock));
    ASSERT_TRUE(filter->load(&fs));
  }
};

bool contains(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

}  // namespace

// ---- nothing changes until a policy is switched on ------------------------------------

TEST_F(PqFilterTest, DefaultsChangeNothing) {
  run("filter rate 0 0 60");
  run("filter rate 7 0 60");
  run("filter rate 4 0 60");
  run("filter rate 5 0 60");
  EXPECT_EQ(30, forward(req(0x50, 0x47, ROUTE_TYPE_FLOOD, 1), 30, 60000));
  EXPECT_EQ(30, forward(login(0x3B, 0x29), 30, 30000));
  EXPECT_EQ(5, forward(advert(0x20, NOW_2026), 5, 1000));
  EXPECT_EQ(5, forward(groupText("#lt"), 5, 1000));
  EXPECT_TRUE(filter->allowDiscoverReply());
  EXPECT_EQ("> PQ drops: none",
            run("filter stats pq"));
}

TEST_F(PqFilterTest, FilterOffBypassesEverything) {
  run("filter key add 0b0c0d0e");
  run("filter off");
  EXPECT_TRUE(pass(login(0x50, 0x0B)));
}

// ---- unscoped hop limits -------------------------------------------------------------

TEST_F(PqFilterTest, UnscopedHopsLimitOnlyUnscopedFloods) {
  EXPECT_EQ("> Filter: OK", run("filter hops unscoped 0 1"));
  run("filter rate 0 0 60");
  EXPECT_TRUE(pass(req(0x50, 0x47, ROUTE_TYPE_FLOOD, 0)));
  EXPECT_FALSE(pass(req(0x50, 0x48, ROUTE_TYPE_FLOOD, 1)));
  EXPECT_TRUE(pass(req(0x50, 0x49, ROUTE_TYPE_TRANSPORT_FLOOD, 4)));
  EXPECT_TRUE(pass(req(0x50, 0x4A, ROUTE_TYPE_DIRECT, 4)));
  EXPECT_TRUE(contains(run("filter hops unscoped"), "00: 1 drops 1"));
}

TEST_F(PqFilterTest, UnscopedHopsOffAndErrors) {
  run("filter hops unscoped 7 0");
  EXPECT_EQ("> Filter: OK", run("filter hops unscoped 7 off"));
  EXPECT_TRUE(contains(run("filter hops unscoped"), "none (same as filter hops)"));
  EXPECT_EQ("> Filter: error <type> range is 0-11", run("filter hops unscoped 12 1"));
  EXPECT_EQ("> Filter: error <max_hops> range is 0-64, or off", run("filter hops unscoped 0 65"));
  EXPECT_EQ("> Filter: syntax error 'filter hops unscoped [<type> <max_hops|off>]'", run("filter hops unscoped 0"));
}

TEST_F(PqFilterTest, PlainHopsCommandIsUnchanged) {
  EXPECT_EQ("> Filter: OK", run("filter hops 0 3"));
  EXPECT_EQ("> Filter: syntax error 'filter hops <type> <max_hops>'", run("filter hops 0"));
}

// ---- multipart -----------------------------------------------------------------------

TEST_F(PqFilterTest, MultipartCheckAppliesTheWrappedTypesHopLimit) {
  run("filter hops 6 0");
  run("filter rate 10 0 60");
  mesh::Packet m = make(ROUTE_TYPE_FLOOD, PAYLOAD_TYPE_MULTIPART, 1);
  m.payload[0] = (1 << 4) | PAYLOAD_TYPE_GRP_DATA;
  EXPECT_TRUE(pass(m)) << "off by default";
  EXPECT_EQ("> Filter: multipart check on", run("filter multipart on"));
  EXPECT_FALSE(pass(m));
  mesh::Packet ack = make(ROUTE_TYPE_FLOOD, PAYLOAD_TYPE_MULTIPART, 1);
  ack.payload[0] = (1 << 4) | PAYLOAD_TYPE_ACK;
  EXPECT_TRUE(pass(ack));
  EXPECT_EQ("> Filter: multipart check on, drops 1", run("filter multipart"));
}

// ---- full keys -------------------------------------------------------------------------

TEST_F(PqFilterTest, KeyBlockDropsAdvertsAndLoginsFloodAndDirect) {
  EXPECT_EQ("> Filter: OK", run("filter key add 0b0c0d0e"));
  EXPECT_FALSE(pass(advert(0x0B, NOW_2026)));
  EXPECT_FALSE(pass(login(0x50, 0x0B)));
  EXPECT_FALSE(pass(login(0x50, 0x0B, ROUTE_TYPE_DIRECT)));
  EXPECT_TRUE(pass(login(0x50, 0x29)));
  EXPECT_TRUE(contains(run("filter key list"), "0B0C0D0E block x3"));
}

TEST_F(PqFilterTest, KeyThrottleOnePerWindow) {
  run("filter key add 0b0c0d0e 3600");
  EXPECT_EQ(1, forward(login(0x50, 0x0B, ROUTE_TYPE_DIRECT), 10, 60000));
  g_mock_millis += 3600 * 1000;
  EXPECT_TRUE(pass(login(0x50, 0x0B, ROUTE_TYPE_DIRECT)));
}

TEST_F(PqFilterTest, KeyRuleBeatsTheAccessList) {
  addClient(acl, 0x0B, PERM_ACL_ADMIN);
  run("filter key add 0b0c0d0e");
  EXPECT_FALSE(pass(login(0x50, 0x0B)));
}

TEST_F(PqFilterTest, KeyCommands) {
  EXPECT_EQ("> filter key [ list | clear | add <hex 8-64> [secs 0-65535] | remove <hex> ]", run("filter key"));
  EXPECT_EQ("> Filter: error <hex> is 8-64 hex digits", run("filter key add 0b0c"));
  EXPECT_EQ("> Filter: error <secs> range is 0-65535", run("filter key add 0b0c0d0e 70000"));
  EXPECT_EQ("> Filter: error no such key", run("filter key remove 0b0c0d0e"));
  run("filter key add 0b0c0d0e");
  EXPECT_EQ("> Filter: OK", run("filter key remove 0B0C0D0E"));
  run("filter key add 0b0c0d0e");
  EXPECT_EQ("> Filter: keys cleared", run("filter key clear"));
  EXPECT_EQ("> Keys 0/16", run("filter key list"));
  EXPECT_EQ("> Keys 0/16", run("filter stats key"));
}

// ---- cross-target login budget -----------------------------------------------------------

TEST_F(PqFilterTest, SweepBudgetHoldsNewTargets) {
  run("filter rate 7 0 60");
  EXPECT_EQ("> Filter: OK", run("filter flow sweep 3 60"));
  int ok = 0;
  for (int t = 0; t < 10; t++) {
    if (pass(login((uint8_t)(0x10 + t), 0x0B, ROUTE_TYPE_DIRECT))) ok++;
    g_mock_millis += 20000;
  }
  EXPECT_EQ(3, ok);
  EXPECT_TRUE(contains(run("filter flow sweep"), "3 targets per 60 min, drops 7, keys 1"));
}

TEST_F(PqFilterTest, SweepSparesTheAccessList) {
  addClient(acl, 0x0B, PERM_ACL_ADMIN);
  run("filter rate 7 0 60");
  run("filter flow sweep 2 60");
  int ok = 0;
  for (int t = 0; t < 6; t++) ok += pass(login((uint8_t)(0x10 + t), 0x0B, ROUTE_TYPE_DIRECT)) ? 1 : 0;
  EXPECT_EQ(6, ok);
}

TEST_F(PqFilterTest, SweepCommands) {
  EXPECT_TRUE(contains(run("filter flow sweep"), "(off)"));
  EXPECT_EQ("> Filter: error <targets> range is 0-16", run("filter flow sweep 17 60"));
  EXPECT_EQ("> Filter: error <minutes> range is 1-1440", run("filter flow sweep 3 0"));
  run("filter flow sweep 3 60");
  EXPECT_EQ("> Filter: OK", run("filter flow sweep off"));
  EXPECT_TRUE(contains(run("filter flow sweep"), "(off)"));
  EXPECT_EQ("> Filter: syntax error 'filter flow sweep [<targets> <minutes> | off]'", run("filter flow sweep 3"));
}

TEST_F(PqFilterTest, FlowStatusAndOtherFlowCommandsAreUnchanged) {
  EXPECT_EQ("> Filter: flow off, direct off, req 3/60s, conv 6/20s, group 10/12s, anon 4/150s, 0/128 flows",
            run("filter flow"));
  EXPECT_EQ("> Filter: flow acl x4, trusted drops 0", run("filter flow acl"));
}

// ---- dead targets ------------------------------------------------------------------------

TEST_F(PqFilterTest, DeadTargetHeldToOnePerWindowUntilAReply) {
  run("filter rate 0 0 60");
  EXPECT_EQ("> Filter: OK", run("filter flow dead 5 60"));
  mesh::Packet poll = req(0x50, 0x47, ROUTE_TYPE_FLOOD, 1);
  EXPECT_EQ(5, forward(poll, 5, 10 * 60000)) << "not dead yet";
  EXPECT_TRUE(pass(poll)) << "the hourly probe";
  g_mock_millis += 10 * 60000;
  EXPECT_FALSE(pass(poll));
  EXPECT_TRUE(contains(run("filter flow dead"), "drops 1, dead 1"));
  EXPECT_TRUE(pass(reply(0x47, 0x50))) << "the reply itself passes";
  EXPECT_TRUE(pass(poll)) << "and clears the flow";
}

TEST_F(PqFilterTest, DeadTargetAlsoDirect) {
  run("filter flow dead 3 60");
  mesh::Packet poll = req(0x50, 0x47, ROUTE_TYPE_DIRECT);
  EXPECT_EQ(4, forward(poll, 10, 60000));
}

TEST_F(PqFilterTest, DeadTargetCommands) {
  EXPECT_TRUE(contains(run("filter flow dead"), "(off)"));
  EXPECT_EQ("> Filter: error <requests> range is 0-255", run("filter flow dead 300 60"));
  EXPECT_EQ("> Filter: OK", run("filter flow dead off"));
}

// ---- discovery replies -------------------------------------------------------------------

TEST_F(PqFilterTest, DiscoverReplyLimit) {
  EXPECT_EQ("> Filter: OK", run("filter discover 1 60"));
  EXPECT_TRUE(filter->allowDiscoverReply());
  EXPECT_FALSE(filter->allowDiscoverReply());
  g_mock_millis += 60000;
  EXPECT_TRUE(filter->allowDiscoverReply());
  EXPECT_EQ("> Filter: discover replies 1 per 60s, held 1", run("filter discover"));
  run("filter dryrun on");
  EXPECT_TRUE(filter->allowDiscoverReply()) << "dry-run counts but replies";
  EXPECT_EQ("> Filter: error <max> range is 0-60", run("filter discover 61 60"));
  EXPECT_EQ("> Filter: error <secs> range is 1-3600", run("filter discover 1 0"));
  EXPECT_EQ("> Filter: OK", run("filter discover off"));
  EXPECT_TRUE(contains(run("filter discover"), "(off)"));
}

// ---- channel scope rules and the allowlist -----------------------------------------------

TEST_F(PqFilterTest, ScopeRuleKeepsAChannelInItsRegions) {
  run("filter rate 5 0 60");
  EXPECT_EQ("> Filter: OK", run("filter channel scope #lt lt,vno"));
  filter->setPacketRegion("lt");
  EXPECT_TRUE(pass(groupText("#lt", ROUTE_TYPE_TRANSPORT_FLOOD)));
  filter->setPacketRegion("eu");
  EXPECT_FALSE(pass(groupText("#lt", ROUTE_TYPE_TRANSPORT_FLOOD)));
  filter->setPacketRegion("*");
  EXPECT_FALSE(pass(groupText("#lt"))) << "unscoped is not listed";
  filter->setPacketRegion("eu");
  EXPECT_TRUE(pass(groupText("#other", ROUTE_TYPE_TRANSPORT_FLOOD))) << "other channels untouched";
  EXPECT_TRUE(contains(run("filter channel scope"), "#lt: lt,vno"));
}

TEST_F(PqFilterTest, ScopeRuleAppliesToGroupDataToo) {
  run("filter rate 6 0 60");
  run("filter channel scope Public lt");
  filter->setPacketRegion("eu");
  EXPECT_FALSE(pass(groupText("Public", ROUTE_TYPE_TRANSPORT_FLOOD, PAYLOAD_TYPE_GRP_DATA)));
}

TEST_F(PqFilterTest, ScopeNoneBlocksAChannelAndStarMeansUnscoped) {
  run("filter rate 5 0 60");
  run("filter channel scope #bots none");
  filter->setPacketRegion("*");
  EXPECT_FALSE(pass(groupText("#bots")));
  run("filter channel scope #bots *");
  EXPECT_TRUE(pass(groupText("#bots")));
  filter->setPacketRegion("lt");
  EXPECT_FALSE(pass(groupText("#bots", ROUTE_TYPE_TRANSPORT_FLOOD)));
}

TEST_F(PqFilterTest, ScopeRuleOnAPrivateChannelByItsWatchLabel) {
  run("filter rate 5 0 60");
  ASSERT_TRUE(contains(run("filter watch add club 000102030405060708090a0b0c0d0e0f"), "added"));
  EXPECT_EQ("> Filter: OK", run("filter channel scope club lt"));
  mesh::GroupChannel gc;
  memset(&gc, 0, sizeof(gc));
  for (int i = 0; i < 16; i++) gc.secret[i] = (uint8_t)i;
  mesh::Utils::sha256(gc.hash, sizeof(gc.hash), gc.secret, 16);
  mesh::Packet p = make(ROUTE_TYPE_TRANSPORT_FLOOD, PAYLOAD_TYPE_GRP_TXT, 2);
  uint8_t plain[16] = { 1, 2, 3, 4, 0, 'A', ':', ' ', 'h', 'i' };
  p.payload[0] = gc.hash[0];
  p.payload_len = 1 + mesh::Utils::encryptThenMAC(gc.secret, &p.payload[1], plain, 10);
  filter->setPacketRegion("eu");
  EXPECT_FALSE(pass(p));
  filter->setPacketRegion("lt");
  EXPECT_TRUE(pass(p));
  EXPECT_FALSE(contains(run("filter channel scope"), "000102")) << "never the key";
}

TEST_F(PqFilterTest, ScopeCommands) {
  EXPECT_EQ("> Filter: error channel is Public, #name or a watch label", run("filter channel scope club lt"));
  EXPECT_EQ("> Filter: error <regions> is a comma list of region names, * or scoped, or none",
            run("filter channel scope #lt lt,"));
  EXPECT_EQ("> Filter: error no such scope rule", run("filter channel scope #lt off"));
  run("filter channel scope #lt lt");
  EXPECT_EQ("> Filter: OK", run("filter channel scope #lt off"));
  EXPECT_TRUE(contains(run("filter channel scope"), "none"));
  EXPECT_EQ("> filter channel scope [ [hash] <channel> <region,...|*|scoped|none> | [hash] <channel> off ]", run("filter channel scope #lt"));
}

TEST_F(PqFilterTest, ChannelAllowlistDropsEveryOtherChannel) {
  run("filter rate 5 0 60");
  EXPECT_EQ("> Filter: channel only on", run("filter channel only Public,#lt"));
  EXPECT_TRUE(pass(groupText("Public")));
  EXPECT_TRUE(pass(groupText("#lt")));
  EXPECT_FALSE(pass(groupText("#random")));
  EXPECT_TRUE(contains(run("filter channel only"), "on, drops 1: Public,#lt"));
  EXPECT_EQ("> Filter: channel only off", run("filter channel only off"));
  EXPECT_TRUE(pass(groupText("#random")));
}

TEST_F(PqFilterTest, ChannelAllowlistErrors) {
  EXPECT_EQ("> Filter: error unknown channel club", run("filter channel only Public,club"));
  EXPECT_EQ("> Filter: error <channels> is a comma list of up to 8 channels", run("filter channel only a,,b"));
}

TEST_F(PqFilterTest, ChannelBlockCommandsAreUnchanged) {
  EXPECT_EQ("> Filter: channel #bots added", run("filter channel add #bots"));
  EXPECT_FALSE(pass(groupText("#bots")));
}

// ---- advert clock -----------------------------------------------------------------------

TEST_F(PqFilterTest, AdvertReplayAndFutureDates) {
  run("filter rate 4 0 60");
  EXPECT_EQ("> Filter: advert time check on", run("filter advert time on"));
  EXPECT_TRUE(pass(advert(0x20, NOW_2026)));
  EXPECT_FALSE(pass(advert(0x20, NOW_2026))) << "the same advert again: a replay";
  EXPECT_FALSE(pass(advert(0x20, NOW_2026 - 600)));
  EXPECT_TRUE(pass(advert(0x20, NOW_2026 + 600)));
  EXPECT_FALSE(pass(advert(0x30, NOW_2026 + 3 * 3600))) << "future-dated";
  EXPECT_EQ("> Filter: advert time check on, skew 60 min, replays 2, future 1", run("filter advert time"));
}

TEST_F(PqFilterTest, AdvertTimeCommands) {
  EXPECT_EQ("> Filter: OK", run("filter advert time 120"));
  EXPECT_EQ("> Filter: error <skew minutes> range is 1-10080", run("filter advert time 0"));
  EXPECT_EQ("> Filter: advert time check off", run("filter advert time off"));
  EXPECT_EQ("> Filter: OK", run("filter advert 40")) << "the DMC window is unchanged";
}

// ---- persistence ---------------------------------------------------------------------------

TEST_F(PqFilterTest, SettingsSurviveAReload) {
  run("filter hops unscoped 0 1");
  run("filter multipart on");
  run("filter key add 0b0c0d0e 3600");
  run("filter flow sweep 5 30");
  run("filter flow dead 7 90");
  run("filter discover 2 120");
  run("filter channel scope #lt lt");
  run("filter channel only Public,#lt");
  run("filter advert time on");
  reload();
  EXPECT_TRUE(contains(run("filter hops unscoped"), "00: 1"));
  EXPECT_EQ("> Filter: multipart check on, drops 0", run("filter multipart"));
  EXPECT_TRUE(contains(run("filter key list"), "0B0C0D0E 1/3600s"));
  EXPECT_TRUE(contains(run("filter flow sweep"), "5 targets per 30 min"));
  EXPECT_TRUE(contains(run("filter flow dead"), "after 7 unanswered, 1 per 90 min"));
  EXPECT_TRUE(contains(run("filter discover"), "2 per 120s"));
  EXPECT_TRUE(contains(run("filter channel scope"), "#lt: lt"));
  EXPECT_TRUE(contains(run("filter channel only"), "on"));
  EXPECT_TRUE(contains(run("filter advert time"), "check on"));
}

TEST_F(PqFilterTest, ScopeRulesOnWatchLabelsResolveAfterAReload) {
  run("filter watch add club 000102030405060708090a0b0c0d0e0f");
  run("filter channel scope club lt");
  reload();
  EXPECT_TRUE(contains(run("filter channel scope"), "club: lt"));
  EXPECT_FALSE(contains(run("filter channel scope"), "unknown"));
}

TEST_F(PqFilterTest, ResetRestoresTheDefaults) {
  run("filter key add 0b0c0d0e");
  run("filter flow sweep 5 30");
  run("filter reset");
  EXPECT_EQ("> Keys 0/16", run("filter key list"));
  EXPECT_TRUE(contains(run("filter flow sweep"), "(off)"));
  reload();
  EXPECT_EQ("> Keys 0/16", run("filter key list"));
}

TEST_F(PqFilterTest, AShortOrMissingFileLoadsDefaults) {
  run("filter flow dead 9 30");
  std::vector<uint8_t>& raw = fs.raw(PQ_PREFS_FILE);
  raw.resize(offsetof(PqPrefs, dead_after));
  reload();
  EXPECT_TRUE(contains(run("filter flow dead"), "(off)"));
}

TEST_F(PqFilterTest, AnOlderFilterPrefsFileStillLoadsThePqFile) {
  run("filter key add 0b0c0d0e");
  fs.raw(FILTER_PREFS_FILE).clear();
  reload();
  EXPECT_TRUE(contains(run("filter key list"), "0B0C0D0E"));
}

TEST_F(PqFilterTest, StatsClearClearsPqCounters) {
  run("filter key add 0b0c0d0e");
  pass(login(0x50, 0x0B));
  filter->resetStats();
  EXPECT_TRUE(contains(run("filter stats pq"), "none"));
}

TEST_F(PqFilterTest, DryRunCountsButForwards) {
  run("filter dryrun on");
  run("filter key add 0b0c0d0e");
  EXPECT_TRUE(pass(login(0x50, 0x0B)));
  EXPECT_TRUE(contains(run("filter stats pq"), "key 1"));
}

TEST_F(PqFilterTest, HelpTextsFitAndListTheNewCommands) {
  std::string h = run("filter help");
  EXPECT_TRUE(contains(h, "|key|multipart|discover]"));
  EXPECT_LE(h.size(), (size_t)FILTER_REPLY_SIZE - 1);
  EXPECT_TRUE(contains(run("filter stats"), "| key | pq ]"));
}

TEST_F(PqFilterTest, EveryReplyFitsTheBuffer) {
  for (int i = 0; i < PQ_KEY_COUNT; i++) {
    char cmd[64];
    snprintf(cmd, sizeof(cmd), "filter key add %02x0c0d0e0f101112 65535", i);
    run(cmd);
  }
  std::string keys = run("filter key list");
  EXPECT_LE(keys.size(), (size_t)FILTER_REPLY_SIZE - 1);
  EXPECT_TRUE(contains(keys, "..")) << "a cut list says so";
  EXPECT_LE(run("filter stats pq").size(), (size_t)FILTER_REPLY_SIZE - 1);
}

// ---- recommended profile -------------------------------------------------------------

namespace {

std::string cmd(Filter& f, FsMock& fs, const char* c) {
  char buf[128];
  char out[FILTER_REPLY_SIZE] = "";
  strncpy(buf, c, sizeof(buf) - 1);
  buf[sizeof(buf) - 1] = '\0';
  f.handleCommand(&fs, buf, out);
  return out;
}

void expectProfile(Filter& f, FsMock& fs) {
  EXPECT_TRUE(contains(cmd(f, fs, "filter"), "Filter on"));
  EXPECT_EQ("> Filter: dry-run off", cmd(f, fs, "filter dryrun"));
  std::string hops = cmd(f, fs, "filter hops");
  EXPECT_TRUE(contains(hops, "00: 12")) << hops;
  EXPECT_TRUE(contains(hops, "01: 12")) << hops;
  EXPECT_TRUE(contains(hops, "06: 0")) << hops;
  EXPECT_TRUE(contains(hops, "07: 12")) << hops;
  EXPECT_TRUE(contains(hops, "08: 12")) << hops;
  EXPECT_TRUE(contains(hops, "05: 32")) << hops;
  EXPECT_TRUE(contains(hops, "02: 8")) << hops;
  std::string rate = cmd(f, fs, "filter rate");
  EXPECT_TRUE(contains(rate, "08: 5,60,0")) << "rate limits stay at the defaults";
  std::string un = cmd(f, fs, "filter hops unscoped");
  EXPECT_TRUE(contains(un, "00: 2")) << un;
  EXPECT_TRUE(contains(un, "07: 2")) << un;
  EXPECT_EQ("> Filter: flow on, direct on, req 3/60s, conv 6/20s, group 10/12s, anon 4/150s, 0/128 flows",
            cmd(f, fs, "filter flow"));
  EXPECT_EQ("> Filter: flow acl x4, trusted drops 0", cmd(f, fs, "filter flow acl"));
  EXPECT_TRUE(contains(cmd(f, fs, "filter flow sweep"), "10 targets per 60 min"));
  EXPECT_TRUE(contains(cmd(f, fs, "filter flow dead"), "after 6 unanswered, 1 per 60 min, floods only"));
  EXPECT_TRUE(contains(cmd(f, fs, "filter flow dead txt"), "after 10 unanswered in 60 min, 1 per 30 min,"));
  EXPECT_TRUE(contains(un, "04: 3")) << un;
  EXPECT_TRUE(contains(cmd(f, fs, "filter flow unknown"), "(off)")) << "available, not in the profile";
  EXPECT_EQ("> Filter: lowbat off", cmd(f, fs, "filter lowbat"));
  EXPECT_TRUE(contains(cmd(f, fs, "filter advert"), "window 40h"));
  EXPECT_TRUE(contains(cmd(f, fs, "filter advert time"), "check on"));
  EXPECT_EQ("> Filter: malformed text scan on", cmd(f, fs, "filter malformed"));
  EXPECT_TRUE(contains(cmd(f, fs, "filter age"), "60"));
  EXPECT_EQ("> Filter: multipart check on, drops 0", cmd(f, fs, "filter multipart"));
  EXPECT_TRUE(contains(cmd(f, fs, "filter discover"), "4 per 120s"));
  EXPECT_EQ("> Keys 0/16", cmd(f, fs, "filter key list"));
  EXPECT_TRUE(contains(cmd(f, fs, "filter channel only"), "off"));
  EXPECT_EQ("> Filter: minimal 1 bytes path hash size", cmd(f, fs, "filter hash"));
}

}  // namespace

TEST(PqProfile, StockBuildsStartStock) {
  ClientACL acl;
  FixedClock clock;
  FsMock fs{true};
  Filter f(acl, clock);
  ASSERT_TRUE(f.load(&fs));
  EXPECT_TRUE(contains(cmd(f, fs, "filter"), "Filter off"));
}

TEST(PqProfile, AFreshInstallStartsWithTheProfile) {
  ClientACL acl;
  FixedClock clock;
  FsMock fs{true};
  Filter f(acl, clock);
  f.setFreshProfile(true);
  ASSERT_TRUE(f.load(&fs));
  expectProfile(f, fs);

  Filter again(acl, clock);   // and it is saved, so the next boot keeps it
  again.setFreshProfile(true);
  ASSERT_TRUE(again.load(&fs));
  expectProfile(again, fs);
}

TEST(PqProfile, ExistingSettingsAreNeverReplaced) {
  ClientACL acl;
  FixedClock clock;
  FsMock fs{true};
  {
    Filter old(acl, clock);
    ASSERT_TRUE(old.load(&fs));
    cmd(old, fs, "filter hops 0 1");   // an upgraded node, settings saved
  }
  Filter f(acl, clock);
  f.setFreshProfile(true);
  ASSERT_TRUE(f.load(&fs));
  EXPECT_TRUE(contains(cmd(f, fs, "filter"), "Filter off"));
  EXPECT_TRUE(contains(cmd(f, fs, "filter hops"), "00: 1"));
  EXPECT_TRUE(contains(cmd(f, fs, "filter flow sweep"), "(off)"));
}

TEST(PqProfile, OnlyPqSettingsAlsoCountAsConfigured) {
  ClientACL acl;
  FixedClock clock;
  FsMock fs{true};
  {
    Filter f(acl, clock);
    ASSERT_TRUE(f.load(&fs));
    cmd(f, fs, "filter key add 0b0c0d0e");
  }
  fs.raw(FILTER_PREFS_FILE).clear();
  fs.remove(FILTER_PREFS_FILE);
  Filter f(acl, clock);
  f.setFreshProfile(true);
  ASSERT_TRUE(f.load(&fs));
  EXPECT_TRUE(contains(cmd(f, fs, "filter"), "Filter off"));
}

TEST_F(PqFilterTest, ProfileCommands) {
  EXPECT_EQ("> Profile: hops 00/01/07/08 12,06 0; unscoped 00/07 2,04 3,05 8; flow+direct,sweep 10/60,dead 6/60,"
            "txt 10/60/30; disc 4/120; adv 40h+time; loop; malf; age 60",
            run("filter profile"));
  run("filter key add 0b0c0d0e");
  EXPECT_EQ("> Filter: recommended profile applied", run("filter profile apply"));
  expectProfile(*filter, fs);
  reload();
  expectProfile(*filter, fs);
  EXPECT_EQ("> Filter: syntax error 'filter profile [apply]'", run("filter profile now"));
}

TEST_F(PqFilterTest, ResetAfterTheProfileGoesBackToStock) {
  run("filter profile apply");
  run("filter reset");
  EXPECT_TRUE(contains(run("filter"), "Filter off"));
  EXPECT_TRUE(contains(run("filter hops unscoped"), "none"));
}

TEST_F(PqFilterTest, ProfileStopsWhatItShould) {
  run("filter profile apply");
  EXPECT_FALSE(pass(groupText("Public", ROUTE_TYPE_FLOOD, PAYLOAD_TYPE_GRP_DATA))) << "GRP_DATA beyond 0 hops";
  EXPECT_FALSE(pass(req(0x50, 0x47, ROUTE_TYPE_FLOOD, 2))) << "unscoped request at 2 hops";
  EXPECT_TRUE(pass(req(0x50, 0x48, ROUTE_TYPE_FLOOD, 1)));
  EXPECT_TRUE(pass(req(0x50, 0x49, ROUTE_TYPE_TRANSPORT_FLOOD, 11))) << "scoped reaches 12";
  EXPECT_FALSE(pass(req(0x50, 0x4A, ROUTE_TYPE_TRANSPORT_FLOOD, 12)));
  EXPECT_TRUE(pass(groupText("Public"))) << "ordinary chat passes";
}

// ---- pq3.2: dead targets for direct messages ----------------------------------------

namespace {

mesh::Packet text(uint8_t dst, uint8_t src, uint8_t route = ROUTE_TYPE_TRANSPORT_FLOOD, uint8_t hops = 2) {
  mesh::Packet p = make(route, PAYLOAD_TYPE_TXT_MSG, hops);
  p.payload[0] = dst;
  p.payload[1] = src;
  return p;
}

// A group text under a key no #name gives, sharing `hash` as its first byte.
mesh::Packet foreignText(uint8_t hash, uint8_t route = ROUTE_TYPE_FLOOD, uint8_t hops = 2) {
  mesh::Packet p = make(route, PAYLOAD_TYPE_GRP_TXT, hops);
  uint8_t secret[PUB_KEY_SIZE] = { 0xDE, 0xAD, 0xBE, 0xEF };
  uint8_t plain[32] = { 1, 2, 3, 4 };
  int len = mesh::Utils::encryptThenMAC(secret, &p.payload[1], plain, 32);
  p.payload[0] = hash;
  p.payload_len = 1 + len;
  return p;
}

uint8_t hashOf(const char* channel) {
  mesh::GroupChannel gc;
  Filter::getChannelHash(channel, &gc);
  return gc.hash[0];
}

std::string hex2(uint8_t v) {
  char b[3];
  snprintf(b, sizeof(b), "%02X", v);
  return b;
}

// The mock SHA gives Public another hash byte than the real 0x11 the filter knows.
mesh::Packet publicText() {
  mesh::Packet p = groupText("Public");
  p.payload[0] = PUBLIC_CHANNEL_HASH;
  return p;
}

const uint32_t MINUTE = 60000;

}  // namespace

TEST_F(PqFilterTest, DeadTxtHoldsAPairNobodyAnswers) {
  EXPECT_EQ("> Filter: OK", run("filter flow dead txt 10 60 30"));
  EXPECT_EQ(11, forward(text(0xEE, 0x40), 14, MINUTE)) << "ten, then the probe";
  EXPECT_TRUE(pass(text(0xEE, 0x41))) << "another sender to the same contact";
  EXPECT_TRUE(pass(text(0x2B, 0x40))) << "the same sender to another contact";
  g_mock_millis += 30 * MINUTE;
  EXPECT_TRUE(pass(text(0xEE, 0x40))) << "one probe per 30 minutes";
  EXPECT_FALSE(pass(text(0xEE, 0x40)));
  EXPECT_TRUE(contains(run("filter flow dead txt"), "drops 4, dead 1"));
  EXPECT_EQ("> PQ drops: dead txt 4", run("filter stats pq"));

  mesh::Packet path = make(ROUTE_TYPE_TRANSPORT_FLOOD, PAYLOAD_TYPE_PATH, 1);   // the contact is back
  path.payload[0] = 0x40;
  path.payload[1] = 0xEE;
  EXPECT_TRUE(pass(path));
  EXPECT_TRUE(pass(text(0xEE, 0x40)));
  EXPECT_TRUE(pass(text(0xEE, 0x40)));
}

TEST_F(PqFilterTest, DeadTxtNeverTouchesAnsweredChat) {
  run("filter flow dead txt 3 60 30");
  run("filter rate 02 0 0");   // the test clock stands still for the shared limit
  for (int i = 0; i < 40; i++) {
    EXPECT_TRUE(pass(text(0x11, 0x81)));
    EXPECT_TRUE(pass(text(0x81, 0x11)));
    g_mock_millis += 30000;
  }
}

TEST_F(PqFilterTest, DeadTxtSparesRoutedSlowAndTrustedMessages) {
  run("filter flow dead txt 3 60 30");
  EXPECT_EQ(20, forward(text(0xEE, 0x40, ROUTE_TYPE_DIRECT), 20, 1000)) << "routed messages are not counted";
  EXPECT_EQ(15, forward(text(0xEE, 0x42), 15, 35 * MINUTE)) << "two an hour never add up to three";
  addClient(acl, 0x40, PERM_ACL_ADMIN);
  EXPECT_EQ(20, forward(text(0xEE, 0x40), 20, 1000)) << "access-list contacts are exempt";
}

TEST_F(PqFilterTest, DeadTxtCommands) {
  EXPECT_TRUE(contains(run("filter flow dead txt"), "(off)"));
  EXPECT_EQ("> Filter: OK", run("filter flow dead txt 5 20"));
  EXPECT_TRUE(contains(run("filter flow dead txt"), "after 5 unanswered in 20 min, 1 per 30 min, drops 0, dead 0"));
  EXPECT_TRUE(contains(run("filter flow dead"), "(off)")) << "requests are set apart";
  EXPECT_TRUE(contains(run("filter flow dead txt 300 20"), "error"));
  EXPECT_TRUE(contains(run("filter flow dead txt 5 0 30"), "error"));
  EXPECT_TRUE(contains(run("filter flow dead txt 5 60 2000"), "error"));
  EXPECT_TRUE(contains(run("filter flow dead txt x"), "syntax"));
  reload();
  EXPECT_TRUE(contains(run("filter flow dead txt"), "after 5 unanswered in 20 min"));
  EXPECT_EQ("> Filter: OK", run("filter flow dead txt off"));
  EXPECT_TRUE(contains(run("filter flow dead txt"), "(off)"));
}

TEST_F(PqFilterTest, DeadRequestsFloodOnlyLeavesRoutedPollsAlone) {
  run("filter flow dead 3 60");
  EXPECT_EQ("> Filter: OK", run("filter flow dead flood"));
  EXPECT_EQ(10, forward(req(0x50, 0x47, ROUTE_TYPE_DIRECT), 10, 1000));
  EXPECT_EQ(4, forward(req(0x50, 0x47, ROUTE_TYPE_FLOOD), 10, 1000));
  reload();
  EXPECT_TRUE(contains(run("filter flow dead"), "floods only"));
  EXPECT_EQ("> Filter: OK", run("filter flow dead all"));
  EXPECT_EQ(4, forward(req(0x50, 0x47, ROUTE_TYPE_DIRECT), 10, 1000));
}

// ---- pq3.2: channels without a key ---------------------------------------------------

TEST_F(PqFilterTest, RawHashByteBlocksAChannel) {
  EXPECT_TRUE(pass(foreignText(0x62)));
  EXPECT_EQ("> Filter: channel 62 added (hash only)", run("filter channel add hash 62"));
  EXPECT_FALSE(pass(foreignText(0x62)));
  EXPECT_TRUE(pass(foreignText(0x63)));
  EXPECT_EQ("62 (62 hash)", run("filter channel list"));
  reload();
  EXPECT_FALSE(pass(foreignText(0x62))) << "survives a reboot";
  EXPECT_EQ("62 (62 hash): 1", run("filter stats channel"));
  run("filter channel remove 62");
  EXPECT_TRUE(pass(foreignText(0x62)));

  run("filter channel add hash a0");
  EXPECT_EQ("A0 (A0 hash)", run("filter channel list"));
  EXPECT_EQ("> Filter: channel a0 removed", run("filter channel remove a0"));
  EXPECT_EQ("> Filter: error channel is #name or Public", run("filter channel add 62")) << "a block by key needs a name";
  EXPECT_EQ("> Filter: error channel is #name or Public", run("filter channel add hash 6"));
  EXPECT_EQ("> Filter: error channel is #name or Public", run("filter channel add hash 6g"));
}

TEST_F(PqFilterTest, AKnownChannelPassesAHashOnlyBlock) {
  uint8_t h = hashOf("#mine");
  run(("filter channel add hash " + hex2(h)).c_str());
  EXPECT_FALSE(pass(groupText("#mine"))) << "not known yet";
  run("filter watch add #mine");
  EXPECT_TRUE(pass(groupText("#mine")));
  EXPECT_FALSE(pass(foreignText(h))) << "a stranger with the same byte stays blocked";
  EXPECT_TRUE(contains(run("filter stats channel"), "; known channels passed: 1"));
  run("filter watch remove #mine");
  EXPECT_FALSE(pass(groupText("#mine")));
}

TEST_F(PqFilterTest, AHashOnlyBlockStillBlocksTheChannelItNames) {
  run("filter watch add #mine");
  run("filter channel add hash #mine");
  EXPECT_FALSE(pass(groupText("#mine")));
}

TEST_F(PqFilterTest, APrivateKeyOnTheWatchListIsKnown) {
  run("filter watch add team deadbeef000000000000000000000000");
  run("filter channel add hash 62");
  EXPECT_TRUE(pass(foreignText(hashOf("#x")))) ;
  // the same key under its real hash byte
  uint8_t secret[PUB_KEY_SIZE] = { 0xDE, 0xAD, 0xBE, 0xEF };
  uint8_t h;
  mesh::Utils::sha256(&h, 1, secret, 16);
  run(("filter channel add hash " + hex2(h)).c_str());
  EXPECT_TRUE(pass(foreignText(h)));
}

TEST_F(PqFilterTest, HashScopeRuleDropsOnlyUnscoped) {
  EXPECT_EQ("> Filter: OK", run("filter channel scope hash 62 scoped"));
  filter->setPacketRegion("*");
  EXPECT_FALSE(pass(foreignText(0x62)));
  EXPECT_TRUE(pass(foreignText(0x63)));
  filter->setPacketRegion("lt");
  EXPECT_TRUE(pass(foreignText(0x62, ROUTE_TYPE_TRANSPORT_FLOOD)));
  EXPECT_TRUE(contains(run("filter channel scope"), "62 (hash): scoped"));
  reload();
  filter->setPacketRegion("*");
  EXPECT_FALSE(pass(foreignText(0x62)));
  run("filter channel scope hash 62 lt");
  filter->setPacketRegion("eu");
  EXPECT_FALSE(pass(foreignText(0x62, ROUTE_TYPE_TRANSPORT_FLOOD)));
  EXPECT_EQ("> Filter: OK", run("filter channel scope hash 62 off"));
  EXPECT_TRUE(pass(foreignText(0x62, ROUTE_TYPE_TRANSPORT_FLOOD)));
  EXPECT_EQ("> Filter: error no such scope rule", run("filter channel scope hash 62 off"));
  EXPECT_TRUE(contains(run("filter channel scope hash zz none"), "2 hex digits"));
}

TEST_F(PqFilterTest, AKeyRuleBeatsAHashRule) {
  uint8_t h = hashOf("#mine");
  run(("filter channel scope hash " + hex2(h) + " none").c_str());
  run("filter channel scope #mine lt");
  filter->setPacketRegion("lt");
  EXPECT_TRUE(pass(groupText("#mine", ROUTE_TYPE_TRANSPORT_FLOOD)));
  EXPECT_FALSE(pass(foreignText(h, ROUTE_TYPE_TRANSPORT_FLOOD)));
  filter->setPacketRegion("eu");
  EXPECT_FALSE(pass(groupText("#mine", ROUTE_TYPE_TRANSPORT_FLOOD))) << "its own rule still holds";
}

TEST_F(PqFilterTest, UnknownChannelsGetTheirOwnBudget) {
  run("filter flow on");
  run("filter rate 05 0 0");
  run("filter watch add #mine");
  EXPECT_EQ("> Filter: OK", run("filter flow unknown 3 600"));
  EXPECT_EQ(3, forward(foreignText(0x62), 8, 700));
  EXPECT_EQ(3, forward(foreignText(0x63), 8, 700)) << "per channel";
  EXPECT_EQ(8, forward(publicText(), 8, 700)) << "known channels keep the group budget";
  EXPECT_EQ(8, forward(groupText("#mine"), 8, 700));
  std::string s = run("filter flow unknown");
  EXPECT_TRUE(contains(s, "3/600s, drops 10, 2 flows")) << s;
  EXPECT_TRUE(contains(s, "GRP 62@A0 x5")) << s;
  EXPECT_TRUE(contains(run("filter flow"), "group 10/12s")) << "the group class is untouched";
  reload();
  EXPECT_TRUE(contains(run("filter flow unknown"), "3/600s"));
  EXPECT_EQ(3, forward(foreignText(0x62), 8, 700));
  run("filter flow unknown off");
  EXPECT_EQ(8, forward(foreignText(0x64), 8, 700)) << "back to the group budget";
}

TEST_F(PqFilterTest, AFiveMinuteBeaconIsCutToAQuarter) {
  run("filter flow on");
  run("filter rate 05 0 0");
  run("filter flow unknown 6 600");
  forward(foreignText(0x62), 100, 5 * MINUTE);
  int ok = forward(foreignText(0x62), 96, 5 * MINUTE);   // eight hours, settled
  EXPECT_GE(ok, 20);
  EXPECT_LE(ok, 30);
}

// ---- pq3.2: low battery ----------------------------------------------------------------

TEST_F(PqFilterTest, LowBatteryTightensAndRecovers) {
  run("filter flow on");
  run("filter flow group 4 60");
  EXPECT_EQ("> Filter: OK", run("filter lowbat 3600 3750"));
  EXPECT_TRUE(filter->wantsBattery());
  auto feed = [&](uint16_t mv, int n) { for (int i = 0; i < n; i++) filter->sampleBattery(mv, 100 + i * 10); };

  feed(3500, 5);
  EXPECT_TRUE(pass(req(0x50, 0x47, ROUTE_TYPE_FLOOD, 1))) << "a short sag changes nothing";
  feed(3500, 1);
  EXPECT_FALSE(pass(req(0x50, 0x47, ROUTE_TYPE_FLOOD, 1)));
  EXPECT_TRUE(pass(req(0x50, 0x47, ROUTE_TYPE_FLOOD, 0))) << "a neighbour's own packet still goes out";
  EXPECT_TRUE(pass(req(0x50, 0x48, ROUTE_TYPE_TRANSPORT_FLOOD, 5))) << "scoped traffic keeps its reach";
  EXPECT_TRUE(pass(req(0x50, 0x49, ROUTE_TYPE_DIRECT, 3)));
  EXPECT_FALSE(pass(advert(0x10, NOW_2026, 0))) << "no flood adverts at all";
  EXPECT_EQ(2, forward(foreignText(0x77, ROUTE_TYPE_TRANSPORT_FLOOD), 4, 1)) << "half the burst of 4";
  std::string s = run("filter lowbat");
  EXPECT_TRUE(contains(s, "lowbat LOW, 3500 mV, below 3600/back 3750 mV")) << s;
  EXPECT_TRUE(contains(s, "drops 2")) << s;

  feed(3700, 10);
  EXPECT_FALSE(pass(advert(0x20, NOW_2026, 0))) << "between the two nothing changes";
  feed(3800, 6);
  EXPECT_TRUE(pass(advert(0x20, NOW_2026, 0)));
  EXPECT_EQ(4, forward(foreignText(0x78, ROUTE_TYPE_TRANSPORT_FLOOD), 6, 1));
}

TEST_F(PqFilterTest, LowBatterySparesTheAccessListAndMissingReadings) {
  run("filter lowbat 3600 3750");
  for (int i = 0; i < 20; i++) filter->sampleBattery(0, i * 10);
  EXPECT_TRUE(pass(advert(0x10, NOW_2026, 1))) << "a board without a battery reading never goes low";
  EXPECT_TRUE(contains(run("filter lowbat"), "no battery reading"));
  for (int i = 0; i < 6; i++) filter->sampleBattery(3400, i * 10);
  addClient(acl, 0x40, PERM_ACL_ADMIN);
  EXPECT_TRUE(pass(login(0x50, 0x40, ROUTE_TYPE_FLOOD, 1)));
  EXPECT_FALSE(pass(login(0x50, 0x60, ROUTE_TYPE_FLOOD, 1)));
}

TEST_F(PqFilterTest, LowBatteryCommands) {
  EXPECT_EQ("> Filter: lowbat off", run("filter lowbat"));
  EXPECT_FALSE(filter->wantsBattery());
  EXPECT_TRUE(contains(run("filter lowbat 3600 3500"), "error"));
  EXPECT_TRUE(contains(run("filter lowbat 100 3500"), "error"));
  EXPECT_TRUE(contains(run("filter lowbat 3600"), "syntax"));
  run("filter lowbat 3600 3750");
  for (int i = 0; i < 6; i++) filter->sampleBattery(3400, i * 10);
  EXPECT_FALSE(pass(advert(0x10, NOW_2026, 1)));
  run("filter lowbat off");
  EXPECT_TRUE(pass(advert(0x10, NOW_2026, 1))) << "off lifts it at once";
}

// ---- pq3.2: energy, profile hand-over, upgrade ------------------------------------------

TEST_F(PqFilterTest, PowerStats) {
  EXPECT_EQ("> Filter: saved 0 s of TX, about 0.0 mAh at 120 mA (default)", run("filter stats power"));
  EXPECT_EQ("> Filter: OK", run("filter power 600"));
  EXPECT_EQ("> Filter: saved 0 s of TX, about 0.0 mAh at 600 mA", run("filter power"));
  EXPECT_TRUE(contains(run("filter power 5000"), "error"));
  EXPECT_TRUE(contains(run("filter power abc"), "error"));
  reload();
  EXPECT_TRUE(contains(run("filter power"), "600 mA"));
  run("filter power off");
  EXPECT_TRUE(contains(run("filter power"), "(default)"));
  EXPECT_EQ(1200u, Pq::txDeciMah(3600000, 120)) << "an hour at 120 mA is 120 mAh";
}

TEST_F(PqFilterTest, ProfileAppliedIsReportedOnce) {
  EXPECT_FALSE(filter->takeProfileApplied());
  run("filter profile apply");
  EXPECT_TRUE(filter->takeProfileApplied());
  EXPECT_FALSE(filter->takeProfileApplied());
  reload();
  EXPECT_FALSE(filter->takeProfileApplied()) << "a reboot does not set the node settings again";
}

TEST_F(PqFilterTest, APq31PrefsFileKeepsEveryNewPolicyOff) {
  run("filter hops unscoped 00 1");
  run("filter channel scope #mine lt");
  std::vector<uint8_t>& raw = fs.raw(PQ_PREFS_FILE);
  raw.resize(offsetof(PqPrefs, channel_rule_hash));   // what pq3.1 wrote
  reload();
  EXPECT_TRUE(contains(run("filter hops unscoped"), "00: 1"));
  EXPECT_TRUE(contains(run("filter channel scope"), "#mine: lt"));
  EXPECT_TRUE(contains(run("filter flow dead txt"), "(off)"));
  EXPECT_TRUE(contains(run("filter flow unknown"), "(off)"));
  EXPECT_EQ("> Filter: lowbat off", run("filter lowbat"));
  EXPECT_TRUE(contains(run("filter flow dead"), "(off)"));
}

TEST_F(PqFilterTest, NewRepliesFitTheBuffer) {
  for (const char* c : { "filter profile", "filter flow dead txt", "filter flow unknown", "filter lowbat",
                         "filter stats power", "filter channel scope x", "filter channel scope hash zz none",
                         "filter flow dead txt x", "filter lowbat 1" }) {
    EXPECT_LE(run(c).size(), (size_t)FILTER_REPLY_SIZE - 1) << c;
  }
  // MyMesh appends the node settings to this one
  EXPECT_LE(run("filter profile apply").size() + strlen(", powersaving on, gps period 24h"), (size_t)FILTER_REPLY_SIZE - 1);
}

// ---- pq3.3 -------------------------------------------------------------------

// A pq3.2 settings file ends where the pq3.3 fields begin, without padding.
static_assert(offsetof(PqPrefs, loop_check) == 886, "the pq3.2 part of PqPrefs moved");

TEST_F(PqFilterTest, UpgradeFromPq32KeepsSettingsAndNewChecksStartOff) {
  run("filter profile apply");
  run("filter lowbat 3500 3700");
  fs.raw(PQ_PREFS_FILE).resize(offsetof(PqPrefs, loop_check));
  reload();
  EXPECT_TRUE(contains(run("filter lowbat"), "3500"));
  EXPECT_TRUE(contains(run("filter hops unscoped"), "05"));
  EXPECT_EQ("> Filter: loop check off", run("filter loop"));
  EXPECT_EQ("> Filter: air gate off", run("filter air gate"));
  EXPECT_EQ("> Filter: path match any hop", run("filter path first"));
  EXPECT_EQ("> Filter: forged run 3", run("filter forged run"));
}

TEST_F(PqFilterTest, ProfileHopsLoopsAndAdvertSkew) {
  run("filter profile apply");
  EXPECT_EQ("> Filter: loop check on", run("filter loop"));
  EXPECT_EQ("> Filter: air gate off", run("filter air gate"));
  EXPECT_TRUE(contains(run("filter advert time"), "skew 4320 min"));
  EXPECT_TRUE(pass(make(ROUTE_TYPE_FLOOD, PAYLOAD_TYPE_GRP_TXT, 7)));
  EXPECT_FALSE(pass(make(ROUTE_TYPE_FLOOD, PAYLOAD_TYPE_GRP_TXT, 9)));
}

// A repeater whose clock jumped 28 h ahead (nRF52 millis() wrap) stays visible.
TEST_F(PqFilterTest, ProfileKeepsAdvertsOfAJumpedClock) {
  run("filter profile apply");
  EXPECT_TRUE(pass(advert(1, NOW_2026 + 28 * 3600)));
  EXPECT_FALSE(pass(advert(101, NOW_2026 + 100 * 3600)));
}

TEST_F(PqFilterTest, LongestKeyRuleWins) {
  run("filter advert 0");
  std::string wide = "filter key add 01020304", narrow = "filter key add 0102030405060708 60";
  ASSERT_EQ("> Filter: OK", run(narrow.c_str()));
  ASSERT_EQ("> Filter: OK", run(wide.c_str()));   // added later, blocks
  EXPECT_TRUE(pass(advert(1, NOW_2026))) << "the narrow rule only throttles";
  EXPECT_FALSE(pass(advert(1, NOW_2026 + 1)));
}

TEST_F(PqFilterTest, DroppedPacketGivesTheKeyThrottleBack) {
  run("filter key add 01020304 60");
  run("filter hops 04 3");
  EXPECT_FALSE(pass(advert(1, NOW_2026, 9))) << "over the hop limit";
  EXPECT_TRUE(pass(advert(1, NOW_2026, 1))) << "the dropped copy used up no throttle";
  EXPECT_FALSE(pass(advert(1, NOW_2026 + 1, 1)));
}

TEST_F(PqFilterTest, ResetInPlaceRestoresEveryDefault) {
  run("filter profile apply");
  run("filter forged add 011e,01c8");
  run("filter air limit 7");
  run("filter reset");
  EXPECT_EQ("> Filter: loop check off", run("filter loop"));
  EXPECT_EQ("> Filter: forged list empty, inactive", run("filter stats forged"));
  run("filter reset stats");
  std::vector<uint8_t> after = fs.raw(PQ_PREFS_FILE);
  std::unique_ptr<PqPrefs> fresh(new PqPrefs());
  PqPrefs got;
  ASSERT_EQ(sizeof(PqPrefs), after.size());
  memcpy(&got, after.data(), sizeof(got));
  EXPECT_EQ(fresh->air.limit, got.air.limit);
  EXPECT_EQ(fresh->advert_skew_mins, got.advert_skew_mins);
  EXPECT_EQ(fresh->hops_unscoped[5], got.hops_unscoped[5]);
  EXPECT_EQ(fresh->sweep_targets, got.sweep_targets);
}

TEST_F(PqFilterTest, HelpPqAndStatsPqFit) {
  EXPECT_TRUE(contains(run("filter help pq"), "profile"));
  EXPECT_LT(run("filter stats pq").size(), (size_t)FILTER_REPLY_SIZE);
}

// ---- pq3.4: hop limits per scope ----------------------------------------------

// Where pq3.3 files end (their last byte is padding).
static_assert(offsetof(PqPrefs, scope_hops) == 1278, "the pq3.3 part of PqPrefs moved");

TEST_F(PqFilterTest, ScopeHopsHoldEveryTypeOfThatScopeOnly) {
  run("filter rate 5 0 60");
  EXPECT_EQ("> Filter: OK", run("filter hops scope eu * 3"));
  const uint8_t types[] = { PAYLOAD_TYPE_REQ, PAYLOAD_TYPE_RESPONSE, PAYLOAD_TYPE_TXT_MSG, PAYLOAD_TYPE_ACK,
                            PAYLOAD_TYPE_GRP_TXT, PAYLOAD_TYPE_GRP_DATA, PAYLOAD_TYPE_ANON_REQ, PAYLOAD_TYPE_PATH };
  for (uint8_t t : types) {
    filter->setPacketRegion("eu");
    EXPECT_TRUE(pass(make(ROUTE_TYPE_TRANSPORT_FLOOD, t, 2))) << (int)t;
    EXPECT_FALSE(pass(make(ROUTE_TYPE_TRANSPORT_FLOOD, t, 3))) << (int)t;
    filter->setPacketRegion("lt");
    EXPECT_TRUE(pass(make(ROUTE_TYPE_TRANSPORT_FLOOD, t, 3))) << (int)t;
  }
  EXPECT_EQ("[SCOPE MAX_HOPS]\neu: * 3, drops 8", run("filter hops scope"));
  EXPECT_TRUE(contains(run("filter stats pq"), "scope hops 8"));
}

TEST_F(PqFilterTest, ScopeHopsLeaveUnscopedAndRoutedPacketsAlone) {
  run("filter hops scope eu * 0");
  filter->setPacketRegion("*");
  EXPECT_TRUE(pass(make(ROUTE_TYPE_FLOOD, PAYLOAD_TYPE_TXT_MSG, 5)));
  filter->setPacketRegion("eu");
  EXPECT_TRUE(pass(make(ROUTE_TYPE_DIRECT, PAYLOAD_TYPE_TXT_MSG, 5)));
  EXPECT_TRUE(pass(make(ROUTE_TYPE_TRANSPORT_DIRECT, PAYLOAD_TYPE_TXT_MSG, 5)));
  EXPECT_FALSE(pass(make(ROUTE_TYPE_TRANSPORT_FLOOD, PAYLOAD_TYPE_TXT_MSG, 0)));
}

TEST_F(PqFilterTest, ScopeHopsATypeBeatsTheStarAndTheLowestLimitCounts) {
  run("filter hops scope eu * 2");
  run("filter hops scope eu 02 5");
  filter->setPacketRegion("eu");
  EXPECT_TRUE(pass(make(ROUTE_TYPE_TRANSPORT_FLOOD, PAYLOAD_TYPE_TXT_MSG, 4)));
  EXPECT_FALSE(pass(make(ROUTE_TYPE_TRANSPORT_FLOOD, PAYLOAD_TYPE_TXT_MSG, 5)));
  EXPECT_FALSE(pass(make(ROUTE_TYPE_TRANSPORT_FLOOD, PAYLOAD_TYPE_PATH, 2)));
  run("filter hops 02 1");
  EXPECT_FALSE(pass(make(ROUTE_TYPE_TRANSPORT_FLOOD, PAYLOAD_TYPE_TXT_MSG, 1))) << "filter hops still applies";
  run("filter hops 02 8");
  run("filter hops scope eu 02 off");
  EXPECT_FALSE(pass(make(ROUTE_TYPE_TRANSPORT_FLOOD, PAYLOAD_TYPE_TXT_MSG, 2))) << "back to the star";
}

TEST_F(PqFilterTest, ScopeHopsAdvertsAndWrappedTypes) {
  run("filter advert 0");
  run("filter hops scope eu 04 1");
  run("filter hops scope eu 02 1");
  run("filter multipart on");
  filter->setPacketRegion("eu");
  mesh::Packet a = advert(1, NOW_2026, 1);
  a.header = (a.header & ~PH_ROUTE_MASK) | ROUTE_TYPE_TRANSPORT_FLOOD;
  a.transport_codes[0] = 0x1234;
  EXPECT_FALSE(pass(a));
  mesh::Packet m = make(ROUTE_TYPE_TRANSPORT_FLOOD, PAYLOAD_TYPE_MULTIPART, 1);
  m.payload[0] = 0x10 | PAYLOAD_TYPE_TXT_MSG;
  EXPECT_FALSE(pass(m));
}

// `region put #eu` stores the '#'; rules match with or without it.
TEST_F(PqFilterTest, RegionNamesMatchWithAndWithoutTheHash) {
  run("filter rate 5 0 60");
  run("filter hops scope #eu * 3");
  EXPECT_TRUE(contains(run("filter hops scope"), "\neu: * 3"));
  run("filter channel scope #lt lt");
  filter->setPacketRegion("#eu");
  EXPECT_FALSE(pass(make(ROUTE_TYPE_TRANSPORT_FLOOD, PAYLOAD_TYPE_TXT_MSG, 3)));
  filter->setPacketRegion("#lt");
  EXPECT_TRUE(pass(groupText("#lt", ROUTE_TYPE_TRANSPORT_FLOOD)));
}

TEST_F(PqFilterTest, ScopeHopsCommands) {
  EXPECT_EQ("[SCOPE MAX_HOPS]\nnone (same as filter hops)", run("filter hops scope"));
  EXPECT_TRUE(contains(run("filter hops scope eu"), "> filter hops scope ["));
  EXPECT_TRUE(contains(run("filter hops scope eu 3"), "> filter hops scope ["));
  EXPECT_EQ("> Filter: error <type> range is 0-11, or * for all", run("filter hops scope eu 12 3"));
  EXPECT_EQ("> Filter: error <max_hops> range is 0-64, or off", run("filter hops scope eu * 65"));
  EXPECT_TRUE(contains(run("filter hops scope * 02 3"), "error <region>"));
  EXPECT_TRUE(contains(run("filter hops scope eu,lt 02 3"), "error <region>"));
  EXPECT_EQ("> Filter: error no hop limits for this region", run("filter hops scope eu off"));
  for (int i = 0; i < PQ_SCOPE_HOPS; i++) {
    std::string c = "filter hops scope r" + std::to_string(i) + " * 3";
    EXPECT_EQ("> Filter: OK", run(c.c_str()));
  }
  EXPECT_EQ("> Filter: error at most 6 regions with hop limits", run("filter hops scope eu * 3"));
  EXPECT_EQ("> Filter: OK", run("filter hops scope r2 off"));
  EXPECT_EQ("> Filter: OK", run("filter hops scope r3 * off"));   // its last limit frees the slot
  EXPECT_EQ("> Filter: OK", run("filter hops scope eu 04 1"));
  std::string l = run("filter hops scope");
  EXPECT_TRUE(contains(l, "eu: 04 1, drops 0"));
  EXPECT_FALSE(contains(l, "r2"));
  EXPECT_FALSE(contains(l, "r3"));
  EXPECT_LT(l.size(), (size_t)FILTER_REPLY_SIZE);
}

TEST_F(PqFilterTest, ScopeHopsSurviveARebootAndUpgradesStartWithoutThem) {
  run("filter loop on");
  run("filter hops scope eu * 3");
  reload();
  EXPECT_TRUE(contains(run("filter hops scope"), "eu: * 3"));
  std::vector<uint8_t>& raw = fs.raw(PQ_PREFS_FILE);
  raw.resize(offsetof(PqPrefs, scope_hops));   // what pq3.3 wrote
  raw.back() = 0x5A;                           // its padding byte
  reload();
  EXPECT_EQ("> Filter: loop check on", run("filter loop"));
  EXPECT_TRUE(contains(run("filter hops scope"), "none"));
  run("filter hops scope eu * 3");
  run("filter reset");
  EXPECT_TRUE(contains(run("filter hops scope"), "none"));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
