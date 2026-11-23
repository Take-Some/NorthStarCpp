# Extract high-impact original Cyberpunk 2077 instanced meshes, no proxies.
[CmdletBinding()]
param([string]$Game='C:\Games\Cyberpunk 2077',[switch]$DryRun)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$project=Join-Path $root '..\Projects\CyberpunkRendererBenchmark'
$selection=Join-Path $project 'cp77_missing_instanced_mesh_selection.json'
if(-not(Test-Path $selection)){throw 'Run tools/select_cp77_instanced_meshes.py first'}
$refs=@((Get-Content $selection -Raw|ConvertFrom-Json).selected)
$names=@($refs|ForEach-Object{[IO.Path]::GetFileName($_)}|Sort-Object -Unique)
$regex='(?i)(?:^|[\\/])(?:'+(($names|ForEach-Object{[regex]::Escape($_)})-join '|')+')$'
$cli=Join-Path $root 'out\tools\WolvenKit.Console-10.0.0-beta.1\WolvenKit.CLI.exe'
$env:DOTNET_ROOT=Join-Path $root 'out\tools\dotnet'
$env:DOTNET_ROOT_X64=$env:DOTNET_ROOT
$raw=Join-Path $project 'cp77_instanced_additional_raw'
$export=Join-Path $project 'cp77_instanced_additional_export'
Write-Output ('High-impact source mesh paths: '+$refs.Count)
if($DryRun){Write-Output 'DRY RUN';return}
New-Item -ItemType Directory -Force -Path $raw,$export|Out-Null
foreach($archive in @('basegame_3_nightcity.archive','basegame_4_gamedata.archive','basegame_4_appearance.archive')){
 $source=Join-Path $Game ('archive\pc\content\'+$archive)
 if(-not(Test-Path $source)){continue}
 & $cli unbundle -p $source -o $raw -r $regex -v Quiet
 if($LASTEXITCODE -ne 0){Write-Warning ("Unbundle nonzero exit for "+$archive+': '+$LASTEXITCODE)}
}
$rawfiles=@(Get-ChildItem $raw -Recurse -Filter '*.mesh' -File)
Write-Output ('Original mesh binaries extracted: '+$rawfiles.Count)
if($rawfiles.Count -lt 1){throw 'No source mesh matches in installed game'}
& $cli convert s $raw -r '\.mesh$' -v Quiet
if($LASTEXITCODE -ne 0){Write-Warning "mesh.json conversion exited $LASTEXITCODE"}
& $cli export $raw -o $export -gp $Game -v Quiet
if($LASTEXITCODE -ne 0){Write-Warning "WolvenKit GLB export exited $LASTEXITCODE"}
Write-Output ('Source mesh JSON decoded: '+@(Get-ChildItem $raw -Recurse -Filter '*.mesh.json' -File).Count)
Write-Output ('Original GLB exports: '+@(Get-ChildItem $export -Recurse -Filter '*.glb' -File).Count)
