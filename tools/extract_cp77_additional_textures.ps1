# Extract only original XBM images referenced by local REDengine mesh materials.
# No files are altered inside the installed game. No redistribution permitted.
[CmdletBinding()]
param([string]$Game='C:\Games\Cyberpunk 2077',[switch]$DryRun)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$project=Join-Path $root '..\Projects\CyberpunkRendererBenchmark'
$selection=Join-Path $project 'cp77_additional_texture_selection.json'
if(-not(Test-Path $selection)){throw "No texture selection. Run tools/expand_cp77_material_textures.py --plan"}
$names=@((Get-Content $selection -Raw|ConvertFrom-Json).selected | ForEach-Object{[IO.Path]::GetFileName($_)}|Sort-Object -Unique)
if($names.Count -lt 1){throw 'Empty original texture selection'}
$regex='(?i)(?:^|[\\/])(?:'+(($names|ForEach-Object{[regex]::Escape($_)})-join '|')+')$'
$cli=Join-Path $root 'out\tools\WolvenKit.Console-10.0.0-beta.1\WolvenKit.CLI.exe'
$env:DOTNET_ROOT=Join-Path $root 'out\tools\dotnet'
$env:DOTNET_ROOT_X64=$env:DOTNET_ROOT
$raw=Join-Path $project 'cp77_additional_textures_raw'
$png=Join-Path $project 'cp77_additional_textures_png'
Write-Output ("Selected source XBM basenames: "+$names.Count)
if($DryRun){Write-Output "DRY RUN: no files changed";return}
New-Item -ItemType Directory -Force $raw,$png|Out-Null
foreach($archive in @(
 'basegame_1_engine.archive','basegame_3_nightcity.archive',
 'basegame_4_gamedata.archive','basegame_4_appearance.archive')) {
  $p=Join-Path $Game ('archive\pc\content\'+$archive)
  if(-not(Test-Path $p)){continue}
  & $cli unbundle -p $p -o $raw -r $regex -v Quiet
  if($LASTEXITCODE -ne 0){throw "WolvenKit failed extracting $archive ($LASTEXITCODE)"}
}
$files=@(Get-ChildItem $raw -Recurse -Filter '*.xbm' -File)
if($files.Count -eq 0){throw 'No original XBM resources found in the game archives'}
Write-Output ("Source XBM extracted: "+$files.Count)
& $cli export $raw -o $png -gp $Game --uext png -v Quiet
if($LASTEXITCODE -ne 0){throw "XBM export error ($LASTEXITCODE)"}
$pngfiles=@(Get-ChildItem $png -Recurse -Filter '*.png' -File)
if($pngfiles.Count -eq 0){throw 'No XBM exported as PNG'}
Write-Output ("Source PNG exported: "+$pngfiles.Count)
