# Extract RED4 multilayer definition metadata from user's installed game.
[CmdletBinding()]
param(
 [ValidateSet('setups','templates')][string]$Stage='setups',
 [string]$Game='C:\Games\Cyberpunk 2077',
 [switch]$DryRun
)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$proj=Join-Path $root '..\Projects\CyberpunkRendererBenchmark'
$name=if($Stage -eq 'setups'){'cp77_mlsetup_selection.json'}else{'cp77_mltemplate_selection.json'}
$manifest=Join-Path $proj $name
if(-not(Test-Path $manifest)){throw "Selection not found: $manifest"}
$values=@((Get-Content $manifest -Raw|ConvertFrom-Json).selected)
if($values.Count -lt 1){throw "No resources selected"}
$regex='(?i)(?:^|[\\/])(?:'+((@($values|ForEach-Object{[IO.Path]::GetFileName($_)}|Sort-Object -Unique)|ForEach-Object{[regex]::Escape($_)})-join '|')+')$'
$dest=Join-Path $proj 'cp77_multilayer_raw'
$cli=Join-Path $root 'out\tools\WolvenKit.Console-10.0.0-beta.1\WolvenKit.CLI.exe'
$env:DOTNET_ROOT=Join-Path $root 'out\tools\dotnet'
$env:DOTNET_ROOT_X64=$env:DOTNET_ROOT
Write-Output ("[$Stage] selected: "+$values.Count)
if($DryRun){return}
New-Item -ItemType Directory -Force -Path $dest|Out-Null
foreach($archive in @(
 'basegame_1_engine.archive','basegame_3_nightcity.archive',
 'basegame_4_gamedata.archive','basegame_4_appearance.archive')){
 $src=Join-Path $Game ('archive\pc\content\'+$archive)
 if(-not(Test-Path $src)){continue}
 & $cli unbundle -p $src -o $dest -r $regex -v Quiet
 if($LASTEXITCODE -ne 0){throw "Unbundle failed for $archive"}
}
$ext=if($Stage -eq 'setups'){'mlsetup'}else{'mltemplate'}
& $cli convert s $dest -r ('\.'+$ext+'$') -v Quiet
if($LASTEXITCODE -ne 0){throw "RED4 convert failed"}
$count=@(Get-ChildItem $dest -Recurse -File -Filter ('*.'+$ext+'.json')).Count
Write-Output ("[$Stage] JSON files: "+$count)
if($count -lt 1){throw "No RED4 resources decoded"}
