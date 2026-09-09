# ADR 0002: Internal event index is ordering authority

Status: accepted

Source clocks can drift and fault scenarios intentionally delay and reorder messages. EdgeFleet
therefore assigns a monotonic internal index at the coordinator. Source/receive timestamps are
validated data but never determine replay order. Per-vehicle sequences classify duplicates and
out-of-order deliveries.
