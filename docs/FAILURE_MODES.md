# Failure modes

| Failure | Injection point | Expected behavior | Evidence |
|---|---|---|---|
| Packet loss | Before queue admission | No state update; explicit `FAULT` record | `transport_loss` metric/report |
| Delay | Receive timestamp | Accepted if otherwise valid; observable latency data preserved | Event record |
| Duplicate | Delivery sequence | Idempotent rejection | `duplicate` classification |
| Reordering | Delivery ordering | Older per-vehicle sequence rejected | `out_of_order` classification |
| Corruption | Payload checksum | Stateless rejection before state mutation | `corrupted` classification |
| Vehicle failure | Health field | Failed health retained in latest valid state | `state` CLI |
| Dynamic obstacle | Graph edge | All known vehicles receive a new A* decision or explicit no-route | Decision records |
| Process restart | Coordinator boundary | Flush, clear, validate log, rebuild every acknowledged state | Lifecycle + replay report |
| Partial log tail | Storage reader | Stop at last complete checksum-valid record; explicit recovery truncation | Unit test |
| Queue saturation | Bounded queues | Producer/worker backpressure; no unbounded allocation | Peak-depth metrics |
