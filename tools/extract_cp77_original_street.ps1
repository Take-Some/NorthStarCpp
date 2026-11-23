# Extract and export only RED4 meshes referenced by the selected nine original
# Night City sectors. Everything is local; never redistribute CP2077 assets.
[CmdletBinding()]
param(
  [string]$GamePath='C:\Games\Cyberpunk 2077',
  [string]$Cli='',
  [switch]$SkipUnbundle,
  [switch]$DryRun
)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$project=Join-Path $root '..\Projects\CyberpunkRendererBenchmark'
$raw=Join-Path $project 'cp77_raw'
$export=Join-Path $project 'cp77_export'
if(-not $Cli){$Cli=Join-Path $root 'out\tools\WolvenKit.Console-10.0.0-beta.1\WolvenKit.CLI.exe'}
if(-not(Test-Path -LiteralPath $Cli -PathType Leaf)){throw "WolvenKit 10 CLI missing: $Cli"}
$dotnet=Join-Path $root 'out\tools\dotnet'
$env:DOTNET_ROOT=$dotnet
$env:DOTNET_ROOT_X64=$dotnet
$py='C:\msys64\mingw64\bin\python.exe'
$select=@'
from tools.import_cp77_original_street import instances, select
import json
items,_ = select(instances())
print(json.dumps(items,ensure_ascii=True))
'@
Push-Location $root
try{
  $list=(& $py -c $select | Out-String | ConvertFrom-Json)
  if(-not $list -or $list.Count -lt 5){throw 'No real mesh dependencies selected'}
  $stems=@($list|ForEach-Object { [IO.Path]::GetFileName($_) }|Sort-Object -Unique)
  $regex='(?i)(?:^|[\\/])(?:'+(($stems|ForEach-Object { [regex]::Escape($_) }) -join '|')+')$'
  $archive=Join-Path $GamePath 'archive\pc\content\basegame_3_nightcity.archive'
  if(-not(Test-Path $archive)){throw "Game archive missing $archive"}
  Write-Host "[CP77] original referenced meshes: $($list.Count), unique filenames: $($stems.Count)"
  Write-Host "[CP77] archive filter length: $($regex.Length)"
  if($DryRun){Write-Host '[DRY RUN] No assets extracted.';return}
  New-Item -ItemType Directory -Force -Path $raw,$export | Out-Null
  if(-not $SkipUnbundle){
    & $Cli unbundle -p $archive -o $raw -r $regex -v Minimal
    if($LASTEXITCODE -ne 0){throw "Unbundle failed ($LASTEXITCODE)"}
  }
  $meshFiles=@(Get-ChildItem $raw -Recurse -File -Filter '*.mesh')
  Write-Host "[CP77] source .mesh on disk: $($meshFiles.Count)"
  if($meshFiles.Count -eq 0){throw 'No original mesh assets obtained'}
  # Exporting as a folder uses one ArchiveManager initialization and avoids
  # 60+ process starts. WithMaterials=false is set in CLI appsettings.
  & $Cli export $raw -o $export -gp $GamePath -v Minimal
  if($LASTEXITCODE -ne 0){throw "Mesh exporter failed ($LASTEXITCODE)"}
  $glbs=@(Get-ChildItem $export -Recurse -File -Filter '*.glb')
  Write-Host "[CP77] exported glb geometry: $($glbs.Count)"
  if($glbs.Count -eq 0){throw 'Mesh export produced no GLB geometry'}
}finally{Pop-Location}
