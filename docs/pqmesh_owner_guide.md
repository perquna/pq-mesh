# PQ-mesh repeater: flash and run

PQ-mesh is repeater firmware based on Dutch-MeshCore (DMC), itself based on
MeshCore. It adds filters that keep floods, automated polling and third-party
data traffic from eating the mesh's airtime. Normal chat, direct messages and
your own repeater admin work as before.

## 1. Flash

Download the file for your board from the release (for example
`RAK_3401_repeater-…` or `RAK_4631_repeater-…`) and flash it the way you
normally update your repeater. `RELEASE_NOTES.md` next to the firmware says
what changed.

Check the version:

```text
ver
> v1.19.0-pq3.4-dutchmeshcore.nl-…
```

## 2. That's it: the recommended profile is on

On a **fresh install** (a repeater with no filter settings saved yet), the
recommended profile switches on by itself:

| What | Setting | Effect |
| --- | --- | --- |
| Filter | on | The filter is active (not dry-run) |
| Group data (GRP_DATA) | not relayed past the first hop | Third-party apps can't use the mesh as their data network |
| Unscoped requests and logins | at most 2 hops | Requests without a region stay local |
| Scoped requests, logins and their replies | up to 12 hops | Requests with a region reach further |
| Per-flow limits | on, also for routed traffic | One sender can't flood one target |
| Unscoped adverts | at most 3 hops | Adverts without a region stay in the area |
| Unscoped channel messages | at most 8 hops | Channel chat without a region stays in the wider area |
| Loop check | on | Messages going round in circles are stopped |
| Login sweeps | at most 10 different nodes per hour per key | Bots that log in to every repeater are slowed down |
| Unanswered requests | after 6 floods, 1 per hour | Bots polling a node that never replies are held back |
| Unanswered direct messages | after 10 floods in an hour, 1 per 30 min | Messages to a contact that is gone stop flooding the mesh |
| Discovery replies | at most 4 per 2 minutes | Discovery scripts get no storm of answers |
| Advert window | 40 h per node | Bootlooping or chatty nodes can't flood adverts |
| Advert time check | on | Replayed adverts, and adverts dated over 3 days ahead, are dropped |
| Malformed group text, old messages | dropped (older than 60 min) | Broken and replayed messages stop here |
| Multipart check | on | Wrapped packets follow the same hop limits |
| Power saving | on | The processor sleeps between packets; nothing is missed, the radio keeps listening |
| GPS | one fix a day, if the GPS is on | Saves the most on boards with a GPS, such as the SenseCAP Solar |

Everything else is as DMC ships it. Show the profile on the device:

```text
filter profile
```

A repeater that **already had filter settings** (an upgrade) keeps them; the
profile is not forced on it. To use it there too:

```text
filter profile apply
```

This replaces every filter setting, including your lists of blocked channels
and watched channels. On pq3, pq3.1 and pq3.2 it can hang an nRF52 board (RAK,
Xiao nRF52, SenseCAP, T096): upgrade to pq3.3 first.

Power saving and the GPS setting are only switched on by themselves on a node
that had **no settings at all**. Coming from another MeshCore firmware, run
`filter profile apply` once to get them too.

**ESP32 boards (Heltec V3/V4, Xiao S3):** with power saving on, the USB
console stops two minutes after start-up. Restart the board and you have two
minutes to type; `powersaving off` keeps the console on. Managing the repeater
over the radio always works.

**Boards with a GPS:** once it has its first fix, save the position with
`gps setloc`.

**Small battery or little sun?** Let the repeater hold back on a low battery:
`filter lowbat 3600 3750` (for one Li-ion cell; `filter lowbat 7200 7500` for
the two cells of a T-Beam 1W).

**LilyGo T-Beam 1W:** its amplifier adds about 10 dB to the value of `set tx`.
With the default of 22 it sends around 32 dBm, more than most of Europe allows.
Set a value that fits your rules and antenna first, and never transmit without
an antenna.

## 3. Recommended: put yourself on the access list

Add your own companion to the repeater's access list as Admin (MeshCore web
configurator: Access control). Your admin sessions relayed through PQ-mesh
repeaters then get extra room in the per-flow limits. Logging in to the
repeater itself is never filtered, so you can't lock yourself out.

## 4. If something seems off

| Check | Command |
| --- | --- |
| Totals per reason | `filter` |
| Drops per packet type | `filter count` |
| Per-flow drops and the worst flows | `filter stats flow` |
| PQ-mesh drops | `filter stats pq` |
| Energy the filter saved | `filter stats power` |

To see what the filter would drop without dropping anything:

```text
filter dryrun on
```

`filter dryrun off` ends the dry-run. To go back to plain DMC behaviour
(every filter off):

```text
filter reset
```

`filter profile apply` turns the recommended profile back on.

## More

* What each function does and when to use it: `docs/pqmesh_manual.md`.
* Every filter command: `docs/packet_filter_reference.md`.
* Command reference: `docs/cli_commands.md`.
* What changed per version: `PQMESH_CHANGELOG.md`.
