#!/usr/bin/env bash
set -euo pipefail

image="edgefleet:local"
artifact_dir="${1:-$PWD/artifacts/demo}"
mkdir -p "$artifact_dir"
docker build --tag "$image" .
docker run --rm \
  --volume "$artifact_dir:/opt/edgefleet/artifacts/demo" \
  "$image" demo scenarios/demo.scenario --output artifacts/demo
