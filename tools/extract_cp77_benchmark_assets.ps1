# Extract the meshes actually referenced by Cyberpunk's built-in Night City
# benchmark test sectors. Does not alter the game installation.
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
$raw=Join-Path $project 'cp77_bench_raw'
$export=Join-Path $project 'cp77_bench_export'
if(-not $Cli){$Cli=Join-Path $root 'out\tools\WolvenKit.Console-10.0.0-beta.1\WolvenKit.CLI.exe'}
if(-not (Test-Path $Cli -PathType Leaf)){throw "WolvenKit CLI missing: $Cli"}
$env:DOTNET_ROOT=Join-Path $root 'out\tools\dotnet'
$env:DOTNET_ROOT_X64=$env:DOTNET_ROOT
$python='C:\msys64\mingw64\bin\python.exe'
Push-Location $root
try{
 $rows=& $python 'tools/create_cp77_official_benchmark.py' --list
 if($LASTEXITCODE -ne 0){throw 'Unable to list benchmark mesh dependencies'}
 $source=($rows|Out-String|ConvertFrom-Json)
 if($source.Count -lt 20){throw 'Source benchmark mesh list unexpectedly short'}
 $names=@($source | ForEach-Object{[IO.Path]::GetFileName($_)} | Sort-Object -Unique)
 $pattern='(?i)(?:^|[\\/])(?:'+(($names|ForEach-Object{[regex]::Escape($_)}) -join '|')+')$'
 Write-Output ("[CP77 BENCH] source mesh paths: "+$source.Count)
 Write-Output ("[CP77 BENCH] selected basenames: "+$names.Count)
 if($DryRun){Write-Output '[DRY RUN] No files extracted.';return}
 New-Item -ItemType Directory -Force -Path $raw,$export|Out-Null
 foreach($archiveName in @('basegame_3_nightcity.archive','basegame_4_gamedata.archive')){
  if($SkipUnbundle){continue}
  $archive=Join-Path $Game ('archive\pc\content\'+$archiveName)
  if(-not(Test-Path $archive)){throw "Archive missing: $archive"}
  & $Cli unbundle -p $archive -o $raw -r $pattern -v Quiet
  if($LASTEXITCODE -ne 0){throw "Unbundle failed: $archiveName"}
 }
 $meshes=@(Get-ChildItem -LiteralPath $raw -File -Recurse -Filter '*.mesh')
 if($meshes.Count -eq 0){throw 'No game geometry extracted'}
 Write-Output ("[CP77 BENCH] raw mesh file count: "+$meshes.Count)
 # Materials stay provisional until RED multilayer dependency resolution.
 # WithMaterials=false in WolvenKit Console appsettings preserves GLB geometry.
 & $Cli export $raw -o $export -gp $Game -v Quiet
 if($LASTEXITCODE -ne 0){throw "WolvenKit GLB export failed"}
 $glbs=@(Get-ChildItem $export -File -Recurse -Filter '*.glb')
 Write-Output ("[CP77 BENCH] exported GLB files: "+$glbs.Count)
 if($glbs.Count -lt 20){throw "Insufficient GLB export coverage"}
}finally{Pop-Location}
