# Operations and troubleshooting

## Normal operation

- **ERV Status = Normal** (or Off, Defrosting and so on) and **ERV Proxy Link = on**.
- The status line every 15 s shows `Err:0` on both buses and `Miss:0` after boot.
- In "Nest in charge" the ERV runs Continuous HIGH or MED during Nest calls and Standby between them.

## Common tasks

| Task | How |
| --- | --- |
| Take the ESP out of the path | Turn on **Proxy Bypass (Screen Only)**. It survives reboots |
| Firmware update | Normal OTA. The relays drop at OTA start and come back after reboot; a failed OTA re-engages them |
| Reset the filter timer | **Reset ERV Filter Timer** button, or the screen |
| Inspect every register | **Dump Proxy Register Cache**, then read the log |
| Let the Nest drive the ERV | **Nest Ventilation Behavior** = Nest in charge |
| Override the Nest | Change the mode on the screen or in HA; respected until the next Nest call change |

## Log tags

| Tag | What it tells you |
| --- | --- |
| `PROXY |` | 15 s health: cycles, bytes, checksum errors, echoes, cache misses, current mode |
| `BOOT |` | Boot milestones (first 3 minutes and in register dumps) |
| `[ERV state]` | Changes of mode and fan state registers |
| `[Watch]` | Changes of other polled registers (hunting for unmapped flags) |
| `[HA -> ERV]` | Commands from Home Assistant |
| `[VTTOUCHW -> ERV]` | Writes from the wall screen |
| `[Link]` | Relay link up / down |
| `erv_comm` | Watchdog actions |
| `nest` | Nest controller decisions |

## Troubleshooting

| Symptom | Likely cause | What to do |
| --- | --- | --- |
| ERV Status "No ERV communication", relays clicking every 1, 5, 15 min | Bus A dead: wiring, A/B swapped, Tail485 | Check Bus A wiring; the screen keeps working direct meanwhile |
| `Err` count climbing on one bus | A/B polarity, noise, termination | Swap A/B on that bus; try termination on/off |
| Screen shows Error 1 / E50 | Bus B not served in time | Check `BusB token accept` and `cache-miss holds` lines; check Bus B wiring |
| `[Bus B] Line still busy after 100 ms` | Collisions on Bus B | Check for a second controller on the screen side |
| `No ack for a write frame` / `Write dropped` | ERV did not ACK | Occasional is fine; frequent means Bus A noise |
| `ERV kept 0x…` | ERV rejected or overrode a value | Value out of range or a mode that ignores it |
| HA entities unavailable, uptime still counting | Wi-Fi or API drop | Check Wi-Fi signal (below -70 dBm is marginal) |
| HA shows the ERV device as needing attention after an update | API encryption key changed | Reconfigure the ESPHome entry and enter the key from `secrets.yaml` |
| ESP unreachable on the network | It cannot join Wi-Fi | Connect to the `VanEE ERV Proxy Fallback` access point; the ESP is at 192.168.4.1 |
| Telemetry shows unknown | Proxy off the buses (bypass, update, fault) | Expected; values return when the link is back |
| HA entities unavailable, uptime reset | ESP restarted | Check the reset reason in the logs |
| Nest in charge does nothing | Behaviour is "Just a sensor", Turbo active, defrost hold, or manual override | Check the `nest` log lines |
| Speed slider snaps back | Mode is SMART, Away, Turbo or Standby | Expected; the ERV picks the speed there |

## Recovery

- **Restore factory wiring quickly:** turn on Proxy Bypass, or unplug the ESP. Both leave the NC link in
  place.
- **Remove the proxy entirely:** reconnect the screen's A/B to the ERV's A/B directly.

## Backups

The component, device YAML and HA package all live in this repository. Commit any change made in the
ESPHome dashboard back here.
