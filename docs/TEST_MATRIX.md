# Test and verification matrix

| Area | Evidence | Current status |
|---|---|---|
| Canonical telemetry/checksum | Round-trip and mutation unit test | Pass |
| Sequence transitions | Accept, duplicate, out-of-order, stale unit test | Pass |
| A* planning | Stable path, dynamic edge block, battery constraint | Pass |
| Queue behavior | FIFO, close, capacity bound under two threads | Pass |
| Log recovery | Corrupt/partial final record truncation | Pass |
| End-to-end determinism | Same scenario twice yields equal state/decision hashes | Pass |
| Failure replay | Loss, duplicate, reorder, corruption, delay, failure, map change, restart | Pass |
| Independent planner replay | Every decision input rerun and canonical route compared | Pass |
| GCC and Clang | GitHub Actions matrix | Configured |
| AddressSanitizer + UndefinedBehaviorSanitizer | GCC 13 Docker run, 2026-08-07 | Pass |
| ThreadSanitizer | GCC 13 Docker run with ASLR disabled, 2026-08-07 | Pass |
| Dedicated fuzz targets | Decoder/scenario/log/planner harnesses | Planned |
| Coverage publication | CI artifact and threshold | Planned |

ASan/UBSan and TSan are intentionally separate. On Docker Desktop, GCC TSan requires
`--security-opt seccomp=unconfined` and `setarch x86_64 -R` because the default WSL2 address-space
layout causes TSan to abort with `unexpected memory mapping` before user code runs. The normal
GitHub-hosted Linux job does not use that local workaround.
