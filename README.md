# EdgeFleet

[![CI](https://github.com/ArmanM1/edgefleet/actions/workflows/ci.yml/badge.svg)](https://github.com/ArmanM1/edgefleet/actions/workflows/ci.yml)

EdgeFleet is a C++20 mission-planning and telemetry-replay system for synthetic unmanned
vehicle fleets. It validates concurrent telemetry, applies deterministic A* route planning,
records checksummed append-only events, injects repeatable failures, recovers acknowledged
state after a restart, and independently replays state transitions and planner decisions.

It is deliberately local, synthetic, and non-weaponized. The point is systems rigor:
bounded concurrency, explicit failure classification, deterministic evidence, and honest
performance measurement.

## Verified today

- 100 simulated vehicles at a paced 10 Hz each (1,000 configured messages/second).
- Fixed validation worker pool, bounded input/result queues, backpressure, and deterministic
  coordinator commit order.
- Schema, identity, time, bounds, checksum, stale, duplicate, and out-of-order validation.
- Weighted grid graph, deterministic A*, battery reserve constraints, blocked-edge replanning,
  and inspectable decision traces.
- Deterministic packet loss, delay, duplication, reordering, corruption, vehicle failure,
  map changes, and service restart injection.
- Checksummed append-only log, partial-tail recovery, state reconstruction, and offline planner
  re-execution with state/decision hash comparison.
- CLI, Prometheus text metrics, JSON benchmark/failure/replay reports, Docker, GCC/Clang CI,
  ASan, UBSan, and a separate TSan job.

On the recorded Docker Desktop baseline, EdgeFleet processed 10,226 deliveries over 10
simulated seconds, accepted 9,317, classified 909 as rejected/lost, and reproduced all state
and 200 planner decisions. The configured 1,000 msg/s load produced p50 **0.661 ms** and p95
**12.540 ms** ingest-to-state latency. The forced restart is visible in the p99 **335.475 ms**
tail. See [benchmark methodology](docs/BENCHMARKS.md) and the
[raw result](benchmarks/raw/2026-08-07-docker-desktop.json); these are measurements on one
machine, not universal guarantees.

## One-command verification

Docker is the only prerequisite:

```bash
./scripts/verify.sh
```

On PowerShell:

```powershell
.\scripts\verify.ps1
```

Both commands build the image, run the unit/integration/property-style suite during the image
build, then execute normal and degraded scenarios whose replay must match before the command
returns success.

Run the full 100-vehicle demo and retain its evidence locally:

```bash
./scripts/demo.sh
```

```powershell
.\scripts\demo.ps1
```

## Native build

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/edgefleet demo
```

The default build has no third-party runtime dependencies. The versioned
[Protocol Buffers contract](proto/telemetry.proto) is checked in so a gRPC adapter can be added
without changing the internal model.

## CLI

```text
edgefleet run <scenario> [--output <directory>]
edgefleet demo [scenario] [--output <directory>]
edgefleet benchmark <scenario> [--output <directory>]
edgefleet replay <run-directory>
edgefleet state <run-directory>
edgefleet metrics <run-directory>
edgefleet compare <left-run-directory> <right-run-directory>
```

Each run directory contains:

```text
events.log           checksummed canonical event sequence
run.manifest         seed, versions, configuration and expected hashes
replay_report.json   independent state and planner replay comparison
failure_report.json  expected injections and observed classifications
metrics.prom         Prometheus-format counters and latency quantiles
benchmark.json       machine-readable run summary
```

## Architecture

```mermaid
flowchart LR
  S["Seeded simulator"] --> F["Deterministic fault adapter"]
  F --> IQ["Bounded ingest queue"]
  IQ --> W["Fixed validation workers"]
  W --> OQ["Bounded result queue"]
  OQ --> C["Ordered commit coordinator"]
  C --> FS["Fleet state store"]
  C --> P["A* planner"]
  C --> L["Append-only event log"]
  L --> R["Offline replay and recovery"]
  FS --> CLI["CLI and metrics"]
  P --> CLI
  R --> CLI
```

Workers may finish out of order; only the coordinator can mutate authoritative state or append
records, and it commits by canonical delivery ordinal. Source timestamps remain data, never the
ordering authority. More detail is in [architecture](docs/ARCHITECTURE.md) and the
[decision records](docs/adr).

## Truth boundary and roadmap

The repository implements a substantial vertical slice through the PRD, but does not pretend
unfinished milestones are done:

| Requirement | Status |
|---|---|
| Deterministic simulator, state store, A*, log, replay | Verified |
| 100-vehicle bounded concurrent ingest and measured baseline | Verified |
| Dynamic edge replanning and all requested deterministic failure classes | Verified |
| Restart recovery and planner-decision comparison | Verified |
| Versioned Protobuf schema | Defined; default adapter remains in-process |
| gRPC streaming gateway | Planned |
| D* Lite / Lifelong Planning A* | Planned; current replans rerun deterministic A* |
| Dedicated libFuzzer/property framework and coverage publication | Planned |
| Web map/replay scrubber | Stretch goal |

See the [test matrix](docs/TEST_MATRIX.md), [scenario guide](docs/SCENARIOS.md), and
[threat model](docs/THREAT_MODEL.md).

## Repository map

```text
app/                 CLI
include/edgefleet/   public C++ interfaces
src/                 simulator, validation, planner, log, replay
tests/               dependency-free deterministic test executable
proto/               versioned telemetry/gRPC contract
scenarios/           normal, compact-failure, and 100-vehicle demo inputs
docs/                architecture, ADRs, benchmark and safety evidence
benchmarks/raw/      committed measured results and environment metadata
```

## License

MIT. See [LICENSE](LICENSE).
