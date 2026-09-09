# ADR 0004: Deterministic A* baseline

Status: accepted

A* on a weighted graph is the baseline because its inputs, constraint checks, route, and cost are
easy to inspect. Euclidean distance is admissible on the unit grid. Neighbor lists and the open-set
tie break are deterministic. Dynamic changes currently rerun A* for each known vehicle.

D* Lite or Lifelong Planning A* remains a later milestone; this repository does not describe the
baseline rerun as incremental planning.
