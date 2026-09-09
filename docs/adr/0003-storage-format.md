# ADR 0003: Checksummed text event log

Status: accepted for the local demonstrator

Each record is `index|type|canonical-payload|fnv1a64(body)` followed by a newline. This format is
append-only, inspectable, dependency-free, and can detect a corrupt or partial tail. Run manifests
pin configuration, schema/planner/build versions, log hash, final-state hash, and decision hash.

FNV-1a is not cryptographic. A production or adversarial deployment should use a length-delimited
binary format, cryptographic content hashes, durable `fsync` policy, and authenticated manifests.
