# Extract exact original REDengine mesh dependencies for worldEntityNode actors.
# Source Cyberpunk game archives remain read-only. Assets stay project-local.
[CmdletBinding()]
param([string]$Game='C:\Games\Cyberpunk 2077',[switch]$DryRun)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$project=Join-Path $root '..\Projects\CyberpunkRendererBenchmark'
$data=Get-Content (Join-Path $project 'cp77_actor_mesh_selection.json') -Raw|ConvertFrom-Json
$refs=@($data.selected)
$names=@($refs |ForEach-Object{[IO.Path]::GetFileName($_)}|Sort-Object -Unique)
$regex='(?i)(?:^|[\\/])(?:'+(($names|ForEach-Object{[regex]::Escape($_)})-join '|')+')$'
$cli=Join-Path $root 'out\tools\WolvenKit.Console-10.0.0-beta.1\WolvenKit.CLI.exe'
$env:DOTNET_ROOT=Join-Path $root 'out\tools\dotnet'
$env:DOTNET_ROOT_X64=$env:DOTNET_ROOT
$raw=Join-Path $project 'cp77_actor_mesh_raw'
$export=Join-Path $project 'cp77_actor_mesh_export'
Write-Output ('Exact source actor meshes selected: '+$refs.Count)
if($DryRun){Write-Output 'DRY RUN';return}
New-Item -ItemType Directory -Force -Path $raw,$export|Out-Null
foreach($a in @('basegame_3_nightcity.archive','basegame_4_gamedata.archive','basegame_4_appearance.archive')){
 $file=Join-Path $Game ('archive\pc\content\'+$a)
 if(-not(Test-Path $file)){continue}
 & $cli unbundle -p $file -o $raw -r $regex -v Quiet
 if($LASTEXITCODE -ne 0){Write-Warning ('Extractor returned '+$LASTEXITCODE+' from '+$a)}
}
Write-Output ('Source MESH binaries: '+@(Get-ChildItem $raw -Recurse -File -Filter '*.mesh').Count)
& $cli convert s $raw -r '\.mesh$' -v Quiet
if($LASTEXITCODE -ne 0){Write-Warning ('MESH JSON decode '+$LASTEXITCODE)}
& $cli export $raw -o $export -gp $Game -v Quiet
if($LASTEXITCODE -ne 0){Write-Warning ('Mesh GLB export '+$LASTEXITCODE)}
Write-Output ('Source MESH JSON: '+@(Get-ChildItem $raw -Recurse -File -Filter '*.mesh.json').Count)
Write-Output ('Source actor GLB: '+@(Get-ChildItem $export -Recurse -File -Filter '*.glb').Count)
