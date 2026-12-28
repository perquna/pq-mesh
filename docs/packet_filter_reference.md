# MeshCore Simple Repeater Packet Filter

## Overview

The filter can selectively block forwarded packets based on:

* Hop count
* Per-packet-type rate limits
* Per-origin advert window (each node's advert at most once per N hours)
* Minimum SNR of a received flood
* Blocked path prefixes (isolate one upstream repeater)
* Minimum path hash size
* Name of a group channel
* Sender name or message text of a group text (block, throttle, or dose),
  with allow exceptions for senders that must always get through
* Malformed group text messages
* Packet type

A **dry-run** mode counts every drop but still forwards, so a setting can be
sized before it is enforced. Every drop also adds the packet's estimated
time-on-air to a **saved airtime** counter.

The filter is **disabled by default**.

Direct-routed packets bypass the filter, except for the per-flow limiter when `filter flow direct on` is set (see [Per-Flow Limiting](#per-flow-limiting)). Priority packets involving known ACL contacts are also exempt, except from the per-flow limiter, which gives the access list a wider burst instead (see [Access list](#access-list)).

Configuration and statistics are kept apart. Every `filter <setting>` command
shows and changes a setting; every `filter stats <topic>` command reports what
that setting actually dropped. See [Statistics](#statistics).

---

# Command Overview

| Command | Purpose |
| ------- | ------- |
| `filter` | Status and the drop totals per reason |
| `filter help` | List every subcommand |
| `filter on` / `filter off` | Enable or disable filtering |
| `filter reset` | Restore all settings to their defaults |
| `filter dryrun` | Current dry-run state |
| `filter dryrun on` / `filter dryrun off` | Count drops without dropping (see [Dry-run](#dry-run)) |
| `filter types` | List the packet type IDs |
| `filter count` | Hop and rate drops per packet type |
| `filter hops` | Current hop limits |
| `filter hops <type> <max_hops>` | Set a hop limit |
| `filter rate` | Current rate limits (incl. soft cutoff) |
| `filter rate <type> <limit> <secs> [soft]` | Set a rate limit (optional soft cutoff) |
| `filter channel list` | Blocked channels |
| `filter channel add [hash]` / `filter channel remove` | Block or unblock a channel (by key, or by hash byte only) |
| `filter hash` | Current minimum path hash size |
| `filter hash <bytes>` | Set the minimum path hash size |
| `filter malformed` | Current malformed scan state |
| `filter malformed on` / `filter malformed off` | Enable or disable the malformed scan |
| `filter advert` | Current per-origin advert window and cache fill |
| `filter advert <hours>` | Set the window (0-720 h; 0 = off) |
| `filter advert clear` | Forget every remembered advert origin |
| `filter snr` | Current minimum SNR and its drops |
| `filter snr <dB>` / `filter snr off` | Do not relay floods heard below this SNR (-30 to 20 dB; see [Minimum SNR](#minimum-snr)) |
| `filter flow` | Per-flow limiter: switches, settings per class, table fill |
| `filter flow on` / `filter flow off` | Enable or disable per-flow limiting (see [Per-Flow Limiting](#per-flow-limiting)) |
| `filter flow direct on` / `filter flow direct off` | Also limit direct-routed packets (polling over a learned route) |
| `filter flow <req\|conv\|group\|anon> <burst> <secs>` | Set a class: burst 0-255 (0 = class off), refill 1-3600 s |
| `filter flow clear` | Forget every tracked flow |
| `filter flow acl` | Burst multiplier for the access list, and its drops |
| `filter flow acl <1-16>` | Set the multiplier (see [Access list](#access-list)) |
| `filter flow sweep` / `filter flow sweep <targets> <minutes>` / `off` | Cross-target login budget (see [Login sweeps](#login-sweeps)) |
| `filter flow dead` / `filter flow dead <requests> <minutes>` / `off` | Dead-target suppression (see [Dead targets](#dead-targets)) |
| `filter flow dead flood\|all` | Look at flooded requests only, or at routed ones too (see [Dead targets](#dead-targets)) |
| `filter flow dead txt` / `filter flow dead txt <messages> <minutes> [probe]` / `off` | The same for flooded direct messages (see [Unanswered direct messages](#unanswered-direct-messages)) |
| `filter flow unknown` / `filter flow unknown <burst> <secs>` / `off` | Own flow budget for channels without a key here (see [Unknown channels](#unknown-channels)) |
| `filter lowbat` / `filter lowbat <mV> <resume mV>` / `off` | Stricter filtering on a low battery (see [Low battery](#low-battery)) |
| `filter power` / `filter power <mA>` / `off`, `filter stats power` | Energy the drops saved (see [Energy saved](#energy-saved)) |
| `filter hops unscoped` / `filter hops unscoped <type> <max\|off>` | Hop limits for unscoped floods (see [Unscoped hop limits](#unscoped-hop-limits)) |
| `filter multipart` / `filter multipart on\|off` | Hop limits of the wrapped type for MULTIPART (see [Multipart check](#multipart-check)) |
| `filter key list` / `filter key add <hex> [secs]` / `filter key remove <hex>` / `filter key clear` | Full-key rules for adverts and logins (see [Full-key rules](#full-key-rules)) |
| `filter air` / `filter air gate on\|off` / `filter air limit <1-100\|auto>` / `filter air clear` | Airtime per neighbour, and a gate at the limit (see [Airtime per Neighbour](#airtime-per-neighbour)) |
| `filter loop` / `filter loop on\|off` | Drop floods that went round a loop of repeaters (see [Loop Check](#loop-check)) |
| `filter forged list [from]` / `add <hash,...>` / `remove <hash,...>` / `clear` / `run <2-8>` | Drop channel spam with made-up hops (see [Made-Up Hops](#made-up-hops)) |
| `filter discover` / `filter discover <max> <secs>` / `off` | Limit this repeater's discovery replies (see [Discovery replies](#discovery-replies)) |
| `filter hops scope` / `filter hops scope <region> <type\|*> <max\|off>` / `filter hops scope <region> off` | Hop limits for one scope (see [Hop limits per scope](#hop-limits-per-scope)) |
| `filter channel scope` / `filter channel scope [hash] <channel> <regions\|*\|scoped\|none>` / `[hash] <channel> off` | Per-channel scope rules (see [Channel scope rules](#channel-scope-rules)) |
| `filter channel only` / `filter channel only <channel,...>` / `off` | Channel allowlist (see [Channel allowlist](#channel-allowlist)) |
| `filter advert time` / `filter advert time on\|off\|<skew minutes>` | Replayed and future-dated adverts (see [Advert time check](#advert-time-check)) |
| `filter profile` / `filter profile apply` | Show or apply the recommended profile (see [Recommended profile](#recommended-profile)) |
| `filter path list` | Blocked path prefixes |
| `filter path add <hex>` / `filter path remove <hex>` | Block or unblock a path prefix |
| `filter path first [1-3 \| off]` | Match the prefixes against only the first hops (see [First hops only](#first-hops-only)) |
| `filter sender list` | Sender rules, in evaluation order |
| `filter sender add <name> [secs] [prob]` | Block, throttle or dose a sender (see [Sender and text rules](#sender-and-text-rules)) |
| `filter sender remove <name>` | Remove a sender rule |
| `filter text list` / `filter text add <pattern> [secs] [prob]` / `filter text remove <pattern>` | The same for message text |
| `filter watch list` | Channels the rules can read (Public plus the watch list) |
| `filter watch add <#name>` / `filter watch remove <#name>` | Add or remove a channel the rules read |
| `filter watch add <name> <hex key>` | Add a private channel by its key (see [Private channels](#private-channels)) |
| `filter allow list` | Allow exceptions |
| `filter allow add <sender> [channel]` / `filter allow remove <sender> [channel]` | Let a sender past the sender/text rules (see [Allow exceptions](#allow-exceptions)) |
| `filter age` | Current message age limit and its drops |
| `filter age <minutes>` / `filter age off` | Drop group texts stamped more than this far in the past or future (1-10080 min; see [Message age limit](#message-age-limit)) |
| `filter stats <topic>` | Drops for one topic, in detail |

The same list is available on the device:

```text
filter help
> filter [help|on|off|reset|dryrun|types|count|stats|hops|rate|channel|hash|malformed|advert|path|sender|text|watch|allow|age|snr|flow|key|multipart|discover]
```

`filter help pq` lists the PQ-mesh commands.

Commands that change a setting reply `> Filter: OK` unless noted otherwise.

---

# Enabling the Filter

Display the current status:

```text
filter
> Filter on: Blocked [ Hops: 326 | Rate: 0 | Channel: 0 | Hash: 8097 | Malformed: 0 ]
```

Enable filtering:

```text
filter on
> Filter: on
```

Disable filtering:

```text
filter off
> Filter: off
```

Reset all settings to their defaults:

```text
filter reset
> Filter: preferences reset
```

This resets the settings, not the counters. Statistics are cleared by
`clear stats` and on reboot.

## Dry-run

Not sure a limit is right? Turn on dry-run: every rule is evaluated and every
drop is **counted exactly as it would be**, but the packet is still forwarded.

```text
filter dryrun on
> Filter: dry-run on
```

While it is on, the status line carries a marker so the counters are not
mistaken for real drops:

```text
filter
> Filter on: Blocked [ Hops: 3 | Rate: 12 | Channel: 1 | Hash: 0 | Malformed: 2 ] (dry-run)
```

Watch `filter stats <topic>` and `filter stats air` until the numbers look
right, then switch it off to enforce:

```text
filter dryrun off
> Filter: dry-run off
```

Dry-run is persisted like every other setting, so a repeater left in dry-run
stays in dry-run across a reboot. Default: `off`.

---

# Packet Types

Display the supported packet types:

```text
filter types
```

| ID | Type      |
| -- | --------- |
| 00 | REQ       |
| 01 | RESPONSE  |
| 02 | TXT_MSG   |
| 03 | ACK       |
| 04 | ADVERT    |
| 05 | GRP_TXT   |
| 06 | GRP_DATA  |
| 07 | ANON_REQ  |
| 08 | PATH      |
| 09 | TRACE     |
| 10 | MULTIPART |
| 11 | CONTROL   |

---

# Hop Count Filtering

Display current limits:

```text
filter hops
[TYPE: MAX_HOPS]
00: 8
01: 8
02: 8
03: 8
04: 8
05: 32
06: 8
07: 8
08: 8
09: 8
10: 8
11: 8
```

Set the maximum hop count for a packet type:

```text
filter hops <type> <max_hops>
```

Example:

```text
filter hops 05 16
> Filter: OK
```

A flood packet that already carries `max_hops` hops is not relayed, so the
copies this repeater sends carry at most `max_hops`. Hops are counted as path
entries, whatever the path hash size (a 3-hop path of 2-byte hashes is 3
hops). `0` stops the type entirely. The type and the count must be whole
numbers: anything else, `GRP_TXT` for example, is refused.

The drops this limit caused are reported by `filter stats hops`.

Default limits:

| Packet Type | Max Hops |
| ----------- | -------- |
| REQ         | 8        |
| RESPONSE    | 8        |
| TXT_MSG     | 8        |
| ACK         | 8        |
| ADVERT      | 8        |
| GRP_TXT     | 32       |
| GRP_DATA    | 8        |
| ANON_REQ    | 8        |
| PATH        | 8        |
| TRACE       | 8        |
| MULTIPART   | 8        |
| CONTROL     | 8        |

---

# Rate Limiting

Display current configuration:

```text
filter rate
[TYPE: LIMIT,SECS,SOFT]
00: 5,60,0
01: 5,60,0
02: 20,60,0
03: 5,60,0
04: 10,60,0
05: 20,60,0
06: 5,60,0
07: 5,60,0
08: 5,60,0
09: 5,60,0
10: 5,60,0
11: 5,60,0
```

The third column is the **soft cutoff** (see below); `0` means it is off.

Configure a rate limit:

```text
filter rate <type> <limit> <seconds> [soft]
```

Example:

```text
filter rate 05 20 60
> Filter: OK
```

The drops this limit caused are reported by `filter stats rate`.

This allows up to **20 Group Text packets every 60 seconds**.

Setting the limit to **0** disables rate limiting for that packet type.

All arguments must be whole numbers. Do not use a window of `0` seconds: it
restarts on every packet, so the limit never applies. Set the limit to `0`
instead to turn rate limiting off. A window longer than `2147483647` seconds
is stored as `2147483647`.

Group Text (type 05) is counted last: after the channel block list, the
malformed scan, the age limit and the sender/text rules. Traffic those already
drop never uses up the group-text budget that the remaining channels share.

## Soft cutoff

By default a rate limit is a hard cutoff: once a type reaches its limit inside
the window, every further packet of that type is dropped until the window rolls.
That closes the door abruptly and takes legitimate traffic down with the abuse.

The optional `[soft]` argument turns the drop into a gradual ramp. Below `soft`
every packet is forwarded; between `soft` and the hard `limit` the forward
probability falls linearly to zero; at or above `limit` nothing is forwarded.

```text
filter rate 05 20 60 15
> Filter: OK
```

Group Text now forwards normally up to 15 per minute, then tapers off, reaching
a full stop at 20. `soft` must be **less than** `limit`; `0` (the default) keeps
the hard cutoff. The setting is per packet type and is stored in `/filter_prefs`
like the rest of the rate configuration.

Default limits:

| Packet Type | Limit     |
| ----------- | --------- |
| REQ         | 5 / 60 s  |
| RESPONSE    | 5 / 60 s  |
| TXT_MSG     | 20 / 60 s |
| ACK         | 5 / 60 s  |
| ADVERT      | 10 / 60 s |
| GRP_TXT     | 20 / 60 s |
| GRP_DATA    | 5 / 60 s  |
| ANON_REQ    | 5 / 60 s  |
| PATH        | 5 / 60 s  |
| TRACE       | 5 / 60 s  |
| MULTIPART   | 5 / 60 s  |
| CONTROL     | 5 / 60 s  |

---

# Per-Origin Advert Window

The per-type rate limit caps the *total* advert budget, so a node that
re-advertises every few minutes eats the budget and legitimate nodes get
dropped with it. The advert window works per node instead: **each origin's
flood advert is forwarded at most once every N hours**. It still passes each
node's advert once per window, so every node stays reachable through this
repeater.

Display the current window:

```text
filter advert
> Filter: advert origin window 0h (cache 0/2048)
```

Set the window:

```text
filter advert <hours>
```

Example:

```text
filter advert 48
> Filter: OK
```

Each origin is now re-flooded at most once every 48 hours. Allowed values are
`0` to `720` hours (30 days); `0` or `off` turns the window off, and changing it
forgets every remembered origin. Origins are keyed on the advert's full
32-byte public key.

The memory used is fixed (4 KB) however many nodes advertise: the window is
cut into 8 time slices, and each slice remembers the origins that passed in it
as a compact bit pattern rather than a list. Consequences:

* A repeat inside the window is always caught, also with thousands of nodes.
* An origin is held back for at least the window and at most one slice (1/7
  of the window) longer.
* Rarely a node that never passed looks like one that did, and its advert is
  held back until the slices responsible age out. The cache is sized for
  2048 origins per window, where that happens to about 2 adverts in 100;
  beyond it the share rises gradually.
* `cache` counts the origins remembered in the current window.

The cache lives in RAM, so after a reboot every origin gets one free pass.

Forget every remembered origin without changing the window:

```text
filter advert clear
> Filter: advert cache cleared
```

The window runs *before* the per-type advert rate limit, so a repeat advert
never consumes the budget of a legitimate one. An origin's window only starts
when its advert is actually relayed: an advert the rate limit dropped is not
held back for the rest of the window as well. Drops are reported by
`filter stats advert`.

Default:

```text
0 (off)
```

---

# Minimum SNR

A flood heard very faintly usually comes from far away, where other repeaters
are closer to it and relay it anyway. With a minimum SNR set, the repeater
does not relay a flood it heard below that signal-to-noise ratio:

```text
filter snr
> Filter: min SNR off
filter snr -7.5
> Filter: OK
```

Values run from `-30` to `20` dB, in the radio's quarter-dB steps (`-7`,
`-7.5`, `-7.25`); `off` turns the check off. Direct-routed packets and
priority packets of ACL contacts are never affected. Drops are reported by
`filter stats snr`.

Set it with care: a repeater at the edge of the mesh may be the *only* one
that hears a weak node. Try it in [dry-run](#dry-run) first.

Default:

```text
off
```

---

# Per-Flow Limiting

The per-type rate limits are one budget per payload type, shared by every
sender. One source that floods requests or group messages uses that budget up,
and from then on everyone else's packets of the same type are dropped too.

The per-flow limiter gives each flow its own token bucket, checked **before**
the per-type limit. A flooder is held back on its own, and the packets it
loses never touch the shared budget.

A flow is the nearest thing to a sender a repeater can see in the clear:

| Class | Payload types | Flow |
| ----- | ------------- | ---- |
| `req` | REQ | destination hash + source hash |
| `conv` | RESPONSE, TXT_MSG, PATH | destination hash + source hash |
| `group` | GRP_TXT, GRP_DATA | channel hash + first relay in the flood path (`0hop` when heard from the sender) |
| `anon` | ANON_REQ | destination hash + first 6 bytes of the claimed sender key |

ACK, TRACE, ADVERT, CONTROL and MULTIPART are not tracked (adverts have the
[per-origin window](#per-origin-advert-window)).

```text
filter flow on
> Filter: OK
filter flow
> Filter: flow on, direct off, req 3/60s, conv 6/20s, group 10/12s, anon 4/150s, 0/128 flows
```

Each class has a **burst** (packets that may pass back to back) and a refill
period in seconds (one more packet per period after that). A burst of `0`
turns the class off:

```text
filter flow req 2 120
> Filter: OK
```

Defaults:

| Class | Burst | Period |
| ----- | ----- | ------ |
| `req` | 3 | 60 s |
| `conv` | 6 | 20 s |
| `group` | 10 | 12 s |
| `anon` | 4 | 150 s |

## Direct-routed packets

Once a route is learned, polling a repeater for status or telemetry travels
direct-routed and never floods, so no other check of the filter sees it. With

```text
filter flow direct on
```

the per-flow limiter also runs on direct-routed packets. Nothing else changes
for them: hop limits, rate limits and the other checks still apply to floods
only. `filter flow on` must be set as well.

## Access list

Packets to or from a contact on the repeater's access list get the class burst
**times a multiplier** (default 4), so an admin session relayed through this
repeater has room. The refill period stays the same as everyone else's.

```text
filter flow acl
> Filter: flow acl x4, trusted drops 0
filter flow acl 8
> Filter: OK
```

The value is 1 to 16; `1` gives the access list no more room than anyone else.
`trusted drops` counts the flow drops of access-list packets (it is cleared
with the other statistics).

Which contacts count: saved access-list entries with the Read only, Read /
write or Admin role. Guests, and sessions logged in with the guest or
read-only password, do not.

How a packet is matched:

| Payload | Match |
| ------- | ----- |
| ANON_REQ (login) | the whole 32-byte sender key in the packet |
| REQ, RESPONSE, TXT_MSG, PATH | the 1-byte source or destination hash |
| GRP_TXT, GRP_DATA | never (no sender in the clear) |

The 1-byte match is easy to copy from the air, and a relay cannot check a
login's claimed key, so the access list gets a wider bucket, **not a free
pass**: a sender that imitates an admin is still capped at the multiplied
burst and the normal rate. This holds for flood packets too: the access list
still skips every other check of the filter, as before, but no longer the
per-flow limiter.

A login addressed to this repeater itself is handled before the filter runs,
so it is never limited here; the limit applies to traffic this repeater
relays.

A very large burst x multiplier x period is capped at about 12 days of
tolerance.

## Machine timing

A flow whose packets arrive like clockwork (at least 6 intervals, with a
jitter under 15 % of the mean interval) is treated as a machine: its refill
period is doubled. Its burst is unchanged. People do not send on a timer.

## Notes

* The table holds 128 flows in RAM and forgets the least recently seen one
  when full; flows that have had drops are kept four times longer.
* `group` flows are keyed on the first relay, so everyone whose messages enter
  the mesh through the same repeater shares a bucket further away. Keep the
  `group` burst generous on busy channels.
* Flow drops are not part of the `filter` summary line or `filter count`; see
  `filter stats flow`.
* Try new settings in [dry-run](#dry-run) first.

Default:

```text
off (direct off)
```

# PQ-mesh Policies

PQ-mesh adds the policies below to the DMC filter. **Every one is off by
default**: a repeater behaves as before until you switch a policy on. Like the
rest of the filter they only act while `filter on`, and in dry-run they count
without dropping. They are stored in their own file, `/pq_prefs`.

`filter stats pq` shows the drops of every policy that dropped something:

```text
filter stats pq
> PQ drops: unscoped 41, dead 7, dead txt 212, scope 3
```

## Recommended profile

Release builds of PQ-mesh start a **fresh install** (no `/filter_prefs` and no
`/pq_prefs` yet) with a recommended profile, so an owner can flash and run.
A repeater that already has settings keeps them.

```text
filter profile
> Profile: hops 00/01/07/08 12,06 0; unscoped 00/07 2,04 3,05 8; flow+direct,sweep 10/60,dead 6/60,txt 10/60/30; disc 4/120; adv 40h+time; loop; malf; age 60
filter profile apply
> Filter: recommended profile applied, powersaving on
```

| Setting | Profile | Stock |
| --- | --- | --- |
| `filter` | on, not dry-run | off |
| `filter hops` REQ, RESPONSE, ANON_REQ, PATH | 12 | 8 |
| `filter hops` GRP_DATA | 0 | 8 |
| `filter hops unscoped` REQ, ANON_REQ | 2 | same as `filter hops` |
| `filter hops unscoped` ADVERT | 3 | same as `filter hops` |
| `filter hops unscoped` GRP_TXT | 8 | same as `filter hops` |
| `filter loop` | on | off |
| `filter flow` / `flow direct` | on / on (default classes, `acl` 4) | off / off |
| `filter flow sweep` | 10 targets per 60 min | off |
| `filter flow dead` | after 6, 1 per 60 min, floods only | off |
| `filter flow dead txt` | after 10 in 60 min, 1 per 30 min | off |
| `filter discover` | 4 per 120 s | off (MeshCore's own limit) |
| `filter advert time` | on, 4320 min (3 days) | off |
| `filter advert` | 40 h | off |
| `filter malformed` | on | off |
| `filter age` | 60 min | off |
| `filter multipart` | on | off |
| `powersaving` | on (nRF52, and ESP32 without a bridge) | off |
| `gps period` / `gps firstfix` | 24 h / 10 min, only when the GPS is on and runs continuously | continuous |

The last two are node settings, not filter settings. At first boot they are
only set on a node without any saved settings; a node that was already
configured gets them with `filter profile apply`. `filter reset` does not undo
them (`powersaving off`, `gps period 0` do). On ESP32 boards `powersaving on`
stops the USB console two minutes after boot; restart the board to get it back
for two minutes. Radio sleep (`radio.rxps`) is not part of the profile.

Everything else stays stock, including the shared per-type rate limits.
`filter profile apply` replaces every filter setting with the profile (lists
such as channel blocks, rules and the watch list are emptied); `filter reset` goes back to
stock. Builds without `-DPQ_PROFILE=1` (and the unit tests) start stock.

## Unscoped hop limits

A second hop limit per packet type that applies only to **unscoped** floods,
as MeshCore counts them: route type FLOOD, or TRANSPORT_FLOOD with transport
code 0. Scoped floods (a real region) and direct packets keep the normal
`filter hops` limit.

```text
filter hops unscoped 00 1
filter hops unscoped 07 1
filter hops unscoped
> [UNSCOPED MAX_HOPS]
00: 1 drops 0
07: 1 drops 0
```

`filter hops unscoped <type> off` removes a limit. With `1`, an unscoped
request or login is relayed only when this repeater hears it from its sender
directly; with `0`, never. Typical use: keep unscoped requests and logins
local while scoped ones travel further, where the per-flow limiter guards them.
A region tag can be set by anyone, so it is not proof of anything; check
what your users' apps send before using `0` or `1`.

## Hop limits per scope

Hop limits for the floods of one scope (region), on top of `filter hops`: the
lowest limit counts. Unscoped floods, other scopes and routed packets are not
touched.

```text
filter hops scope eu * 3
filter hops scope eu 04 1
filter hops scope
> [SCOPE MAX_HOPS]
eu: * 3, 04 1, drops 12
```

* `*` covers every packet type; a limit for one type goes before it, whether
  lower or higher. `filter hops scope eu 02 off` puts that type back on `*`.
* `filter hops scope eu off` removes every limit of that scope.
* As in `filter hops`, a flood that already made `max` hops is not relayed; `0`
  relays none.
* Up to 6 scopes. The region name is matched exactly, with or without a leading
  `#`; a parent region does not cover the regions below it.
* Only regions on this repeater's `region` list can match. Floods of other
  regions are dropped before the filter.
* With `filter multipart on`, the type inside a MULTIPART packet counts too.
* Limit `02`, `03` and `08` alike: they are the message, its confirmation and
  the route back.
* Drops are listed per scope here and as `scope hops` in `filter stats pq`.
* The sender picks the scope, so this holds back wide default settings, not
  someone who switches to another scope.

## Multipart check

```text
filter multipart on
filter multipart
> Filter: multipart check on, drops 0
```

A MULTIPART packet wraps another type (the low 4 bits of its first byte).
With the check on, it must also pass the `filter hops` and
`filter hops unscoped` limits of the wrapped type, so a wrapper cannot carry
a blocked type (for example GRP_DATA with `filter hops 06 0`) past them.

## Full-key rules

Adverts carry their origin's full public key and logins (ANON_REQ) their
sender's. A full-key rule matches one key exactly, by a prefix of 4 to 8 bytes
(8 to 64 hex digits; only the first 8 bytes are compared).

```text
filter key add 0bbd84b0              -> block that key
filter key add 0bbd84b0 3600         -> one packet per 3600 s
filter key list
> Keys 1/16
0BBD84B0 1/3600s x12
filter key remove 0bbd84b0
filter key clear
filter stats key
```

* When several rules match, the longest prefix wins, so a narrow rule can make
  an exception to a broad one.
* A packet that a later rule drops does not use up the throttle.
* Applies to flood and direct packets, before the access-list exemption, so a
  rule beats the access list.
* Other packet types carry at most one byte of their sender and are never
  matched.
* An advert's key is verified by its signature before it is relayed. A
  login's key is only claimed: a sender can use another key, so a rule only
  catches those that keep theirs.
* Up to 16 rules. Several devices that share one key (a firmware default, for
  example) are all caught by one rule.

## Login sweeps

```text
filter flow sweep 10 60
filter flow sweep
> Filter: flow sweep 10 targets per 60 min, drops 0, keys 0
```

Counts, per login key, the **different nodes** it logs in to through this
repeater. Within the window, logins to a node the key already used pass; a
login to one more node beyond `targets` is dropped. This catches bots that log
in to dozens of nodes, each time staying under the per-target flow limit.
`targets` is 0-16 (0 = off) and `minutes` 1-1440. Access-list contacts are
exempt. Logins only: requests carry one byte of their sender, too little to
count by.

## Dead targets

```text
filter flow dead 10 60
filter flow dead
> Filter: flow dead after 10 unanswered, 1 per 60 min, drops 0, dead 0
```

Tracks request and login flows A→B (by their 1-byte destination and source).
Once the last `requests` requests from A to B saw **no reply** from B to A
here, the flow counts as dead: one request per `minutes` still passes as a
probe, the rest are dropped. Any RESPONSE, PATH or TXT_MSG from B to A clears
the flow at once, and a flow quiet for 24 hours starts over. Access-list
contacts are exempt.

The repeater only sees replies that pass through it. When replies return by
another route, a working flow can look dead; that is why the threshold should
be generous (10 or more) and why the probe keeps flowing. Try it in dry-run
and check the `dead` count first.

`filter flow dead flood` looks at flooded requests only: their replies are
flooded too, so they normally pass here, while the reply to a routed request
may take another path. The recommended profile uses it, with a threshold of 6.
`filter flow dead all` (the default) looks at routed requests as well.

## Unanswered direct messages

```text
filter flow dead txt 10 60 30
filter flow dead txt
> Filter: flow dead txt after 10 unanswered in 60 min, 1 per 30 min, drops 0, dead 0
```

A sender that never gets an answer never learns a route, so each message (and
each retry) floods the whole scope. Once a sender flooded `messages` direct
messages to one contact within `minutes` without anything coming back, further
floods of that pair are dropped, except one per `probe` minutes (30 when left
out). Any RESPONSE, PATH or TXT_MSG back from the contact clears the pair at
once; the acknowledgement of a flooded message is such a PATH.

* Routed messages are never counted or dropped, and access-list contacts are
  exempt.
* Apps resend a message that is not acknowledged, so 10 packets are about 3 to
  5 messages to someone who is offline.
* Sender and contact are one byte each: another pair with the same two bytes
  shares the count.

## Unknown channels

```text
filter flow unknown 6 600
filter flow unknown
> Filter: flow unknown 6/600s, drops 31, 2 flows
GRP 62@1111 x24 300s
GRP 62@6148 x7 300s
```

Gives group traffic on channels this repeater has no key for its own, tighter
flow budget instead of the `group` one: a burst, then one packet per `secs`,
for each channel hash and first relay. Known channels keep the `group` budget:
`Public`, the watch list, and channels named in a scope rule or the allowlist.
**A `#name` channel counts as unknown until it is on one of those lists**, so
add the public ones people use around you (`filter watch add #name`).

* Works while `filter flow on`. `off`, or a burst of 0, puts these channels
  back under `group`.
* A flow that arrives like clockwork refills at half the rate, as for the
  other classes: with `6 600` a message every 5 minutes drops to about one
  every 20 minutes.

## Low battery

```text
filter lowbat 3600 3750
filter lowbat
> Filter: lowbat ok, 3912 mV, below 3600/back 3750 mV, for 86400s, low 0x, drops 0
filter lowbat off
```

A softer step than the battery gate (`bat.gate`), which stops relaying
altogether. Below the first voltage, until the battery is back at the second:

* unscoped floods are only relayed when heard from the sender itself;
* flood adverts of other nodes are not relayed (this node's own still go out);
* every flow has half its burst and half its rate.

Scoped traffic keeps its hop limits, and routed packets and access-list
contacts are not affected. The saved settings do not change. The battery is
read every 10 s and six readings in a row must agree; a board without a
battery reading never goes low. The two features are independent: use
`bat.gate` with a lower voltage as the last resort. The voltages above suit one
Li-ion cell; other chemistries need other values.

## Energy saved

```text
filter stats power
> Filter: saved 5230 s of TX, about 174.3 mAh at 120 mA (default)
filter power 600
```

The airtime of the dropped packets (`filter stats air`) times the transmit
current. The current is an assumption: 120 mA suits a plain SX1262 at 22 dBm;
set the real value of a board with a power amplifier with `filter power <mA>`.
`clear stats` starts over.

## Discovery replies

```text
filter discover 1 60
filter discover
> Filter: discover replies 1 per 60s, held 0
```

Limits how many "who is near me" (node discovery) requests this repeater
answers: at most `max` (1-60) replies per `secs` (1-3600), on top of
MeshCore's own limit of 4 per 2 minutes. `filter discover off` (or a max of
0) leaves MeshCore's limit alone. Useful where scripts send discovery requests
in bursts and every repeater in range answers each one.

## Channel scope rules

```text
filter channel scope #lt lt,vno
filter channel scope Public lt,*
filter channel scope #bots none
filter channel scope
> Scope rules, drops 0
#lt: lt,vno
Public: lt,*
#bots: none
filter channel scope #lt off
```

Group messages (text and data) on a channel with a rule are relayed only when
the packet's region is in the list. `*` stands for unscoped floods; `scoped`
for any region, so only unscoped floods are dropped; `none`
relays nothing on that channel. Channels without a rule are not affected.

* A channel is `Public`, a `#name`, or a label from the watch list, so a
  private channel added with `filter watch add <label> <hex key>` can have a
  rule too. Its key is never shown.
* The channel is matched by its hash byte, then by the message MAC under its
  key, as for channel blocking.
* A channel nobody gave you the key of can only be matched by its hash byte:
  `filter channel scope hash 62 scoped`. The channel is two hex digits, or a
  name whose hash byte is used. It also hits other channels with that byte
  (about one in 256), except the ones this repeater holds the key of (see
  [Channel Blocking](#channel-blocking)). A rule by key goes first.
* Up to 8 rules; a list is up to 31 characters.
* Region names are not secret: anyone can tag a message with an allowed
  region. A rule stops misconfigured apps and lazy spam, not a determined
  sender.

## Channel allowlist

```text
filter channel only Public,#lt,club
> Filter: channel only on
filter channel only
> Channel only on, drops 0: Public,#lt,club
filter channel only off
```

An incident mode: while on, group messages are relayed only on the listed
channels (up to 8, the same names as for scope rules); every other channel is
dropped. New channels people create are dropped too, so switch it off once
the incident is over.

## Advert time check

```text
filter advert time on
filter advert time 120
filter advert time
> Filter: advert time check on, skew 120 min, replays 0, future 0
```

Remembers, per advert origin, the newest timestamp relayed. An advert whose
timestamp is not newer is a **replay** (an old advert sent again) and is
dropped; one dated more than the skew (default 60 min, 1-10080) ahead of this
repeater's clock is **future-dated** and dropped too.

* Origins whose clock is unset (timestamps before 2025) are never judged as
  replays, so a node that reboots without a clock still gets through.
* The future check needs this repeater's clock set; with an unset clock only
  replays are judged.
* nRF52 repeaters on firmware without the clock fix of pq3.3 run 28 hours ahead
  for every 48.5 days of uptime. The recommended profile uses a skew of 3 days,
  so their adverts still pass.
* The memory holds 256 origins, is in RAM, forgets an origin after 72 hours, and starts empty
  after a reboot. It works next to the advert window (`filter advert
  <hours>`), which limits how often an origin's adverts pass.

## Loop Check

A flood that went round a loop of repeaters carries the same repeater in its
path twice. With the loop check on, the repeater does not relay such a flood:

```text
filter loop
> Filter: loop check off
filter loop on
> Filter: loop check on
```

Only paths with 2- or 3-byte hashes are checked. With 1-byte hashes two
different repeaters share a hash once in 256, so on a long path a repeat does
not show a loop, and those floods are never touched. Direct-routed packets and
priority packets of ACL contacts are never affected.

The core setting `set loop.detect` only looks for *this* repeater's own ID in
the path. The loop check catches a loop between any repeaters on the way,
before the packet comes round to this one.

The check runs right after the [minimum path hash size](#minimum-path-hash-size)
and before the path block, hop limits and rate limits, so a looped flood never
uses up the rate budget of its packet type. It follows `filter on` / `filter off`
and [dry-run](#dry-run), and its drops count toward the saved airtime. Drops
are reported by `filter stats loop`.

Default:

```text
off
```

## Made-Up Hops

A sender writes the start of its own path, so spam can carry hops it never took.
One known generator puts 3 to 6 made-up hops in front, all from one fixed list
of real repeater hashes. One such hop says nothing; several in a row do. `filter
forged` drops a channel flood (GRP_TXT or GRP_DATA) when the **first 3 hops are
all on your list**, in any order:

```text
filter forged add 011e,01c8,0490
> Filter: forged added 3, already listed 0, total 3/128
filter forged list
011E,01C8,0490
filter forged remove 01c8
> Filter: forged removed 1, not listed 0, total 2/128
filter forged clear
> Filter: forged list cleared
```

* A hash is 4 or 6 hex digits (2 or 3 bytes); up to **128** fit. Separate them
  with commas, **without spaces**. One bad hash, or more than fit, and the whole
  command changes nothing.
* The list is empty, and the rule inactive, until you fill it.
* A hop is only compared with entries of its own width: `011E` never matches the
  3-byte hop `011E8D`. Paths with 1-byte hops never match.
* `filter forged run <2-8>` sets how many hops from the start must be listed
  (default 3). A path shorter than that is relayed.
* Adverts, direct messages, logins and every other type are left alone, and so are
  direct-routed packets.
* Nothing is decrypted, so it also works on channels this repeater has no key for.
  For the same reason `filter allow` cannot make an exception to it.
* A long list is read in pages: a reply ending in `more: <n>` goes on with
  `filter forged list <n>`.

This differs from [`filter path`](#blocked-path-prefixes), which drops a flood of
any type when any **one** hop matches. Do not put this list there: these are real
repeaters, and everything passing through them would be dropped.

**The list holds real repeaters.** A sender whose traffic really starts at three
of them in a row is dropped too. Build the list from spam you see yourself, try
it with `filter dryrun on` first, and leave out the repeaters real routes near
you start with. Dutch-MeshCore publishes a list for a generator active on the
Dutch channels in its own filter reference.

Drops are reported by `filter stats forged`.

## Airtime per Neighbour

The repeater adds up how long each neighbour has been transmitting over the past
hour. The last hop of a flood's path is the repeater it was just heard from, so
every copy received counts for that hop, duplicates and dropped packets included.

```text
filter air
> Air: limit 10%, gate off
A1B2 11.4% over, C3D4 4.1%, 0E1F 0.6%
```

With the gate on, a neighbour that reaches the limit is cut off: channel messages
(GRP_TXT), channel data (GRP_DATA) and adverts that come in through it are no
longer relayed, until enough of its airtime is over an hour old.

```text
filter air gate on
> Filter: air gate on
filter air limit
> Filter: air limit auto (10%)
```

* The gate is **off** by default. The meter always runs, also with `filter off`.
* `auto` is the legal duty cycle of the tuned frequency: 10% (360 seconds an hour)
  on 869.4-869.65 MHz. Outside 863-870 MHz there is none, and the gate does
  nothing until you set a limit: `filter air limit <1-100>`.
* Direct messages, logins and their replies, direct-routed packets and channels on
  the active channel allowlist still pass.
* A neighbour that keeps sending stays blocked: what is dropped is metered too.
* Neighbours are told apart by the first 2 bytes of their hash. Floods with 1-byte
  hops, or without a hop yet, are neither metered nor gated.
* The 32 busiest neighbours are kept, in RAM: after a reboot, or
  `filter air clear`, counting starts at zero.
* Time expires in steps of 5 minutes, so the window is 55 to 60 minutes.
* On a repeater with a second radio preset, only the home preset is metered.

**Before you turn the gate on:**

* **A dropped message is gone.** A copy of it arriving through another neighbour
  counts as a duplicate and is not relayed either.
* **It hits busy repeaters, not only bad ones.** A well-placed repeater mostly
  sends other people's traffic. Look at `filter air` for a few days first, or use
  `filter dryrun on` (which holds for the whole filter).
* **Hops can be made up.** Someone in direct range can end a path with another
  repeater's hash and use up its airtime here. Channel floods made up entirely of
  hops on the [`filter forged`](#made-up-hops) list are not counted, so fill that
  list; other made-up hops are.
* **It is an indication, not proof.** Packets that name no sender are missed, and
  the EU rules allow other techniques instead of a duty cycle.

Drops are reported by `filter stats air gate`; `filter stats air` is still the
airtime saved by the whole filter.

---

# Blocked Path Prefixes

Every flood packet carries the IDs of the repeaters that relayed it. When one
upstream repeater keeps injecting junk, block its ID prefix and everything that
travelled through it is dropped here, without needing the key to any channel.

List the blocked prefixes:

```text
filter path list
A1B2,C3
```

With nothing blocked the reply is `None`.

Block a prefix:

```text
filter path add <hex>
```

Example:

```text
filter path add a1b2
> Filter: path A1B2 added
```

A prefix is 2 to 8 hex digits (1 to 4 bytes), case-insensitive. Up to
**8 prefixes** can be blocked. A packet is dropped when **any** entry of its
path starts with a blocked prefix.

Unblock a prefix:

```text
filter path remove A1B2
> Filter: path A1B2 removed
```

Two things to know:

* A prefix is compared against one path entry at a time, aligned to the
  packet's path hash size (chosen by whoever sent the packet). `A1B2` is one
  2-byte ID: it matches an entry starting `A1B2`, never the two 1-byte entries
  `A1` then `B2`. A prefix **longer** than a 2- or 3-byte hash matches an entry
  equal to its first bytes, so a full repeater ID (`A1B2C3D4`) catches that
  repeater on 2-byte (`A1B2`) and 3-byte (`A1B2C3`) traffic.
* A longer prefix is never cut down to a **1-byte** entry: one byte is shared
  by about 1 in 256 repeaters, and a nearby one that happens to share it would
  be blocked too. To block 1-byte traffic through a repeater, add its 2-digit
  prefix (`A1`) as well, knowing it drops every repeater starting with `A1`;
  or drop 1-byte traffic altogether with `filter hash 2`.

Drops per prefix are reported by `filter stats path`.

## First hops only

The first entries of a path are the repeaters where a packet entered the mesh;
the later ones only passed it on. To drop traffic that *comes from* a known-bad
area without hitting traffic that merely *travels through* it, match the
prefixes against the first hops only:

```text
filter path first 2
> Filter: path match first 2 hops
filter path first off
> Filter: path match any hop
```

* `<n>` is 1 to 3: entry 1 is the first repeater that relayed the packet. A
  path shorter than `<n>` is checked whole.
* The same list is used; the setting only changes which entries are compared.
  `off` (the default) compares every entry, as before.
* Matching is otherwise unchanged, the 1-byte rule included: a 2-digit prefix
  matches a 1-byte entry, a longer one never does. That rule stays because a
  1-byte hash is shared by about one repeater in 256; looking at only the first
  hops makes a chance match less likely than in the whole path, not unlikely
  enough to cut a full repeater ID down to one byte. To catch 1-byte traffic
  entering through an area, add its repeaters' 2-digit prefixes, knowing each
  one also catches every other repeater starting with them.
* It applies to every flood packet the path list applies to; direct and
  priority packets are never touched.

**The path is not proof of where a packet came from.** Each repeater adds its
own ID, but the sender writes the start of the path and can put any IDs there,
or none. A sender that wants to can make its traffic look as if it entered
somewhere else, so this is a way to cut down a nuisance, not a guarantee.

`filter stats path` gets a second line with how many packets were relayed
because the blocked prefix was only further along their path.

---

# Sender and Text Rules

Group texts decrypt to `SenderName: message text`. A sender rule matches the
name, a text rule matches the message, and each rule either **blocks** every
match, **throttles** it (one match per N seconds slips past, the rest are
dropped), or **doses** it (the rule decides only a percentage of its matches).
This is the tool for one bot flooding a channel you would rather keep: slow it
down instead of muting the channel.

```text
filter sender add <name> [secs] [prob]
filter text add <pattern> [secs] [prob]
```

| Argument | Meaning |
| -------- | ------- |
| `name` | Sender name, exact and case-sensitive. End it with `*` for a prefix (`Bot*` matches `Bot1`, `BotXY`); a lone `*` matches every sender. Up to 15 characters. See also [Pattern syntax](#pattern-syntax). |
| `pattern` | Text to find anywhere in the message, case-sensitive. Start it with `^` to match only at the beginning, end it with `$` to match only at the end. No literal spaces (the CLI splits at them): write `\s` for a space. Up to 23 characters. See also [Pattern syntax](#pattern-syntax). |
| `secs` | `0` (default) blocks. `1`–`65535` throttles: one matching message per that many seconds passes, the excess is dropped. |
| `prob` | `1`–`100` (default `100`): the share of matches the rule decides. `50` drops half. `0` is rejected: remove the rule instead. |

Examples:

```text
filter sender add SpamBot            # drop everything SpamBot says
filter sender add Bob 60             # Bob gets one message a minute; the rest is dropped
filter sender add Bot* 0 50          # every Bot… name loses half its messages
filter text add ^BEACON              # drop messages that start with BEACON
filter text add RX_in_place 600      # at most one such report per 10 minutes
filter sender remove Bob
```

How the rules are applied:

* Sender rules are evaluated top to bottom, then text rules, on every group
  text the repeater can decrypt. **The first rule that decides drops the
  packet.** A rule that *steps aside* (a failed dosing roll, or a throttle pass
  within budget) leaves the decision to the next rule, so a throttled sender
  can still be caught by a later catch-all.
* A throttle window is not extended by over-rate messages: a sender pushing
  hard still gets exactly one pass per window. Throttle state lives in RAM, so
  the first match after a reboot is a free pass.
* Dosing rolls per received packet with the same random source as the soft
  cutoff; a retransmitted copy rolls again.
* Only **plain** group texts carry a `Sender: text` shape. Binary group data,
  adverts and everything else never match a sender or text rule.
* Up to **8 sender rules** and **8 text rules**. Adding a rule that already
  exists, or beyond the limit, fails.

## Pattern syntax

Beyond the forms above, a sender name or text pattern can use:

| Syntax | Meaning | Example |
| ------ | ------- | ------- |
| `[abc]` `[a-z]` `[^0-9]` | One character from the set (with `^`: not from it) | `Bot[0-9]` matches `Bot7` |
| `x{n}` `x{n,}` `x{n,m}` | The previous character or set exactly n, at least n, or n to m times (0-64) | `Bot[0-9]{2,4}` |
| `.{n,m}` | Any characters, counted (a `.` without a count is a plain dot) | `^BEACON.{0,6}#` |
| `a\|b` | Either alternative; each one follows the sender/text rules on its own | `^ping$\|^test$` |
| `$` at the end | Text must end here (text rules) | `!!!$` |
| `\s` | One whitespace character (space, tab, line break); also inside a set. The CLI splits commands on spaces, so this is the only way to match a space | `koop\snu`, `.{0,64}\s` (sender ending in a space) |
| `\c` | The character `c` literally (a `\` at the very end is a plain backslash) | `5\$`, `Bob\*` |

A pattern without `[`, `{`, `|`, `\` or `$` is matched exactly as before.
Matching is byte by byte, so a set holds plain ASCII characters, not
multi-byte emoji. Before `\s` existed, `\s` meant a plain `s`; a rule
written that way now matches whitespace instead. A pattern with broken syntax (`Bot[0-9`, `a{2`) is refused
with `> Filter: error bad <pattern> syntax`. The matcher works within a fixed
step budget, so no pattern can stall the repeater: one that runs out counts
as *no match* and the message is forwarded.

Names that end in a space look like an existing name and are a common way to
impersonate someone. To drop them, and the replies that mention them:

```text
filter sender add .{0,64}\s          # sender name ends in whitespace
filter text add @\[.{1,32}\s\]      # a mention like @[Name ] ...
```

## Allow exceptions

An allow exception lets a sender's messages past every sender and text rule,
for example a club station that must always get through a catch-all:

```text
filter allow add <sender> [channel]
filter allow remove <sender> [channel]
filter allow list
```

`sender` takes the same patterns as a sender rule. `channel` is `Public`, a
channel on the watch list (a private one by its name), or a `#name`; leave it
out (or write `any`) for every channel the rules read. Remove an exception
with the same channel it was added with.

```text
filter sender add *                  # nobody may talk ...
filter allow add PA1XYZ Public       # ... except PA1XYZ on Public
> Filter: allow PA1XYZ on Public added
filter allow list
PA1XYZ@Public
filter stats allow
PA1XYZ@Public: 14
```

An exception only skips the sender and text rules. The rate limit, the
message age limit and channel blocking still apply. Up to **8** exceptions;
like the rules they match the name *in the message*, not a verified identity.
`filter stats allow` counts every message from a sender an exception covers,
whether or not a rule would have dropped it.

## Which channels the rules can read

The rules only see traffic the repeater can decrypt. **Public** is always
readable. For a `#name` channel the key is derived from the name, exactly as
the companion apps do, so add it to the watch list and it becomes readable too:

```text
filter watch add #bots
> Filter: watch #bots added
filter watch list
Public (11),#bots (a3)
```

The name must start with `#`, since the key is derived from the whole name;
`filter watch add bots` is refused. A name without `#` is only accepted
together with a key (below).

Channels share a one-byte hash, so a watched channel may share it with another
watched channel or with Public. Every key with the packet's hash byte is tried
until one opens it, so each of them is read.

Up to **4** watched channels. A watched channel is *read*, not blocked; to block one use
`filter channel add`. A message on a watched channel is only decrypted when
at least one sender or text rule exists or the [message age limit](#message-age-limit)
is on, so the watch list costs nothing until you use it.

### Private channels

A private channel has a random key instead of one derived from a name. Add it
with that key, as 32 hex digits (128-bit) or 64 hex digits (256-bit), and a
name of your choice to refer to it:

```text
filter watch add ops 8b3387e9c5cdea6ac9e5edbaa115cd72
> Filter: watch ops added (private key)
filter watch list
Public (11),#bots (a3),ops (5f key)
```

The key is never shown again: not in the reply, the list or the statistics.
It is stored in `/filter_prefs` (like the companion apps store their channel
keys), so anyone with access to the repeater's admin CLI or its flash can read
the channel. Only add a key you are entitled to use, and remove it with
`filter watch remove ops`, which also wipes it from the file.

Drops per rule are reported by `filter stats sender` and `filter stats text`;
throttle passes are shown alongside.

---

# Channel Blocking

List blocked channels, with the channel hash byte the filter matches on:

```text
filter channel list
#bot (a3),#test (5c hash)
```

`hash` marks an entry added with `filter channel add hash` (see below).

With nothing blocked the reply is `None`. Drops per channel are reported by
`filter stats channel`.

Add a blocked channel:

```text
filter channel add <channel_name>
```

Examples:

```text
filter channel add #bot
> Filter: channel #bot added
```

The channel hash is one byte, so about one channel in 256 shares it with
`#bot`. A packet with a matching hash byte is therefore only dropped when its
MAC also checks out under the key of `#bot` (the key the apps derive from the
name). Other channels with the same hash byte are still forwarded.

A channel name starts with `#` (the key is derived from the whole name, `#`
included), or is `Public`. Any other name, `bots` or `public` for example,
would block a channel no app uses, so it is refused with
`> Filter: error channel is #name or Public`. A name is at most 31
characters, including the `#`; a longer one is refused with `Failed`.

Block on the hash byte alone, including every other channel that shares it:

```text
filter channel add hash <channel_name>
```

Example:

```text
filter channel add hash #test
> Filter: channel #test added (hash only)
```

PQ-mesh: the hash byte itself works too, for a channel whose name or key you
do not know:

```text
filter channel add hash 62
> Filter: channel 62 added (hash only)
```

PQ-mesh: a hash-only entry spares channels this repeater holds the key of
(`Public`, the watch list, channels in a scope rule or the allowlist), other
than the one the entry names. So put your own private channel on the watch list
(`filter watch add <label> <hex key>`) and it keeps working when it shares the
byte. `filter stats channel` then ends with `known channels passed: <n>`.

Adding a channel that is already on the list switches it between the two
modes. Entries saved by older firmware load as key entries.

Remove a blocked channel:

```text
filter channel remove <channel_name>
```

Example:

```text
filter channel remove #test
> Filter: channel #test removed
```

Up to **16 channels** can be blocked.

Only **Group Text (GRP_TXT)** packets are affected.

---

# Minimum Path Hash Size

Display the current value:

```text
filter hash
> Filter: minimal 1 bytes path hash size
```

Configure the minimum path hash size:

```text
filter hash <bytes>
```

Allowed values:

```text
1
2
3
```

Example:

```text
filter hash 2
> Filter: OK
```

Packets containing fewer path hash bytes than configured are discarded.

Be careful with this one. Nodes flood with 1-byte path hashes by default, so a
minimum of `2` discards nearly all flood traffic rather than just the abusive
part. `filter stats hash` shows exactly that.

Default:

```text
1
```

---

# Malformed Group Message Filtering

Display the current setting:

```text
filter malformed
> Filter: malformed text scan off
```

Enable validation:

```text
filter malformed on
> Filter: malformed scan on
```

Disable validation:

```text
filter malformed off
> Filter: malformed scan off
```

When enabled, Group Text packets are checked for:

* Valid timestamp
* Timestamp within ±1 week
* Valid message structure
* Non-empty text
* Valid UTF-8 encoding

The ±1 week check is skipped while the repeater's clock has not been set (see
[Message age limit](#message-age-limit)); a zero timestamp is always rejected.
The malformed scan reads the Public channel only. A packet the Public key cannot
open (a private channel whose hash byte happens to equal Public's, `11`) is not
judged and passes.

Default:

```text
off
```

---

# Message Age Limit

Drops group texts whose timestamp is more than a set number of minutes away
from the repeater's clock, in either direction. Old messages that are replayed
or trickle in late are not repeated again, and neither are messages stamped
ahead of time (a spammer setting the date days into the future).

```text
filter age 60
> Filter: OK
filter age
> Message age: max 60m, dropped 0
filter age off
> Filter: OK
```

* Range **1-10080 minutes** (one week). `off` or `0` turns it off. Default: off.
* It checks the time the **sender** put in the message against the repeater's
  own clock. The same limit applies to stamps in the future: with
  `filter age 60` a message stamped more than an hour ahead is dropped too.
* Only channels the repeater can read are checked: **Public**, plus every
  channel on the [watch list](#which-channels-the-rules-can-read) (`#name` or
  private). Direct
  messages and other channels are encrypted with keys the repeater does not
  have, so their age cannot be read and they are never dropped by this.
* It works independently of `filter malformed`.

**The repeater's clock must be right.** A repeater without a battery-backed
clock or GPS starts at a default date after a reboot, until it is synced (for
example with `clock sync` from a companion app). While the clock reads earlier
than 2026, the age limit does nothing, and `filter age` shows
`(clock not set, inactive)`. A clock that is set but wrong makes the limit
wrong in the same way, so check `clock` before relying on it. A repeater that
cannot be synced by hand can take its time from the adverts it hears with
`clock mesh on` (see the CLI reference); that time is plausible, not
authoritative.

**Choose a margin for other people's clocks.** A phone or node whose clock runs
behind stamps its messages in the past, one whose clock runs ahead stamps them
in the future. With a tight limit either kind is dropped. Start generous (for example `filter age 60`), try it with
`filter dryrun on`, and check `filter stats age` before going lower.

---

# Statistics

Display filter status:

```text
filter
> Filter on: Blocked [ Hops: 3 | Rate: 12 | Channel: 1 | Hash: 0 | Malformed: 2 ]
```

Display per-packet-type statistics:

```text
filter count
[TYPE: HOPS, RATE]
00: 0, 0
01: 0, 0
02: 0, 0
03: 0, 0
04: 0, 0
05: 2, 10
06: 0, 0
07: 0, 0
08: 0, 0
09: 0, 0
10: 0, 0
11: 0, 0
```

Meaning:

* Packet Type 05 (Group Text)
* 2 packets blocked by hop limit
* 10 packets blocked by rate limiting

## Per-topic detail

`filter` answers *how much was dropped*; `filter stats <topic>` answers *why,
and against which setting*. Each topic gets its own reply, so it has room for
detail that would not fit on the summary line.

```text
filter stats
> filter stats [ hops | rate | channel | hash | malformed | top | advert | path | air | sender | text | allow | age | snr | flow | key | pq ]
```

An unknown topic returns that same list.

Until something has actually been dropped, each topic says so rather than
printing an empty table:

| Command | Reply when nothing was dropped |
| ------- | ------------------------------ |
| `filter stats hops` | `> Filter: no hop drops recorded` |
| `filter stats rate` | `> Filter: no rate drops recorded` |
| `filter stats hash` | `> Filter: no path hash drops recorded` |
| `filter stats malformed` | `> Filter: no malformed drops recorded` |
| `filter stats top` | `> Filter: no source drops recorded` |
| `filter stats channel` | `None`, when no channels are blocked |
| `filter stats advert` | `> Filter: advert origin limit off`, when the window is 0 |
| `filter stats path` | `None`, when no prefixes are blocked |
| `filter stats air` | `> Filter: no airtime saved yet` |
| `filter stats sender` / `filter stats text` | `None`, when no rule is set |
| `filter stats age` | `> Filter: message age limit off`, when no limit is set |
| `filter stats allow` | `None`, when no exception is set |
| `filter stats snr` | `> Filter: min SNR off`, when no minimum is set |
| `filter stats flow` | The settings line with every count at 0 and no flows listed |

The counters live in RAM, so this is also what you see after a reboot or a
`clear stats`.

### hops and rate

Only the packet types that dropped something are listed, with the limit that
caused it in brackets:

```text
filter stats hops
[TYPE: DROPS(MAX)]
04: 326(8)
05: 8097(32)

filter stats rate
[TYPE: DROPS(LIMIT/SECS)]
02: 12(20/60)
```

Type 05 dropped 8097 packets against a hop limit of 32; type 02 dropped 12
against a limit of 20 per 60 seconds. That is the whole question — *is this
limit doing work, and is it set right* — in one line.

### hash

```text
filter stats hash
> Blocked 8097 [1B:8097 2B:0 3B:0]
  Top types: 04:5012 05:2100 02:985
```

The split is the path hash size the dropped packets carried. A large `1B`
figure against a minimum of 2 means the setting is rejecting ordinary traffic
rather than abuse — nodes flood with 1-byte path hashes by default.

### channel

```text
filter stats channel
#bot (a3): 412, #test (5c): 0
```

### malformed

```text
filter stats malformed
> Blocked 12 [ short:1 time:8 empty:0 utf8:3 ]
```

The reasons match the checks in order: payload too short, timestamp zero or
outside the one-week window, plain-text message with no text, and text that is
not valid UTF-8.

### top

```text
filter stats top
> Top drops: a3:412 5c:288 11:190
```

The source identities responsible for the most drops, worst first. The value on
the left is the 1-byte identity hash, which is all a packet carries, so distinct
nodes sharing a leading byte are counted together — treat it as a lead, not as
proof of which node is responsible.

Sources can only be attributed where the payload carries an identity: adverts,
and REQ, RESPONSE, TXT\_MSG, ANON\_REQ and PATH packets. ACK and TRACE hold no
identity and group traffic is encrypted, so those drops appear only in the
totals.

### advert

```text
filter stats advert
> Advert origins: window 48h, dropped 132, cache 87/2048
```

The window in force, the adverts dropped because their origin had already
passed inside it, and how many origins the cache remembers against the number
it is sized for (more still work; see [Per-Origin Advert Window](#per-origin-advert-window)).

### snr

```text
filter stats snr
> Min SNR: -7.5dB, dropped 204
```

### flow

```text
filter stats flow
> Flow on, direct on, 37/128 flows. Drops req 412, conv 9, group 0, anon 31 (direct 398, machine 377)
REQ 82>64 x377 19s M
ANON 9F3A12>B4 x31 41s
```

Settings, drops per class, how many of those were direct-routed and how many
came from a flow timed like a machine, then the worst flows: the flow as it
appears on air (`REQ` source>destination, `CNV`, `GRP` channel@first relay,
`ANON` sender key>destination), drops, mean interval, and `M` for a machine.
The list ends in `..` when it does not fit.

### age

```text
filter stats age
> Message age: max 60m, dropped 37
```

The limit in force and the group texts it dropped. While the clock is not set
the line ends in `(clock not set, inactive)`.

### path

```text
filter stats path
A1B2: 412, C3: 0
```

Drops per blocked prefix, so you can tell which entry is doing the work.

### sender and text

```text
filter sender list
Bob throttle 60s,Bot* block 50%,SpamBot block

filter stats sender
Bob: 12 (pass 3), Bot*: 40, SpamBot: 5
```

The setting view shows each rule's mode; the stats view shows the drops it
caused and, for a throttle, how many messages it let pass within budget.

### air

```text
filter stats air
> Filter: saved airtime 214500 ms (3m 34s)
```

The estimated time-on-air the dropped packets would have taken to retransmit,
using the same estimate the repeater bills its own airtime with. In dry-run it
is what the drops *would* have saved. This is usually the number that matters
on a shared channel.

## Limits

Counters saturate rather than wrap, so a busy repeater reports `4294967295`
instead of rolling back to a small number. A per-entry count (channel, path
prefix, sender or text rule) belongs to the entry: removing it clears its
count, so the next entry added in its place starts from zero. The totals keep
every drop. Any reply clipped by the 160-byte
reply buffer ends in `..`.

Statistics are reset together with the repeater statistics.

---

# Persistent Configuration

Filter settings are stored in:

```text
/filter_prefs
```

The following settings persist across reboots:

* Filter enabled/disabled
* Hop limits
* Rate limits
* Blocked channels
* Minimum hash size
* Malformed message filtering
* Dry-run
* Advert window (hours)
* Blocked path prefixes
* Sender rules, text rules, allow exceptions and the watch list (including private channel keys)
* Minimum SNR
* Message age limit

The PQ-mesh policies (see [PQ-mesh Policies](#pq-mesh-policies)) are stored
separately in `/pq_prefs`; without that file every one of them is off.

Files written by older firmware are shorter; the settings they do not contain
load at their defaults. The advert origin cache is not persisted.

---

# Recommended Configuration

In any case, if you want to block the spammer (July 2026), make sure to use the following, which is included in the busy repeater example, but not in the typical repeater.

```text
filter rate 02 5 60
```

## Typical Public Repeater

```text
filter on
filter hash 1
filter malformed on
filter rate 05 20 60
filter rate 02 20 60
filter hops 05 32
```

## Busy or Abused Repeater

```text
filter on
filter hash 2
filter malformed on
filter rate 05 10 60
filter rate 02 5 60
filter rate 04 5 60
filter advert 24
filter hops 05 16
filter hops 02 16
filter hops 04 8
```

Take into account that `filter hash 2` will block (not forward) all "legacy" packets that are not using multibyte paths.

## PQ-mesh Repeater (anti-flood baseline)

A field-tested starting point: stop third-party data traffic, limit each flow
on its own, including polling over learned routes, and cap advert loops from
bootlooping nodes.

```text
filter on
filter flow on
filter flow direct on
filter hops 06 0
filter advert 40
filter malformed on
filter age 60
```

Everything else stays at its default, including the flow limits
(`req 3/60s`, `conv 6/20s`, `group 10/12s`, `anon 4/150s`) and
`filter flow acl 4`. PQ-mesh release builds apply a profile built on this
baseline by themselves on a fresh install (see
[Recommended profile](#recommended-profile)).

* `filter hops 06 0` stops relaying GRP_DATA (third-party app data) beyond the
  sender's neighbours.
* `filter advert 40` relays each node's advert at most once per 40 h. Keep the
  window below the flood advert interval of the repeaters around you, or their
  regular adverts are held back too.
* Save your own companion in the repeater's access list as Admin, so admin
  sessions relayed through it get the wider flow burst (see
  [Access list](#access-list)).
* On a new repeater, start with `filter dryrun on` for a few days, check
  `filter stats flow` and `filter stats advert`, then `filter dryrun off` and
  `clear stats`.

Optional, against automated polling and sweeps (try each in dry-run and check
`filter stats pq`):

```text
filter hops unscoped 00 1
filter hops unscoped 07 1
filter flow sweep 10 60
filter flow dead 6 60
filter flow dead flood
filter flow dead txt 10 60 30
filter hops unscoped 04 3
filter advert time on
filter loop on
```

## Blocking a Noisy Channel

```text
filter channel add <channel_name>
```

Monitor the output of:

```text
filter
filter stats channel
```

to understand the effect. `filter stats channel` reports the drops per blocked
channel, so you can tell which entry is doing the work. Take into account that this will prevent your repeater from forwarding the packet to other repeaters and companions, but it will still receive them.

---

## Slowing One Sender Down Instead of Muting Them

```text
filter watch add #test
filter sender add Bob 60
filter stats sender          # Bob: <drops> (pass <passes>)
```

Bob still gets one message a minute through this repeater. Like every sender
rule this matches the *name in the message*, not a verified identity: a
renamed sender evades it.

## Isolating One Upstream Repeater

```text
filter path add <hex prefix>
```

Monitor `filter stats path` to confirm the entry is doing the work, and
remember that a short prefix also catches every other repeater whose ID starts
the same way.

## Sizing a Setting Before Enforcing It

```text
filter dryrun on
... apply the settings you are considering ...
filter stats air
filter dryrun off
```

Nothing is dropped while dry-run is on; the counters show what *would* be.

---

# Important Notes

* Filtering is disabled by default. You have to enable it.
* In dry-run every drop is counted but nothing is dropped; the status line ends in `(dry-run)`.
* Only forwarded packets are filtered.
* Direct-routed packets bypass the filter, except for the per-flow limiter when `filter flow direct on` is set.
* Channel blocking only affects `GRP_TXT` packets.
* Malformed message validation only applies to `GRP_TXT` packets.
* Rate limits are applied per packet type, not per sender. The advert window is the exception: it is per origin.
* Path prefixes are matched against one path entry at a time; a prefix longer than a 2- or 3-byte hash matches an entry equal to its first bytes, and is never cut down to a 1-byte entry.
* Sender and text rules read only Public and watched channels (`#name` or private), only plain group texts, and match names as text, not verified identities.
* The minimum SNR applies to every relayed flood; direct-routed and priority packets bypass it.
* The message age limit reads the same channels and trusts the repeater's clock; it is inactive while that clock is not set.
* Statistics live in RAM only. They are cleared on reboot and by `clear stats`, and they are never written to `/filter_prefs`.
* Counters saturate at their maximum rather than wrapping around to zero.
* A reply that does not fit the 160-byte CLI buffer ends in `..`.
* `filter <setting>` shows and changes a setting; `filter stats <topic>` reports what it dropped.

---

# Error Replies

| Reply | Cause |
| ----- | ----- |
| `> Filter: command error` | Unrecognised subcommand |
| `> Filter: error <type> range is 0-11` | Packet type outside `00`–`11`, or not a number |
| `> Filter: error <max_hops> range is 0-64` | Hop limit outside `0`–`64`, or not a number |
| `> Filter: error <limit> and <soft> range is 0-65535` | Rate limit or soft cutoff out of range, or not a number |
| `> Filter: error <secs> must not be negative` | Negative rate window |
| `> Filter: error hash bytes range is 1-3` | Minimum path hash size outside `1`–`3`, or not a number |
| `> Filter: error <hours> range is 0-720` | Advert window outside `0`–`720`, or not a number or `off` |
| `> Filter: error <minutes> range is 1-10080, or off` | Message age limit out of range or not a number |
| `> Filter: error path prefix is 2-8 hex digits` | Path prefix empty, odd-length, longer than 4 bytes, or not hex |
| `> Filter: error <secs> range is 0-65535, <prob> range is 1-100` | Sender/text rule argument out of range or not a number |
| `> Filter: error <pattern> max 15 chars` / `max 23 chars` | Sender name or text pattern too long |
| `> Filter: error bad <pattern> syntax` | Unclosed `[` or `{`, a bad count or an empty alternative |
| `> Filter: error <sender> max 15 chars` | Allow exception sender pattern too long |
| `> Filter: error <hex key> is 32 or 64 hex digits` | Private channel key of the wrong length or not hex |
| `> Filter: error <dB> range is -30 to 20, or off` | Minimum SNR out of range or not a number |
| `> Filter: syntax error 'filter malformed <on \| off>'` | Wrong argument |
| `> Filter: syntax error 'filter dryrun <on \| off>'` | Wrong argument |
| `> Filter: syntax error 'filter hops <type> <max_hops>'` | Wrong number of arguments |
| `> Filter: syntax error 'filter rate <type> <limit> <secs> [soft]'` | Wrong number of arguments, or a window that is not a number |
| `> Filter: error channel is #name or Public` | `filter channel add` with a name that does not start with `#` and is not `Public` (also `filter channel add hash` without a name) |
| `> Filter: error watch is #name, or <name> <hex key>` | `filter watch add` without a key and with a name that does not start with `#` |
| `> Filter: syntax error 'filter channel [list \| add [hash] \| remove] <#name \| Public>'` | Wrong number of arguments |
| `Failed` | `filter channel add` with the list full or a name over 31 characters, or `remove` with no such channel; `filter path add` with the list full or the prefix already blocked, or `remove` with no such prefix; the same for `filter sender`, `filter text`, `filter watch` and `filter allow` (`watch add Public` also fails: it is always watched; `allow add` fails for a channel that is not Public, watched or a `#name`, and `allow remove` needs the channel the exception was added with) |

An unknown `filter stats` topic is not an error: it returns the list of topics.
