param(
  [string]$ArtifactDirectory = (Join-Path (Get-Location) 'artifacts\demo')
)

$ErrorActionPreference = 'Stop'
$image = 'edgefleet:local'
$resolvedArtifacts = [System.IO.Path]::GetFullPath($ArtifactDirectory)
New-Item -ItemType Directory -Force -Path $resolvedArtifacts | Out-Null
docker build --tag $image .
docker run --rm --volume "${resolvedArtifacts}:/opt/edgefleet/artifacts/demo" `
  $image demo scenarios/demo.scenario --output artifacts/demo
