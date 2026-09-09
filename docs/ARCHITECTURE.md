# Architecture

## Data path

The simulator derives every telemetry value from a scenario and `std::mt19937_64` seed. The
fault adapter transforms that finite sequence before ingestion. A producer submits deliveries to
a bounded queue; a fixed worker pool performs stateless validation; another bounded queue returns
results to one coordinator. Results carry their ingress ordinal, so completion order never leaks
into authoritative behavior.

The coordinator is the only writer to fleet state, the graph, planner traces, and the event log.
It buffers completed validation results in an ordered map until the next ordinal is present. This
serial commit point makes duplicate/out-of-order classification and append-only event numbering
reproducible across worker schedules.

## Ownership and lifetimes

- Queues own values while work is in flight and close explicitly during graceful shutdown.
- Worker threads receive copied/moved immutable telemetry values; they do not share fleet state.
- `FleetStateStore` owns current state by value and exposes copy snapshots under a mutex.
- `WeightedGraph`, `AStarPlanner`, and `EventLog` are owned for one run by the coordinator.
- `EventLog` flushes through RAII and also flushes synchronously at restart and finalization.

No component requires shared ownership or detached threads.

## Ordering and determinism

Internal event indexes are the canonical order. Source and receive timestamps remain fields for
validation and analysis. Canonical serializers use fixed field order and three-decimal floating
point formatting; fleet state and trace collections are sorted before FNV-1a evidence hashes are
calculated. Hashes detect accidental divergence and corruption; they are not cryptographic
authenticity proofs.

Planner runtime and wall-clock benchmark fields are deliberately excluded from the deterministic
decision hash. Replay reconstructs the graph and fleet state from accepted/map-change records,
reruns every recorded planner input, and compares the newly produced canonical route with both the
record and run manifest.

## Restart recovery

At a configured restart boundary the coordinator records a stopping lifecycle event, flushes the
log, clears current state, validates all complete checksummed log records, reapplies accepted
telemetry, and records the recovered count. A partial final line can be truncated to the last valid
record with `EventLog::recover_tail`; the unit suite exercises this path.

## Backpressure policy

Input and result queues have fixed scenario-defined capacities. Producers block when the input
queue is full, and workers block when the result queue is full. This preserves acknowledged data
and bounds memory instead of silently dropping accepted work. Transport loss is injected before
queue admission and logged as an explicit fault classification.

For a future live gateway, blocking would be surfaced as gRPC flow control and a deadline-based
`resource_exhausted` response rather than holding a client forever.
