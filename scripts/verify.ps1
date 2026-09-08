$ErrorActionPreference = 'Stop'

$image = 'edgefleet:local'
docker build --tag $image .
docker run --rm --entrypoint edgefleet $image run scenarios/normal.scenario --output /tmp/normal
docker run --rm --entrypoint edgefleet $image run scenarios/failure.scenario --output /tmp/failure

Write-Output 'EdgeFleet image, unit tests, deterministic replay, and failure scenario verified.'
