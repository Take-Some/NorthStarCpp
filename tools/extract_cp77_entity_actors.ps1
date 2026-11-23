# Read-only export of source REDengine entity templates placed in benchmark streaming sectors.
[CmdletBinding()]
param([string]$Game='C:\Games\Cyberpunk 2077',[switch]$DryRun)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$project=Join-Path $root '..\Projects\CyberpunkRendererBenchmark'
$selection=Join-Path $project 'cp77_entity_template_selection.json'
if(-not(Test-Path $selection)){throw "Missing scan: cp77_entity_template_selection.json"}
$refs=@((Get-Content $selection -Raw|ConvertFrom-Json).selected)
$names=@($refs|ForEach-Object{[IO.Path]::GetFileName($_)}|Sort-Object -Unique)
$regex='(?i)(?:^|[\\/])(?:'+(($names|ForEach-Object{[regex]::Escape($_)})-join '|')+')$'
$dest=Join-Path $project 'cp77_entity_templates_raw'
$cli=Join-Path $root 'out\tools\WolvenKit.Console-10.0.0-beta.1\WolvenKit.CLI.exe'
$env:DOTNET_ROOT=Join-Path $root 'out\tools\dotnet'
$env:DOTNET_ROOT_X64=$env:DOTNET_ROOT
Write-Output ('Source entity templates selected: '+$refs.Count)
if($DryRun){Write-Output 'DRY RUN';return}
New-Item -ItemType Directory -Force -Path $dest|Out-Null
foreach($a in @('basegame_1_engine.archive','basegame_3_nightcity.archive','basegame_4_gamedata.archive','basegame_4_appearance.archive')){
 $archive=Join-Path $Game ('archive\pc\content\'+$a)
 if(-not(Test-Path $archive)){continue}
 & $cli unbundle -p $archive -o $dest -r $regex -v Quiet
 if($LASTEXITCODE -ne 0){Write-Warning ("Unbundle $a returned "+$LASTEXITCODE)}
}
Write-Output ('Original ENT binaries: '+@(Get-ChildItem $dest -Recurse -Filter '*.ent' -File).Count)
& $cli convert s $dest -r '\.ent$' -v Quiet
if($LASTEXITCODE -ne 0){Write-Warning ("ENT decode returned "+$LASTEXITCODE)}
Write-Output ('Decoded ENT JSON: '+@(Get-ChildItem $dest -Recurse -Filter '*.ent.json' -File).Count)
