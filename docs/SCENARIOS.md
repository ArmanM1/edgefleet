# Scenario authoring

Scenario files are declarative `key=value` text. Blank lines and `#` comments are allowed; unknown
keys and invalid bounds fail closed. No value is executed as a command.

## Core keys

| Key | Meaning |
|---|---|
| `name` | Delimiter-free run name |
| `seed` | Deterministic 64-bit simulator seed |
| `vehicles` | Fleet size, 1–10,000 |
| `messages_per_vehicle` | Telemetry count per vehicle |
| `telemetry_hz` | Source timestamp cadence |
| `pace_realtime` | If true, emit source ticks at wall-clock cadence |
| `queue_capacity` | Bound for both worker queues |
| `workers` | Fixed validation worker count |
| `grid_width`, `grid_height` | Synthetic map dimensions |
| `battery_reserve_percent` | Minimum reserve after route cost |

## Fault and lifecycle keys

`fault.loss_every`, `fault.duplicate_every`, `fault.reorder_every`, and
`fault.corrupt_every` apply a deterministic transformation every Nth source/delivery. Zero disables
the fault. `fault.delay_ms` shifts receive timestamps. `fault.vehicle_failure_sequence` marks the
first vehicle failed from that sequence onward.

`map.change_after` blocks `map.block_from` ↔ `map.block_to` after N committed deliveries and
replans all known vehicles. `restart_after` performs log-backed state reconstruction after N
committed deliveries.

Start with [normal.scenario](../scenarios/normal.scenario), use
[failure.scenario](../scenarios/failure.scenario) for a fast incident, and reserve
[demo.scenario](../scenarios/demo.scenario) for the paced 100-vehicle benchmark.
