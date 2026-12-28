# PQ-mesh user manual

What each function does, when to use it, and the commands for it. Type the
commands in the MeshCore app or web configurator (repeater admin, command
line) or over USB. New to PQ-mesh? Start with
[Flash and run](pqmesh_owner_guide.md).

Every reply, limit and detail is in the
[filter reference](packet_filter_reference.md).

## Find what you need

| I want to… | Function |
| --- | --- |
| Use good settings without thinking about it | [Recommended profile](#recommended-profile) |
| Try a setting without dropping anything | [Dry-run](#dry-run) |
| See what the filter does | [Statistics](#statistics) |
| Limit how far a type of packet travels | [Hop limits](#hop-limits) |
| Keep the traffic of one region from travelling too far | [Hop limits per scope](#hop-limits-per-scope) |
| Stop one sender from flooding | [Flow limits](#flow-limits) |
| Stop bots that poll or log in everywhere | [Login sweeps](#login-sweeps), [unanswered requests](#unanswered-requests) |
| Stop messages to a contact that is gone | [Unanswered direct messages](#unanswered-direct-messages) |
| Stop direct message floods altogether | [Hop limits](#hop-limits), type `02` |
| Block a public channel | [Block a channel](#block-a-channel) |
| Limit a private channel nobody knows the name of | [Channels without a key](#channels-without-a-key) |
| Relay only certain channels | [Channel allowlist](#channel-allowlist) |
| Keep a channel inside its region | [Channel regions](#channel-regions) |
| Mute or slow down one sender | [Sender and text rules](#sender-and-text-rules) |
| Block one device for good | [Key rules](#key-rules) |
| Block traffic from one repeater | [Path block](#path-block) |
| Find out which repeater fills the airtime | [Airtime per neighbour](#airtime-per-neighbour) |
| Stop repeaters advertising all the time | [Adverts](#adverts) |
| Save the battery | [Power](#power) |

## Two words you need

**Flood or direct.** A *flood* is relayed by every repeater that hears it. A
*direct* packet follows a known route and costs far less. Most filters look at
floods only.

**Scoped or unscoped.** A *scoped* flood carries a region and is relayed only by
repeaters that allow that region. An *unscoped* flood goes everywhere.

Packet types have a number: `00` request, `01` response, `02` direct message,
`03` acknowledgement, `04` advert, `05` channel message, `06` channel data,
`07` login, `08` path. `filter types` lists them on the device.

## The basics

### On, off and reset

```text
filter on
filter off
filter reset
```

`filter reset` switches every filter off and empties every list.

### Recommended profile

A fresh install starts with a profile that suits a public repeater. On an
upgraded repeater, apply it yourself. **It replaces all filter settings and
lists.**

```text
filter profile
filter profile apply
```

What is in it: [Flash and run](pqmesh_owner_guide.md#2-thats-it-the-recommended-profile-is-on).

### Dry-run

Counts what would be dropped, but relays everything. Use it for a day or two
before you turn on something strict.

```text
filter dryrun on
filter dryrun off
```

### Statistics

| Command | Shows |
| --- | --- |
| `filter` | Totals per reason |
| `filter count` | Drops per packet type |
| `filter stats pq` | Drops of the PQ-mesh functions |
| `filter stats flow` | Flow limits and the worst flows |
| `filter stats top` | Senders with the most drops |
| `filter stats air` | Airtime saved |
| `clear stats` | Start counting again |

## Limit what floods

### Hop limits

How many hops a type of packet may have travelled before this repeater stops
relaying it.

```text
filter hops 06 0
filter hops unscoped 04 3
filter hops unscoped 04 off
```

The first line stops channel data (third-party apps). The second limits only
unscoped adverts, and the third removes that limit again.

To stop flooded direct messages completely, use `filter hops 02 0`. Messages
over a known route still pass, but **two people who have no route yet can't
find each other through this repeater**. `filter hops unscoped 02 2` is milder.

### Hop limits per scope

Some users set a wide region as the default scope in their companion, so
everything they send floods far. This limits one scope and leaves the others
alone.

```text
filter hops scope eu * 3
filter hops scope eu 04 1
filter hops scope eu off
```

The first line stops every flood with scope `eu` after 3 hops: direct messages,
channels, adverts, logins and replies. The second sets a lower limit for its
adverts. The third removes all limits for `eu`.

- **Direct messages over a known route still go any distance.** Finding a new
  contact further away than the limit no longer works with that scope.
- The region must be on this repeater's list (`region`). Floods of regions that
  are not on it are never relayed anyway.
- A limit counts for `eu` only, not for regions below it such as `lt`.
- Each repeater limits only what it relays itself, so set it on several.

`filter hops scope` shows the limits and how much they dropped.

### Flow limits

A budget for each sender and target together, so one busy pair can't use up the
airtime of everyone else. Your access-list contacts get four times the budget.

```text
filter flow on
filter flow direct on
filter flow req 3 60
```

The last line gives requests a budget of 3 at once, refilled by one every 60
seconds. The classes are `req`, `conv` (direct messages), `group` and `anon`
(logins).

### Login sweeps

Holds back a key that logs in to many different repeaters: here at most 10 in 60
minutes.

```text
filter flow sweep 10 60
```

### Unanswered requests

After 6 flooded requests without an answer, lets one through per 60 minutes.

```text
filter flow dead 6 60
filter flow dead flood
```

### Unanswered direct messages

After 10 flooded messages in 60 minutes to a contact that never answers, lets
one through per 30 minutes. One answer lifts it.

```text
filter flow dead txt 10 60 30
```

### Loop check

Drops floods that went round in a circle: the same repeater is in the path
twice.

```text
filter loop on
```

## Channels

### Block a channel

```text
filter channel add #name
filter channel remove #name
filter channel list
```

If nobody knows the channel's name, block it by its first byte. That byte is
shared by about 1 in 256 channels, so other private channels can be hit too.
Channels this repeater holds the key of are spared.

```text
filter channel add hash 62
```

### Channels without a key

A repeater can't read or recognise a private channel unless you give it the
key. This gives all unknown channels their own, smaller budget.

```text
filter watch add #name
filter flow unknown 6 600
```

Add the public `#` channels used around you to the watch list **first**, or they
count as unknown.

To spare a private channel of your own, add its key with
`filter watch add <name> <hex key>`. Anyone with
admin access to the repeater, or its flash, can then read that channel, so do
this only on your own repeater.

### Channel allowlist

Relays only the channels you name, and drops all others.

```text
filter channel only Public,#name
filter channel only off
```

### Channel regions

Relays a channel only when it carries one of these regions. `*` stands for
unscoped, `scoped` for any region.

```text
filter channel scope #name region1,region2
filter channel scope #name scoped
filter channel scope #name off
```

### Sender and text rules

Work on channels the repeater can read: Public and the watch list.

```text
filter sender add SpamBot
filter sender add WeatherBot 3600
filter text add casino
filter allow add MyBot
```

The first line mutes a sender, the second lets one message per hour through, the
third drops messages with a word in them, and the last makes an exception. Names
can be faked.

### Old and broken messages

Drops channel messages dated more than 60 minutes ago, and broken ones.

```text
filter age 60
filter malformed on
```

## Repeaters and devices

### Key rules

Blocks or slows one exact device, by the first 8 to 64 digits of its public key.
Works for adverts and logins; other packets don't carry the full key.

```text
filter key add 0bbd84b0
filter key add 0bbd84b0 3600
filter key list
```

The second form lets one packet per hour through. If several rules match, the
longest one counts.

### Path block

Drops floods that passed through a repeater. With `first 2`, only floods that
**entered the mesh** there, so traffic it relays for others still passes.

```text
filter path add a1b2
filter path first 2
filter path remove a1b2
```

### Airtime per neighbour

Shows which neighbour filled how much of the past hour.

```text
filter air
```

`filter air gate on` stops relaying channel messages, channel data and adverts
from a neighbour over the legal limit. A well-placed repeater can reach that
limit with other people's traffic, so watch the numbers for a few days first.

### Made-up hops

Some spam starts with a list of repeaters it never passed. Put those hops on the
list, and channel floods that start with three of them are dropped.

```text
filter forged add 011e,01c8,0490
filter forged list
```

### Adverts

Relays each node's advert at most once per 40 hours, and drops replayed ones and
those dated too far ahead (here 3 days).

```text
filter advert 40
filter advert time on
filter advert time 4320
```

### Discovery replies

Limits how often this repeater answers "who is there?": 4 times per 120 seconds.

```text
filter discover 4 120
```

## Power

### Power saving

The processor sleeps between packets. The radio keeps listening, so nothing is
missed.

```text
powersaving on
```

On ESP32 boards the USB console stops two minutes after start-up. Restart the
board and type `powersaving off` within two minutes to keep it.

### GPS once a day

```text
gps period 24h
```

### Low battery

Below the first voltage the repeater holds back: fewer hops for unscoped floods,
no adverts of others, half the flow budgets. Above the second it is back to
normal. Your admin access keeps working.

```text
filter lowbat 3600 3750
```

Those values are for one Li-ion cell. For two cells in series (LilyGo T-Beam
1W), use `filter lowbat 7200 7500`.

### Energy saved

Set your board's transmit current once for a fair estimate.

```text
filter power 120
filter stats power
```

## Solving problems

| Problem | Try |
| --- | --- |
| Someone's messages don't get through | `filter dryrun on`. If they pass now, look in `filter` and `filter stats pq` for the reason |
| A repeater is missing from the map | `filter stats advert`, then a shorter `filter advert` |
| My channel is not relayed | `filter channel list`, `filter channel scope`, `filter channel only` |
| A bot of mine is held back | Put it on the access list, or slow the bot down |
| Everything is dropped as too old | Check `clock` on the repeater and set it from the app |
| Back to the start | `filter profile apply` for the profile, `filter reset` for no filter |
