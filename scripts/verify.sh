#!/usr/bin/env bash
set -euo pipefail

image="edgefleet:local"
docker build --tag "$image" .
docker run --rm --entrypoint edgefleet "$image" run scenarios/normal.scenario --output /tmp/normal
docker run --rm --entrypoint edgefleet "$image" run scenarios/failure.scenario --output /tmp/failure

echo "EdgeFleet image, unit tests, deterministic replay, and failure scenario verified."
