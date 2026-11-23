# Extract original REDengine .mi materials referenced by benchmark mesh sections.
# Source files remain untouched in installed Cyberpunk 2077.
[CmdletBinding()]
param([string]$Game='C:\Games\Cyberpunk 2077',[switch]$DryRun)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$project=Join-Path $root '..\Projects\CyberpunkRendererBenchmark'
$selection=Join-Path $project 'cp77_mi_selection.json'
if(-not (Test-Path $selection)){throw "Run tools/scan_cp77_mi_materials.py first"}
$refs=@((Get-Content $selection -Raw|ConvertFrom-Json).selected)
if($refs.Count -eq 0){throw 'No MI dependencies'}
# Match basenames; path validation after extraction prevents accidental mismatched pairing.
$names=@($refs|ForEach-Object{[IO.Path]::GetFileName($_)}|Sort-Object -Unique)
$regex='(?i)(?:^|[\\/])(?:'+(($names|ForEach-Object{[regex]::Escape($_)})-join '|')+')$'
$dest=Join-Path $project 'cp77_mi_raw'
$cli=Join-Path $root 'out\tools\WolvenKit.Console-10.0.0-beta.1\WolvenKit.CLI.exe'
$env:DOTNET_ROOT=Join-Path $root 'out\tools\dotnet'
$env:DOTNET_ROOT_X64=$env:DOTNET_ROOT
Write-Output ('Selected MI assets: '+$refs.Count)
if($DryRun){Write-Output "DRY RUN";return}
New-Item -ItemType Directory -Force -Path $dest |Out-Null
foreach($archive in @('basegame_1_engine.archive','basegame_3_nightcity.archive',
    'basegame_4_gamedata.archive','basegame_4_appearance.archive')){
 $a=Join-Path $Game ('archive\pc\content\'+$archive)
 if(-not (Test-Path $a)){continue}
 & $cli unbundle -p $a -o $dest -r $regex -v Quiet
 if($LASTEXITCODE -ne 0){Write-Warning "Unbundle exit $LASTEXITCODE for $archive"}
}
$source=@(Get-ChildItem $dest -Recurse -Filter '*.mi' -File)
Write-Output ("Extracted MI binaries: "+$source.Count)
if($source.Count -lt 1){throw 'No MI resources found in game archives'}
& $cli convert s $dest -r '\.mi$' -v Quiet
if($LASTEXITCODE -ne 0){Write-Warning "WolvenKit MI JSON conversion exit $LASTEXITCODE"}
Write-Output ("Decoded MI JSON: "+@(Get-ChildItem $dest -Recurse -Filter '*.mi.json' -File).Count)
