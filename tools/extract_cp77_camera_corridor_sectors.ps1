# Extend the Cyberpunk built-in benchmark area along its original camera flight.
# Source game archives are read-only; extracted assets remain private to project.
[CmdletBinding()]
param([string]$Game='C:\Games\Cyberpunk 2077',[switch]$DryRun)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$project=Join-Path $root '..\Projects\CyberpunkRendererBenchmark'
$target=Join-Path $project 'benchmark_elcoyote_sectors'
$cli=Join-Path $root 'out\tools\WolvenKit.Console-10.0.0-beta.1\WolvenKit.CLI.exe'
$env:DOTNET_ROOT=Join-Path $root 'out\tools\dotnet'
$env:DOTNET_ROOT_X64=$env:DOTNET_ROOT
$names=@()
foreach($x in (-21..-18)){
 foreach($y in (-14..-12)){
  $names+=('exterior_'+$x+'_'+$y+'_0_0.streamingsector')
 }
}
$regex='(?i)(?:^|[\\/])(?:'+(($names |ForEach-Object{[regex]::Escape($_)})-join '|')+')$'
Write-Output ('Requested camera-corridor sectors: '+$names.Count)
if($DryRun){$names|ForEach-Object {Write-Output $_};return}
New-Item -Path $target -ItemType Directory -Force |Out-Null
foreach($archive in @('basegame_3_nightcity.archive','basegame_4_gamedata.archive')){
 $file=Join-Path $Game ('archive\pc\content\'+$archive)
 if(-not(Test-Path $file)){continue}
 & $cli unbundle -p $file -o $target -r $regex -v Quiet
 if($LASTEXITCODE -ne 0){throw "WolvenKit sector extract failed for $archive"}
}
& $cli convert s $target -r '\.streamingsector$' -v Quiet
if($LASTEXITCODE -ne 0){throw 'WolvenKit RED4 sector JSON conversion failed'}
$present=@(Get-ChildItem $target -Recurse -Filter '*.streamingsector.json')
$found=@($present| Where-Object { $names -contains ($_.Name -replace '\.json$','') })
Write-Output ('Total sector JSON files: '+$present.Count)
Write-Output ('Camera corridor sector JSONs: '+$found.Count)
if($found.Count -lt 8){throw "Too few corridor sectors extracted"}
