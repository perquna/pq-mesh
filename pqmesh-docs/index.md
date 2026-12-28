---
title: PQ-mesh
hide:
  - navigation
  - toc
---

<div class="pq-hero" markdown>
<div class="pq-hero__text" markdown>

# Repeater firmware that keeps the mesh free for people

PQ-mesh is MeshCore repeater firmware with traffic filters. It holds back bots,
endless polling, stray app data and spam, so chat, direct messages and your own
admin sessions get the airtime.

[Download firmware](https://github.com/perquna/pq-mesh/releases/latest){ .md-button .md-button--primary }
[Flash and run](flash.md){ .md-button }
[User manual](manual.md){ .md-button }

</div>
<div class="pq-hero__art" aria-hidden="true">
<svg viewBox="0 0 320 220" xmlns="http://www.w3.org/2000/svg">
<g class="pq-link"><path d="M160 110 262 48M160 110 286 122M160 110 236 190"/></g>
<g class="pq-noise"><path d="M24 40 138 101M14 92 136 107M20 146 137 116M52 196 142 123"/></g>
<g class="pq-node"><circle cx="262" cy="48" r="9"/><circle cx="286" cy="122" r="9"/><circle cx="236" cy="190" r="9"/></g>
<circle class="pq-ring" cx="160" cy="110" r="25"/><circle class="pq-core" cx="160" cy="110" r="11"/>
</svg>
</div>
</div>

## Start here

| Page | What is in it |
| --- | --- |
| **[Flash and run](flash.md)** | Install it, what is switched on for you, first checks |
| **[User manual](manual.md)** | Every function: what it does, when to use it, the commands |
| **[Filter reference](filter-reference.md)** | Every filter command, reply and limit in detail |
| **[All commands](commands.md)** | The complete repeater command line |
| **[What changed](changelog.md)** | Per version, with the commands to add after an upgrade |

## What it does

<div class="pq-cols" markdown>
<div markdown>

### Holds back floods

- [Hop limits](manual.md#hop-limits) per packet type, stricter for floods without a region
- [Hop limits per scope](manual.md#hop-limits-per-scope), for example 3 hops for one region
- [Flow limits](manual.md#flow-limits) per sender and target
- [Login sweeps](manual.md#login-sweeps) and [polling of dead nodes](manual.md#unanswered-requests)
- [Messages nobody answers](manual.md#unanswered-direct-messages)
- [Loops](manual.md#loop-check) and [made-up routes](manual.md#made-up-hops)

</div>
<div markdown>

### Controls channels

- [Block a channel](manual.md#block-a-channel) by name or by its first byte
- [Keep a channel in its region](manual.md#channel-regions)
- [Relay only chosen channels](manual.md#channel-allowlist)
- [Smaller budget for private channels](manual.md#channels-without-a-key)
- [Mute or slow one sender](manual.md#sender-and-text-rules)

</div>
<div markdown>

### Saves power

- [Processor sleeps between packets](manual.md#power-saving)
- [One GPS fix a day](manual.md#gps-once-a-day)
- [Does less on a low battery](manual.md#low-battery)
- [Shows the energy saved](manual.md#energy-saved)

</div>
</div>

A fresh install starts with a [recommended profile](flash.md#2-thats-it-the-recommended-profile-is-on),
so you can flash it and leave it. An upgrade keeps your settings.

## Supported boards

| Board | File in the release |
| --- | --- |
| RAK 3401 (1 W) | `RAK_3401_repeater` |
| RAK 4631 | `RAK_4631_repeater` |
| SenseCAP Solar | `SenseCap_Solar_repeater` |
| Seeed Xiao nRF52840 | `Xiao_nrf52_repeater` |
| Seeed Xiao ESP32-S3 | `Xiao_S3_repeater` |
| Seeed Xiao ESP32-S3 with Wio-SX1262 | `Xiao_S3_WIO_repeater` |
| Heltec V3 | `Heltec_v3_repeater` |
| Heltec V4 | `heltec_v4_repeater` |
| Heltec T096 | `Heltec_t096_repeater` |
| LilyGo T-Beam 1W (from pq3.3) | `LilyGo_TBeam_1W_repeater` |

## About

PQ-mesh is built on [Dutch-MeshCore](https://github.com/Dutch-MeshCore/MeshCore),
which is built on [MeshCore](https://github.com/meshcore-dev/MeshCore). It works
with every normal MeshCore node and app. It is an independent project, open source
under the [MIT licence](https://github.com/perquna/pq-mesh/blob/dmc-dev/license.txt).
Found a problem? [Open an issue](https://github.com/perquna/pq-mesh/issues).
