# PQ-mesh

**MeshCore repeater firmware that keeps the mesh free for people.** It holds back
bots, endless polling, stray app data and spam, so chat, direct messages and your
own admin sessions get the airtime. It works with every normal MeshCore node and
app.

### [⬇ Download](https://github.com/perquna/pq-mesh/releases/latest) · [Flash and run](../docs/pqmesh_owner_guide.md) · [User manual](../docs/pqmesh_manual.md) · [Website](https://perquna.github.io/pq-mesh/)

## Documentation

| Page | What is in it |
| --- | --- |
| **[Flash and run](../docs/pqmesh_owner_guide.md)** | Install it, what is switched on for you, first checks |
| **[User manual](../docs/pqmesh_manual.md)** | Every function: what it does, when to use it, the commands |
| **[Filter reference](../docs/packet_filter_reference.md)** | Every filter command, reply and limit in detail |
| **[All commands](../docs/cli_commands.md)** | The complete repeater command line |
| **[What changed](../PQMESH_CHANGELOG.md)** | Per version, with the commands to add after an upgrade |

## What it does

| Function | In short | Command |
| --- | --- | --- |
| [Recommended profile](../docs/pqmesh_manual.md#recommended-profile) | Good settings in one go; on by itself on a fresh install | `filter profile apply` |
| [Dry-run](../docs/pqmesh_manual.md#dry-run) | Count what would be dropped, drop nothing | `filter dryrun on` |
| [Hop limits](../docs/pqmesh_manual.md#hop-limits) | How far each packet type travels, stricter without a region | `filter hops`, `filter hops unscoped` |
| [Hop limits per scope](../docs/pqmesh_manual.md#hop-limits-per-scope) | Stops one region's floods from travelling too far | `filter hops scope` |
| [Flow limits](../docs/pqmesh_manual.md#flow-limits) | A budget per sender and target | `filter flow` |
| [Login sweeps](../docs/pqmesh_manual.md#login-sweeps) | Slows bots that log in to every repeater | `filter flow sweep` |
| [Unanswered requests](../docs/pqmesh_manual.md#unanswered-requests) and [messages](../docs/pqmesh_manual.md#unanswered-direct-messages) | Holds back polling and messages nobody answers | `filter flow dead`, `filter flow dead txt` |
| [Loop check](../docs/pqmesh_manual.md#loop-check) | Stops messages going round in circles | `filter loop` |
| [Channel block](../docs/pqmesh_manual.md#block-a-channel) | By name, or by its first byte | `filter channel add` |
| [Channel regions](../docs/pqmesh_manual.md#channel-regions) and [allowlist](../docs/pqmesh_manual.md#channel-allowlist) | Where a channel may go, or which ones at all | `filter channel scope`, `filter channel only` |
| [Channels without a key](../docs/pqmesh_manual.md#channels-without-a-key) | Smaller budget for private channels | `filter flow unknown` |
| [Sender and text rules](../docs/pqmesh_manual.md#sender-and-text-rules) | Mute or slow one sender | `filter sender`, `filter text` |
| [Key rules](../docs/pqmesh_manual.md#key-rules) | Block or slow one exact device | `filter key` |
| [Path block](../docs/pqmesh_manual.md#path-block) | Block what comes through a repeater | `filter path` |
| [Airtime per neighbour](../docs/pqmesh_manual.md#airtime-per-neighbour) | Who fills the airtime | `filter air` |
| [Made-up hops](../docs/pqmesh_manual.md#made-up-hops) | Stops spam with a faked route | `filter forged` |
| [Adverts](../docs/pqmesh_manual.md#adverts) | One per node per 40 hours, no replays | `filter advert` |
| [Power](../docs/pqmesh_manual.md#power) | Sleep between packets, GPS once a day, low-battery mode | `powersaving`, `gps period`, `filter lowbat` |

## Install

1. Download the file for your board from the
   [latest release](https://github.com/perquna/pq-mesh/releases/latest).
2. Flash it the way you normally update your repeater.
3. A fresh install starts with the recommended profile. An upgrade keeps your
   settings; the release notes list the commands for what is new.

**Boards:** RAK 3401 and 4631, SenseCAP Solar, Seeed Xiao nRF52840 and ESP32-S3
(also with Wio-SX1262), Heltec V3, V4 and T096, and LilyGo T-Beam 1W (from
pq3.3).

## For developers

- The code is on branch [`dmc-dev`](https://github.com/perquna/pq-mesh/tree/dmc-dev).
  The PQ-mesh parts are in `examples/simple_repeater/FilterPq.cpp` and
  `PqPolicy.h`; read [AGENTS.md](../AGENTS.md) first.
- Every push to a `pqmesh/*` branch builds all boards and runs the unit tests.
- MeshCore's own introduction is in [README.md](../README.md).

## Credits

Built on [Dutch-MeshCore](https://github.com/Dutch-MeshCore/MeshCore), which is
built on [MeshCore](https://github.com/meshcore-dev/MeshCore). PQ-mesh is an
independent project. [MIT licence](../license.txt).
