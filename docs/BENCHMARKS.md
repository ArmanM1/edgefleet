# Benchmark methodology

## Baseline procedure

The committed baseline was produced on 2026-08-07 with:

```powershell
docker build --tag edgefleet:dev .
docker run --rm --volume "<host-artifacts>:/opt/edgefleet/artifacts/verified-demo" `
  edgefleet:dev benchmark scenarios/demo.scenario --output artifacts/verified-demo
```

The scenario uses 100 vehicles, 100 messages per vehicle, a 10 Hz real-time cadence, eight
validation workers, and bounded 256-entry queues. Fault injection adds deliveries, resulting in
10,226 coordinator-visible items across roughly ten seconds.

`ingest_latency_us` starts immediately before a delivery is admitted to the bounded input queue
and ends after ordered classification/state application. It therefore includes queue blocking,
worker scheduling, ordered-commit waiting, log append, and any synchronous restart recovery at
the corresponding ordinal. It does not include external network transport because the current
verified adapter is in-process.

Throughput is total classified deliveries divided by run wall time. Timing values are never part
of deterministic state/decision hashes.

## Recorded result

| Metric | Result |
|---|---:|
| Configured source rate | 1,000 messages/second |
| Deliveries after fault transforms | 10,226 |
| Accepted | 9,317 |
| Rejected or transport-lost | 909 |
| Wall runtime | 9,906 ms |
| Observed classified throughput | 1,032.30 deliveries/second |
| p50 ingest-to-state | 661 µs |
| p95 ingest-to-state | 12,540 µs |
| p99 ingest-to-state | 335,475 µs |
| Peak input/result queue | 131 / 256 |
| Planner calls/replans | 200 / 100 |
| Replay state/decision mismatches | 0 / 0 |

The p95 target is met on this machine. The p99 tail includes the deliberately synchronous forced
restart, full acknowledged-state reconstruction, and bounded backlog draining while recovery owns
the coordinator. Results will vary by hardware and Docker VM allocation; rerun and report local
numbers rather than reusing these as guarantees.
