# Broan / VanEE RS-485 protocol

Everything here was captured on a VanEE V150H75NS with a VTTOUCHW, using the Python sniffer and emulator
tools from the decoding phase and the proxy's own logs. Values for other models may differ.

## Physical layer

- RS-485, half-duplex, 38,400 baud, 8 data bits, no parity, 1 stop bit.
- Multi-byte integers and IEEE 754 floats are little-endian.
- The ERV (`0x10`) is the bus master. The wall screen is `0x12`; `0x11` is the alternate controller
  address (the proxy's discovery tries both).

## Frame format

| Byte | Field | Value |
| --- | --- | --- |
| 0 | SOH | `0x01` |
| 1 | Target address | e.g. `0x10` ERV, `0x12` screen |
| 2 | Sender address | |
| 3 | Protocol | `0x01` |
| 4 | Payload length | 1-250 |
| 5 … | Payload | message type + data |
| n-2 | Checksum | `(1 - sum(bytes 0 .. n-3)) & 0xFF` |
| n-1 | EOT | `0x04` |

Example token offer from ERV to screen: `01 12 10 01 01 04 <chk> 04`.

## Message types

| Type | Meaning | Payload after the type byte |
| --- | --- | --- |
| `0x02` / `0x03` | Ping / ping reply | ASCII `Ping`. Used to discover the screen's address |
| `0x04` | Token offer (master) or token return (slave) | empty |
| `0x05` | Token accepted | empty |
| `0x20` / `0x21` | Read request / read reply | Request: list of 2-byte keys. Reply: repeated `[key hi, key lo, len, value…]` |
| `0x40` / `0x41` | Write request / write ACK | Request: repeated `[key hi, key lo, len, value…]`, at most 4 per frame and 200 bytes. ACK: list of 2-byte keys |

Read replies list keys sorted by the **low byte, descending**; the proxy reproduces that order on Bus B.

## One token turn

```mermaid
sequenceDiagram
  participant E as ERV 0x10
  participant S as Screen 0x12
  E->>S: 0x04 token offer (every ~88 ms)
  S->>E: 0x05 token accepted
  S->>E: 0x20 read  or  0x40 write
  E->>S: 0x21 reply or  0x41 ACK
  S->>E: 0x04 token returned
```

- One request per turn, plus a heartbeat: a zero-length write to `0x0050` every 10 s
  (`40 00 50 00`). Without it the ERV eventually drops the controller.
- The ERV ACKs a write at once but applies it 100-450 ms later.

## Register map

| Key | Type | Dir | Meaning |
| --- | --- | --- | --- |
| `0x0020` | u8 | R/W | Active operating mode (see mode table) |
| `0x0120` | u8 | R | Reads `00` in every mode on the reference unit (Standby, Intermittent, LOW, MED, HIGH, Turbo, SMART, Away). Not a mode mirror; meaning unknown. Another unit's captures show `09` in Standby |
| `0x0220` | u8 | R | Base / return mode: equals `0x0020` for user modes, and keeps the mode to return to while `0x0020` shows Turbo, Dehumidifying, Humidistat Hold or Starting Up (confirmed for Turbo) |
| `0x0620` | u8 | R | `09` while in SMART / Auto, `00` otherwise on the reference unit. Meaning not confirmed |
| `0x0720` | u8 | R | Live fan state: `00` stopped, `01` LOW, `04` MED, `02` HIGH, `03` TURBO |
| `0x0820` | u8 | R/W | Written `00` with mode changes. The screen also wrote `01` with a mode change and then repeated `01` about every 0.4 s for ~20 s, until the next mode change with `00`. Meaning not confirmed |
| `0x0022` | u32 | R/W | Turbo / override duration, seconds (3,600-14,400) |
| `0x0222` | u32 | R/W | Intermittent run time, seconds per hour (600-3,300; e.g. 1,800 = 30 min/h) |
| `0x0322` | u8 | W | Intermittent config flag, written `00` with `0x0E22` / `0x0222` |
| `0x0E22` | u8 | R/W | Intermittent fan speed, non-linear: `00` LOW, `02` MED, `01` HIGH |
| `0x0A22`, `0x0C22` | f32 | R/W | Humidity setpoint, %RH (20-60). Always written together with the same value |
| `0x0F22` | u8 | R/W | `01` = Dehumidify enabled |
| `0x1022` | u8 | R/W | `01` = Humidistat enabled (both `00` = humidity control off) |
| `0x01E0` | f32 | R | Intake (outdoor air) temperature, °C, raw at the duct collar |
| `0x0510` | f32 | R | Supply airflow, CFM |
| `0x0610` | f32 | R | Exhaust airflow, CFM |
| `0x0450` | f32 | written by screen | Room humidity, % |
| `0x0550` | f32 | written by screen | Room temperature, °C (reads high from screen self-heating) |
| `0x0830` | u32 | R/W | Filter time remaining, seconds |
| `0x0930` | u32 | R/W | Filter interval, seconds (default 7,776,000 = 90 days) |
| `0x0130` | u8 | W | Filter reset trigger, write `01` |
| `0x0AF0` | 120 B | R | Fault log, 10 entries of 12 bytes (see [Fault log](#fault-log)) |
| `0x1600` | 0 B | W | Fault log clear trigger (empty write; never polled) |
| `0x0BF0` | 30 B string | R | Unit profile identifier, e.g. `STD`, read by the screen at boot |
| `0x0050` | 0 B | W | Heartbeat |
| `0x1400` | u32 | R | ERV time since power-on, seconds |
| `0x0950`-`0x1750` | various | R | Installer-menu values (seeded, read once) |

## Mode bytes (`0x0020`)

| Byte | Mode | Type | Behaviour |
| --- | --- | --- | --- |
| `0x01` | Standby (OFF) | Selectable | Fans stopped |
| `0x08` | Intermittent (Timer) | Selectable | Runs `0x0222` s per hour at speed `0x0E22`, then idles |
| `0x09` | Continuous LOW | Selectable | |
| `0x0B` | Continuous MED | Selectable | |
| `0x0A` | Continuous HIGH | Selectable | ~85 CFM on the reference unit |
| `0x0C` | Turbo / Override | Selectable | High-speed boost for `0x0022` s, then returns to `0x0220` |
| `0x0F` | Away | Selectable | Low-occupancy schedule |
| `0x11` | SMART / Auto | Selectable | ERV-managed speed |
| `0x0D` | Dehumidifying | ERV automatic | Dehumidify on and RH above setpoint: fans forced HIGH |
| `0x0E` | Humidistat Hold | ERV automatic | Humidistat on and RH above setpoint: fans stopped |
| `0x14` | Starting Up | ERV automatic | ~30 s after ERV power-on |

Note the byte order: MED is `0x0B` and HIGH is `0x0A`. The intermittent speed `0x0E22` follows the same
order offset by `0x09`.

## Native write sequences

Each row is sent as one atomic group, in this order.

| Action | Writes |
| --- | --- |
| Most modes | `0x0020 = mode`, `0x0820 = 00` |
| Intermittent mode | `0x0222 = on_time`, `0x0322 = 00`, `0x0020 = 08`, `0x0820 = 00` |
| Intermittent speed | `0x0322 = 00`, `0x0E22 = speed`, then the Intermittent mode writes |
| Intermittent minutes | `0x0222 = seconds`, `0x0820 = 00`, `0x0322 = 00`, plus `0x0020 = 08` if in Intermittent |
| Turbo | `0x0020 = 0C`, `0x0022 = duration` |
| Turbo duration | `0x0022 = seconds`, plus `0x0020 = 0C` if in Turbo |
| Humidity control | `0x0A22 = sp`, `0x0C22 = sp`, `0x0F22 = dehum`, `0x1022 = humidistat` |
| Humidity setpoint | `0x0A22 = sp`, `0x0C22 = sp` |
| Filter reset | `0x0930 = interval`, `0x0130 = 01`, `0x0830 = interval` |

## Fault log

`0x0AF0` holds 10 entries of 12 bytes (order of entries not yet known):

| Bytes | Type | Meaning |
| --- | --- | --- |
| 0-3 | int32 | Fault code; `-1` (`FF FF FF FF`) = empty slot |
| 4-7 | u32 | Start, in ms of ERV uptime (inferred) |
| 8-11 | u32 | End, in ms of ERV uptime (inferred) |

The time fields are inferred from one entry on the reference unit: code `1`, lasting 29.9 s, whose start
and end matched the ERV uptime (`0x1400`) and Home Assistant history to the second. In that window the
ERV had just been put in Standby and was asked for Continuous HIGH within about 5 s; it held Standby and
ignored the request for 30 s, then accepted it. A deliberate repeat (Standby, then Continuous HIGH 4-6 s
later, twice) did not reproduce it: the ERV started at once and logged nothing. So code `1` is not a simple
restart lockout after Standby; its meaning is still unknown.

## Unknowns

- The meaning of fault code `1` (see [Fault log](#fault-log)) and of other codes.
- No native defrost flag has been identified yet; defrost is inferred from airflow (see
  [Firmware](FIRMWARE.md#defrost-detection)). The `[Watch]` logger is there to find it.
- `0x0620` and several installer registers are logged but not decoded.
- Exhaust airflow sometimes reads about 155 CFM for one sample while supply reads about 30 CFM. This is
  fan start-up: it happens in the first 10 s after the ERV leaves Standby, and both fans settle at the
  set speed within about a minute. Only some starts show it, because airflow is sampled every 10 s.
