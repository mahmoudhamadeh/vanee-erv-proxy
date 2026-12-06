# Architecture

The ERV and the wall screen never talk to each other while the proxy is engaged. Each talks only to the
ESP32-S3, which keeps a synchronized register cache between them. When the proxy is disengaged, relays
put the original wire back.

## Components

```mermaid
flowchart TB
  subgraph HA[Home Assistant]
    ENT[ESPHome entities<br/>select / number / sensor / switch]
    PKG[erv_google_home.yaml<br/>fan.erv + script.erv_fan_command]
    MH[Matter Hub add-on] --> GH[Google Home]
    PKG --> ENT
    MH --> PKG
  end
  subgraph ESP[ESP32-S3 firmware]
    YAML[Device YAML<br/>entities, scripts, intervals]
    PROXY[BroanErvProxy<br/>bus engines + cache]
    WD[ErvCommWatchdog]
    NEST[NestVentController]
    YAML --> PROXY
    YAML --> WD
    YAML --> NEST
  end
  ENT <-->|native API| YAML
  PROXY <-->|Bus A UART| ERV[ERV 0x10]
  PROXY <-->|Bus B UART| SCR[VTTOUCHW 0x12]
  YAML -->|GPIO7| RELAY[D-229 relays]
  NESTIN[Nest AQ+ via Omron G7L] -->|GPIO38| YAML
```

| Layer | File | Responsibility |
| --- | --- | --- |
| C++ engine | `components/broan_erv_proxy/` (`broan_erv_proxy.h/.cpp` and helpers, see [Firmware](FIRMWARE.md)) | Both RS-485 state machines, register cache, write queue, sensors, pure-logic controllers |
| Python schema | `components/broan_erv_proxy/__init__.py` | Binds the two UARTs and seven native sensors |
| Device YAML | `esphome/vanee-erv-proxy.yaml` | Template entities, relay scripts, watchdog tick, Nest tick, OTA and boot handling |
| HA package | `home-assistant/packages/erv_google_home.yaml` | One `fan.erv` entity for voice assistants |

## The two buses

Both buses run 38,400 baud 8N1, half-duplex. The ERV is the bus master: it offers a token to its
controller roughly every 88 ms, and the token holder may send one request per turn.

| | Bus A | Bus B |
| --- | --- | --- |
| Faces | Real ERV | Real VTTOUCHW |
| ESP plays | The screen (`0x12`) | The ERV (`0x10`, bus master) |
| Hardware | ATOM Tail485 (GPIO1 RX, GPIO2 TX) | M5Stack Unit RS485 (GPIO6 RX, GPIO5 TX) |
| ESP job | Poll registers, send writes, keep the 10 s heartbeat | Offer tokens, answer reads from cache, accept writes |

Bus A states: `LISTEN_FOR_ERV → HAVE_TOKEN_SEND_HB / SEND_WRITE / SEND_READ → WAIT_*_ACK → HAVE_TOKEN_YIELD`.

Bus B states: `WAIT_BUS_A_INIT → OFFER_TOKEN → WAIT_TOKEN_ACCEPT → CONTROLLER_HAS_TOKEN`, plus
`HOLD_FOR_CACHE_MISS` and `DISCOVERY_PING / WAIT_PING_REPLY`.

```mermaid
stateDiagram-v2
  [*] --> WAIT_BUS_A_INIT
  WAIT_BUS_A_INIT --> OFFER_TOKEN: sweep done and one-off reads done<br/>(or 1.5 s after sweep)
  OFFER_TOKEN --> WAIT_TOKEN_ACCEPT: send 0x04
  WAIT_TOKEN_ACCEPT --> CONTROLLER_HAS_TOKEN: 0x05, or 0x20/0x40 seen
  WAIT_TOKEN_ACCEPT --> OFFER_TOKEN: 250 ms, fewer than 3 misses
  WAIT_TOKEN_ACCEPT --> DISCOVERY_PING: 3 missed offers
  DISCOVERY_PING --> WAIT_PING_REPLY
  WAIT_PING_REPLY --> OFFER_TOKEN: reply, or both 0x12 and 0x11 tried
  CONTROLLER_HAS_TOKEN --> HOLD_FOR_CACHE_MISS: read of unknown register
  HOLD_FOR_CACHE_MISS --> CONTROLLER_HAS_TOKEN: Bus A fetched it, or 250 ms
  CONTROLLER_HAS_TOKEN --> OFFER_TOKEN: screen returns token (0x04),<br/>or silent 1,200 ms
```

