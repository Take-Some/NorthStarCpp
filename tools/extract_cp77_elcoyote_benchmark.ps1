# Extract original assets referenced by the game's built-in performance benchmark area.
# Requires pre-existing local WolvenKit CLI 10 and a separately owned game install.
# Never stage/copy copyrighted assets into a public repository.
[CmdletBinding()]
param(
 [string]$Game='C:\Games\Cyberpunk 2077',
 [string]$Cli='',
 [switch]$DryRun,
 [switch]$SkipUnbundle
)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$project=Join-Path $root '..\Projects\CyberpunkRendererBenchmark'
$raw=Join-Path $project 'benchmark_elcoyote_raw'
$out=Join-Path $project 'benchmark_elcoyote_export'
if(-not $Cli){$Cli=Join-Path $root 'out\tools\WolvenKit.Console-10.0.0-beta.1\WolvenKit.CLI.exe'}
if(-not(Test-Path -LiteralPath $Cli -PathType Leaf)){throw "Missing WolvenKit: $Cli"}
$env:DOTNET_ROOT=Join-Path $root 'out\tools\dotnet'
$env:DOTNET_ROOT_X64=$env:DOTNET_ROOT
$py='C:\msys64\mingw64\bin\python.exe'
$archive=Join-Path $Game 'archive\pc\content\basegame_3_nightcity.archive'
if(-not(Test-Path $archive -PathType Leaf)){throw "Missing Cyberpunk source archive $archive"}
Push-Location $root
try {
 $paths=(& $py tools/import_cp77_elcoyote_benchmark.py --selection | ConvertFrom-Json)
 if($LASTEXITCODE -ne 0 -or $paths.Count -lt 5) {
   throw 'No original source mesh selection'
 }
 $names=@($paths | ForEach-Object {[IO.Path]::GetFileName($_)} | Sort-Object -Unique)
 $regex='(?i)(?:^|[\\/])(?:'+(($names|ForEach-Object {[regex]::Escape($_)}) -join '|')+')$'
 Write-Host "[CP77 native benchmark] selective mesh count $($names.Count); regex length $($regex.Length)"
 if($DryRun){Write-Host '[DRY RUN] No files changed';return}
 New-Item -ItemType Directory -Path $raw,$out -Force | Out-Null
 if(-not $SkipUnbundle) {
  & $Cli unbundle -p $archive -o $raw -r $regex -v Minimal
  if($LASTEXITCODE -ne 0){throw "Selective unbundle failed: $LASTEXITCODE"}
 }
 $meshes=@(Get-ChildItem $raw -Recurse -File -Filter '*.mesh')
 if($meshes.Count -eq 0){throw 'No real mesh sources extracted'}
 Write-Host "[CP77 native benchmark] source meshes $($meshes.Count)"
 & $Cli export $raw -o $out -gp $Game -v Minimal
 if($LASTEXITCODE -ne 0){throw "GLB export failed: $LASTEXITCODE"}
 $glbs=@(Get-ChildItem $out -Recurse -File -Filter '*.glb')
 if($glbs.Count -eq 0){throw 'No GLB exports created'}
 Write-Host "[CP77 native benchmark] exported GLB files $($glbs.Count)"
} finally {Pop-Location}
