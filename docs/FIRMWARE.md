# Firmware internals

The component lives in `components/broan_erv_proxy/`:

| File | Contents | Used from |
| --- | --- | --- |
| `broan_erv_proxy.h` / `.cpp` | `BroanErvProxy`, the ESPHome `Component` with `loop()`: bus engines, cache, write queue, sensors, controls | Declared by `broan_erv_proxy:` in YAML |
| `erv_comm_watchdog.h` | `ErvCommWatchdog`, pure logic, no I/O | YAML `globals` + 1 s `interval` |
| `nest_vent_controller.h` | `NestVentController`, pure logic, no I/O | YAML `globals` + 10 s `interval` + `nest_apply` script |
| `erv_entities.h` | `ErvFan`, `ErvSelect`, `ErvNumber`: native fan, select and number controls | Keys under `broan_erv_proxy:` in YAML |
| `rx_fifo.h` | `RxFifo`, the fixed-capacity receive buffer of each bus | `BroanErvProxy` |
| `__init__.py` | Config schema and code generation | ESPHome |

The two pure-logic classes take `millis()` and plain values as inputs, so they compile and run on a PC
for unit tests (see [`tests/cpp/`](../tests/cpp) and [Validation](VALIDATION.md#running-the-tests)).

## Main loop

`loop()` runs at high frequency (`HighFrequencyLoopRequester`):

1. If the loop itself stalled for more than 1,000 ms (Wi-Fi reconnect, flash write), reset the ERV
   silence timer, so a stall is not mistaken for a dead ERV.
2. Link down: drain and discard both UARTs, print a status line every 15 s, return.
3. Bus A: drain RX, drop partial frames idle for 60 ms, parse, check the 5 s fault rule, expire stale
   writes, send pending TX, run the state machine.
4. Bus B: same, with listen-before-talk (3 ms quiet, forced after 100 ms).
5. Publish native sensors every 10 s; print the status line every 15 s; continue any register dump.

## Frame hygiene

- Frames are validated on SOH, protocol byte, address range (≤ `0x1F`), length, checksum and EOT. A
  failed check drops one byte and resynchronizes.
- The last 4 transmitted frames per bus are remembered for 50 ms; identical received frames are
  discarded as half-duplex echoes.
- `MAX_PAYLOAD = 250`; longer payloads are refused before they can wrap the length byte.
- Bytes caught in the first 200 ms after a relay close are expected fragments and are logged at debug only.

## Bus A read priority

On each turn with nothing to write, Bus A builds one read request from the first non-empty source:

1. **Urgent cache-miss keys** (max 16): registers the screen asked for that were not cached.
2. **Refresh keys** (max 16): re-reads after an ACKed write, and one-off reads after boot or bypass.
3. **Dynamic screen keys** (max 18): non-core registers the screen requested (info and installer pages),
   polled on odd cycles for 60 s after the screen's last request.
4. **Core round-robin batches:**

| Batch | Keys |
| --- | --- |
| 1, control (18) | `0020 0022 0120 0122 0220 0620 0720 0820 01E0 0222 0322 0A22 0C22 0E22 0F22 1022 0830 0930` |
| 2, status and installer (17) | `0030 0230 0330 0430 0421 0521 0621 0C21 0D21 0850 0950 1250 1350 1450 1950 2050 2150` |
| 3, diagnostics and airflow (7) | `1200 1400 1A00 0AF0 0510 0610 0100` |

The heartbeat takes priority over everything every 10 s; queued writes take priority over reads.

## Write path

### WriteGroup and GroupScope

A `GroupScope` opened at the start of every HA method (and around every screen write frame) collects all
`enqueue_bus_a_write_()` calls into one `WriteGroup`:

- Sent in order, at most 4 writes and 200 bytes per frame.
- A group leaves the queue only when the ERV ACKs every write in it.
- Missing ACK: resent on the next turn, 3 attempts in total, then dropped.
- A group that could not be sent for 5 s is dropped as stale.
- `commit_group_()` coalesces a new group only with the last queued group, only if that one is unsent and
  has the same keys in the same order (a dragged slider). Commands are never reordered.
- Dropping a group puts its keys on the refresh list so the cache returns to the ERV's real values.

### WriteGuard (anti-flicker)

Writes update the cache immediately so HA and the screen show the new value at once. A guard then
ignores older ERV values for that key:

- 3 s deadline while queued; 1.5 s after the ERV's ACK.
- The guard clears as soon as the ERV reports the written value.
- After the deadline the ERV's value wins, with a warning ("ERV kept …").
- No guard for self-changing keys: `0x0830` (countdown), `0x0130` (reset trigger), `0x1600` (clear trigger).
- Only the written register is predicted. On a `0x0020` write, `0x0220`, `0x0720` and `0x0120` are not
  predicted; they are re-read after the ACK.

## Seeds and the boot report

`seed_defaults_()` pre-loads 61 registers captured from the reference unit (VanEE V150H75NS), including the 120-byte empty fault
log and `0x0BF0 = "STD"`. Seeds exist only so Bus B can answer immediately with correct lengths; they
are never published to HA. The boot report records, relative to boot: first ERV token, first full
sweep, extra registers read once, seed mismatches (up to 24), first screen frame, first token accepted,
offers and pings, and the end of start-up mode `0x14`. It is reprinted every 15 s for 3 minutes.

## Change watcher

`[Watch]` logs any polled register outside the known set that changes after the first sweep, at most
once per register per 60 s, with intake temperature and airflow for context. High-churn telemetry
(`0510 0610 01E0 0450 0550 0830 1400`) and state registers already logged as `[ERV state]`
(`0020 0120 0620 0720 0E22 0322 0F22 1022`) are excluded. Its purpose is to find unmapped flags such as
defrost.

## Communication watchdog

`ErvCommWatchdog::tick()` runs every second with: wanted (boot done, bypass off, no OTA), link active,
fault, ok.

| Condition | Action |
| --- | --- |
| Linked and ERV fault (5 s silent, or no full sweep 5 s after link-up) | `DROP`: YAML runs `link_down` |
| Lost and retry delay elapsed (1 min, 5 min, then 15 min) | `RETRY`: YAML runs `link_up` |
| Lost, linked again and ERV answering | `RECOVERED`: YAML runs `nest_apply(edge=true)` |
| Not wanted | Reset |

## Nest ventilation controller

`NestVentController` runs only when **Nest Ventilation Behavior = "Nest in charge"**.

**Speed bands** from the outdoor (intake) temperature, with ±1 °C hysteresis:

| Band | Enter | Leave |
| --- | --- | --- |
| HIGH (`0x0A`) | ≥ 5 °C at first decision | below 4 °C → MED |
| MED (`0x0B`) | between bands | at or above 6 °C → HIGH; below -11 °C → LOW |
| LOW (`0x09`) | below -10 °C at first decision | at or above -9 °C → MED |

**Summer band** on hot or humid days, with the same ±1 °C hysteresis. The lower of the winter and summer
speeds applies.

| At most | Outdoor temperature | or outdoor dew point |
| --- | --- | --- |
| MED | from 28 °C | from 18 °C |
| LOW | from 32 °C | from 21 °C |

- Dew point is used rather than relative humidity because it measures how much moisture the air brings in;
  the same 80 % is dry air at 10 °C and muggy air at 26 °C.
- Both values come from a Home Assistant weather entity (`weather_entity` at the top of the device YAML,
  attributes `temperature` and `dew_point`). The ERV itself has no outdoor humidity reading.
- After 2 hours without Home Assistant, or without a weather entity, only temperature is used, estimated
  from the intake reading. That estimate extrapolates winter data and has not been checked in summer.

**Rules:**

- Call ON: Continuous at the band speed. Call OFF: Standby (`0x01`).
- The intake reading counts as outdoor temperature only after both fans have moved more than 20 CFM for
  2 minutes (idle, it reads warm air in the cabinet). Until then: keep a Continuous speed already
  running, otherwise use MED. The first settled reading jumps straight to the right band, skipping the
  anti-flap timer once.
- During a call the speed is re-checked every 10 s and changed at most once per 5 minutes.
- A change counts as done once the ERV is seen in the target mode at least 8 s after the write.
  Otherwise it is re-sent every 10 s, up to 6 tries.
- A mode different from the last confirmed change was set by hand (screen or HA) and is respected until
  the next Nest call edge.
- Defrost: no changes while defrosting (maximum hold 15 min); the pending change runs when it ends.
- Turbo is never interrupted. If Turbo starts or the mode becomes unknown while a change is unconfirmed,
  the change is re-armed and runs after Turbo.
- While the proxy is off the bus, a call edge is remembered (`missed_edge`) and applied on reconnect.
- Outdoor sampling passes `NAN` while off the bus, so the 2-minute timer restarts cleanly.

## Defrost detection

`ERV Defrost` (YAML template binary sensor) latches ON when the link is active, supply < 10 CFM,
exhaust > 20 CFM and the intake reading is ≤ -3 °C at the start. It stays on while the airflow pattern
lasts, with 60 s ON and 30 s OFF filters. The V150H runs exhaust-only defrost at about -5 °C and below,
for 9-10 minutes.

## Sensor publishing

| Sensor | Source | Gate |
| --- | --- | --- |
| Room Temperature / Humidity | `0x0550` / `0x0450` written by the screen | screen has written at least once |
| ERV Intake Temperature | `0x01E0` | `from_erv` |
| Supply / Exhaust Airflow | `0x0510` / `0x0610` | `from_erv` |
| ERV Filter Remaining (days) | `0x0830` / 86,400 | `from_erv` |
| ERV Filter Life (%) | `0x0830` / `0x0930` | both `from_erv`, interval > 0 |

When the link goes down, every sensor that shows a value is published as NAN (unknown in HA); values
come back as the ERV and the screen report again.

Calibration offsets are applied in YAML: -2.1 °C on room temperature (screen self-heating) and -3.1 °C on
intake temperature (duct collar heat gain).

## Native controls

The operating mode, humidity control, fan speed, intermittent minutes, humidity setpoint and Turbo
duration are native ESPHome select and number entities (`ErvSelect`, `ErvNumber`), configured as keys under
`broan_erv_proxy:` (`mode_select`, `humidity_control`, `fan_speed`, `intermittent_minutes`,
`humidity_setpoint`, `turbo_hours`).

- The component publishes a control's value only once the ERV has reported it, and only when it changes
  (checked every 250 ms). There is no template polling.
- A change from HA goes to the same `write_*_from_ha()` sequences as before. Mode and fan-speed changes
  wait 400 ms, so a dragged slider or several quick choices send only the last value.
- A fan-speed change in SMART, Away, Turbo or Standby is refused: the number shows unknown, then the real
  speed 300 ms later, so the HA slider snaps back.
- The entity names are the same as the earlier template entities, so Home Assistant keeps the same
  entity IDs.

## Native fan

`ErvFan` (key `fan`) turns Home Assistant fan requests into ERV modes and shows the ERV's mode as a fan. The
rules are in [The fan](HOME_ASSISTANT.md#the-fan). One request at a time waits 400 ms; a newer one replaces
it, except that a plain "on" never hides a waiting speed or preset. Requests use the same
`write_mode_from_ha()` and `write_fan_speed_from_ha()` sequences as the other controls. The last normal mode
is stored in flash only when it changes. The fan never restores a state at boot, so a restart sends nothing
to the ERV.

## Receive buffers

Each bus parses frames out of an `RxFifo`: storage for 1,024 bytes allocated once, a read index that
moves forward as bytes are consumed, and compaction only when the free room runs out. Dropping a byte
while hunting for a frame start no longer moves the rest of the buffer.

## Python schema

`__init__.py` declares `DEPENDENCIES = ["uart"]`, `AUTO_LOAD = ["sensor", "select", "number"]`, the six optional controls, required `uart_erv` and
`uart_wall`, and seven optional sensors with device and state classes set (temperature, humidity,
volume flow rate in ft³/min, duration in days, filter life %).

## Public API used by the YAML

| Method | Purpose |
| --- | --- |
| `mode_known()`, `has_erv_value(key)` | Gates for publishing |
| `get_current_mode_byte()`, `get_selected_mode_byte()` | Raw and user-selected mode; 0 while the ERV has not reported its mode since the last link-up |
| `get_fan_state()`, `get_fan_speed_level()`, `fan_speed_adjustable()` | Speed reporting |
| `get_intermittent_seconds()`, `get_humidity_setpoint()`, `get_humidity_mode()`, `get_turbo_timeout_hours()` | Settings |
| `write_mode_from_ha()`, `write_fan_speed_from_ha()`, `write_intermittent_minutes_from_ha()`, `write_humidity_setpoint_from_ha()`, `write_humidity_mode_from_ha()`, `write_turbo_timeout_hours_from_ha()`, `reset_filter_timer_from_ha()` | Commands |
| `quiesce_for_disconnect()`, `set_link_active()`, `is_link_active()` | Relay link |
| `erv_comm_fault()`, `erv_comm_ok()` | Watchdog inputs |
| `bus_a_checksum_errors()`, `bus_b_checksum_errors()`, `write_retries()`, `writes_dropped()`, `screen_cache_misses()` | Health counters since boot, for diagnostic sensors |
| `take_token_accept_max_ms()` | Slowest screen token accept since the last call, then resets |
| `dump_status()` | Non-blocking register dump, 4 registers per loop |
