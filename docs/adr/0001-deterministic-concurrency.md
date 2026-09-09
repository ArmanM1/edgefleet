# ADR 0001: Ordered commit after parallel validation

Status: accepted

Stateless validation runs in a fixed worker pool behind a bounded queue. Each result retains an
ingress ordinal. One coordinator buffers completed results and commits them strictly by ordinal.
This preserves concurrency for decoding/validation while making sequence classification, fleet
state, planner triggers, and event indexes independent of thread scheduling.

The tradeoff is a serial commit bottleneck and head-of-line blocking. That is acceptable for the
current 1,000 message/second target and materially simplifies the replay proof.
