# Extract one real Cyberpunk 2077 REDengine streaming sector for local renderer research.
# Sector CR2W is a scene *description*, not a portable model or NorthStar .nscn.
# Do not redistribute extracted copyrighted game files or check them into Git.
[CmdletBinding()]
param(
  [string]$GamePath = 'C:\Games\Cyberpunk 2077',
  [string]$CliPath = '',
  [string]$SectorName = 'exterior_-18_28_0_0',
  [string]$Destination = '',
  [switch]$ConvertToJson,
  [switch]$DryRun
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if ($SectorName -notmatch '^exterior_-?\d+_-?\d+_-?\d+_\d+$') {
  throw "Only a single explicitly named vanilla exterior sector is accepted: $SectorName"
}
if (-not $Destination) {
  $Destination = Join-Path (Join-Path (Split-Path $PSScriptRoot -Parent) '..\Projects\CyberpunkRendererBenchmark') 'sector_reference'
}
$sourceArchive = Join-Path $GamePath 'archive\pc\content\basegame_3_nightcity.archive'
if (-not (Test-Path -LiteralPath $sourceArchive -PathType Leaf)) {
  throw "Cyberpunk archive not found: $sourceArchive"
}
$sectorFile = "$SectorName.streamingsector"
# Match only the requested basename, never the entire world. RED paths can use / or \.
$pattern = '(?i)(?:^|[\\/])' + [regex]::Escape($sectorFile) + '$'
$unbundleArgs = @('unbundle','-p',$sourceArchive,'-o',$Destination,'-r',$pattern)
Write-Host "[CP77] Source archive: $sourceArchive"
Write-Host "[CP77] Required resource: $sectorFile"
Write-Host "[CP77] Output directory: $Destination"
Write-Host "[CP77] Filter: $pattern"

if (-not $CliPath) {
  $tool = Get-Command WolvenKit.CLI.exe -ErrorAction SilentlyContinue
  if (-not $tool) { $tool = Get-Command wolvenkit.cli -ErrorAction SilentlyContinue }
  if ($tool) { $CliPath = $tool.Source }
}
if ($DryRun) {
  Write-Host ("[DRY RUN] WolvenKit.CLI.exe " + ($unbundleArgs -join ' '))
  Write-Host "[DRY RUN] No files have been changed."
  if (-not $CliPath) { Write-Warning "WolvenKit CLI not found on PATH; specify -CliPath for extraction." }
  return
}
if (-not $CliPath -or -not (Test-Path -LiteralPath $CliPath -PathType Leaf)) {
  throw 'WolvenKit CLI is not available. Install the official CLI and pass -CliPath. No data was extracted.'
}
if (Test-Path -LiteralPath $Destination) {
  $existing = @(Get-ChildItem -LiteralPath $Destination -Force -ErrorAction Stop)
  if ($existing.Count -ne 0) {
    throw "Refusing to overwrite a non-empty sector reference directory: $Destination"
  }
}
New-Item -ItemType Directory -Path $Destination -Force | Out-Null
Write-Host '[CP77] Selective unbundle started.'
& $CliPath @unbundleArgs
if ($LASTEXITCODE -ne 0) { throw "WolvenKit unbundle failed with code $LASTEXITCODE" }
$sectors = @(Get-ChildItem -LiteralPath $Destination -File -Recurse |
  Where-Object { $_.Name -eq $sectorFile })
if ($sectors.Count -ne 1) {
  throw "Expected exactly one $sectorFile, obtained $($sectors.Count). Verify game build, archive index and WolvenKit CLI."
}
$sector = $sectors[0]
$rawInfo = [ordered]@{
  schema = 'northstar.cyberpunk.sector-reference.v1'
  source_game_path = $GamePath
  source_archive = $sourceArchive
  requested_depot_path = 'base\worlds\03_night_city\_compiled\default\' + $sectorFile
  actual_extracted_path = $sector.FullName
  size_bytes = $sector.Length
  sha256 = (Get-FileHash -LiteralPath $sector.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
  is_original_sector_extracted = $true
  is_northstar_scene_imported = $false
  geometry_dependencies_resolved = $false
  materials_and_textures_resolved = $false
  note = 'REDengine sector requires interpretation of node transforms, mesh refs, materials and dependency graph.'
}
if ($ConvertToJson) {
  Write-Host '[CP77] Converting sector metadata to inspection-friendly JSON.'
  & $CliPath convert -s $sector.FullName
  if ($LASTEXITCODE -ne 0) {
    Write-Warning 'WolvenKit convert failed. Original sector was nevertheless extracted.'
  } else {
    $rawInfo.convert_invoked = $true
  }
}
$manifest = Join-Path $Destination 'sector_manifest.json'
$rawInfo | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $manifest -Encoding UTF8
Write-Host ("[CP77] Verified original sector: " + $sector.FullName)
Write-Host ("[CP77] Manifest: " + $manifest)
Write-Host '[CP77] Next step: inspect CR2W nodeData and resolve .mesh/.xbm dependencies before NorthStar import.'