## Data flow

**Screen reads a register.** Bus B answers from the cache immediately. If the register was never seen,
Bus B creates a placeholder, asks Bus A to fetch it urgently, and holds the reply for up to 250 ms
(the screen times out around 450 ms).

**Screen writes a register.** Bus B ACKs the screen, and the writes from that frame become one
`WriteGroup` on the Bus A queue. The cache shows the new value at once (WriteGuard) and Bus A re-reads
the register after the ERV ACKs.

**Home Assistant writes.** Entity actions call `write_*_from_ha()` methods. Each builds the exact
multi-register sequence the screen itself would send, as one `WriteGroup`.

**Telemetry to HA.** Native sensors publish every 10 s, and only values the ERV itself has reported since
the last link-up (`from_erv`). Built-in starting values never reach HA.

## Link lifecycle

Every relay change goes through two scripts in the YAML.

| Script | Steps |
| --- | --- |
| `link_down` | `quiesce_for_disconnect(150)`: stop transmitting, wait up to 150 ms for a 12 ms silent gap on both buses. Then GPIO7 LOW, then `set_link_active(false)` |
| `link_up` | GPIO7 HIGH, then `set_link_active(true)`: clear all queues, mark every cache entry "not from ERV", hold Bus B in `WAIT_BUS_A_INIT` until Bus A completes a fresh sweep |

Callers of `link_down`: `on_shutdown`, OTA `on_begin`, the Proxy Bypass switch, the watchdog `DROP`.
Callers of `link_up`: `on_boot` (after 5 s), Proxy Bypass off, failed OTA, watchdog `RETRY`.

```mermaid
sequenceDiagram
  participant B as Boot / switch / watchdog
  participant Y as YAML scripts
  participant P as BroanErvProxy
  participant R as Relays (GPIO7)
  B->>Y: link_down
  Y->>P: quiesce_for_disconnect(150)
  P-->>Y: buses quiet (12-22 ms typical)
  Y->>R: OFF (NC: screen wired to ERV)
  Y->>P: set_link_active(false)
  B->>Y: link_up
  Y->>R: ON (NO: proxy in path)
  Y->>P: set_link_active(true)
  P->>P: Bus A full sweep + one-off reads
  P->>P: Bus B serves screen (~0.3 s after relay close)
```

## Cache lifecycle

| Moment | What happens |
| --- | --- |
| Boot | `seed_defaults_()` loads 61 known registers (`seeded=true`, `from_erv=false`) so Bus B never stalls and frame lengths are exact |
| First sweep | Bus A overwrites every polled register with live values. Bus B stays in `WAIT_BUS_A_INIT` |
| End of sweep | Every non-polled seeded register is read once (except `0x1600`, `0x0450`, `0x0550`). Mismatches with seeds go to the boot report |
| HA publish | Gated on `from_erv` (`has_erv_value()`, `mode_known()`) or, for wall-written registers, `write_count_wall > 0` |
| After a bypass | All `from_erv` flags clear. Every non-polled register is re-read before the screen is served |

## Timing budget

| Parameter | Value |
| --- | --- |
| ERV token cadence | ~88 ms |
| ERV write apply latency after ACK | 100-450 ms |
| Inter-frame TX pacing | 3 ms (2 ms for Bus B pings and token offers) |
| Bus B listen-before-talk | 3 ms quiet, forced send after 100 ms |
| Bus A response wait | 150 ms |
| Bus B token-accept timeout | 250 ms (measured 21-81 ms) |
| Bus B token-hold timeout | 1,200 ms (screen measured holding 800+ ms) |
| Cache-miss hold | 250 ms |
| Incomplete RX frame discard | 60 ms idle |
| TX echo window | 50 ms, last 4 frames per bus |
| ERV silence fault | 5 s (loop stalls over 1 s reset the timer) |
| Heartbeat | write `0x00` to `0x0050` every 10 s |
