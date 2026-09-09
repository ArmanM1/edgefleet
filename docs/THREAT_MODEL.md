# Threat model and synthetic-data statement

EdgeFleet uses only generated grid maps, abstract objectives, and synthetic vehicle telemetry. It
does not connect to real vehicles, weapons, operational networks, restricted datasets, or secrets.
It is not flight software, safety certified, or production ready.

## Protected properties

- Invalid input cannot corrupt previously accepted vehicle state.
- Memory use attributable to in-flight telemetry is bounded by configured queue capacities.
- Every accepted or rejected delivery has an auditable canonical-order record.
- A truncated or corrupted log tail is detected before recovery proceeds.
- Scenario inputs cannot execute arbitrary commands.

## Input controls

- Scenario ranges and unknown keys are validated before threads start.
- Vehicle identifiers are length-limited and restricted to alphanumeric, hyphen, and underscore.
- Schema version, timestamps, finite numeric bounds, battery range, and checksums are validated.
- Event log fields reject pipe/newline delimiters and records are checksummed.
- Services are not network-exposed in the current build. A future gateway must bind localhost by
  default, cap decoded message sizes, enforce deadlines/rates, and use authenticated transport when
  leaving a development machine.

FNV-1a is used as a fast deterministic corruption/evidence hash, not a MAC. An adversarial storage
threat would require a cryptographic digest plus authenticated manifests.
