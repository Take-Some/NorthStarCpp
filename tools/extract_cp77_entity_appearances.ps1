# Resolve RED4 appearance .app dependencies of benchmark actor .ent templates.
# Read-only game asset extraction. Output remains local and is not distributable.
[CmdletBinding()]
param([string]$Game='C:\Games\Cyberpunk 2077',[switch]$DryRun)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$project=Join-Path $root '..\Projects\CyberpunkRendererBenchmark'
$selection=Join-Path $project 'cp77_entity_appearance_selection.json'
$refs=@((Get-Content $selection -Raw|ConvertFrom-Json).selected)
$names=@($refs|ForEach-Object{[IO.Path]::GetFileName($_)}|Sort-Object -Unique)
$regex='(?i)(?:^|[\\/])(?:'+(($names|ForEach-Object{[regex]::Escape($_)})-join '|')+')$'
$dest=Join-Path $project 'cp77_entity_appearances_raw'
$cli=Join-Path $root 'out\tools\WolvenKit.Console-10.0.0-beta.1\WolvenKit.CLI.exe'
$env:DOTNET_ROOT=Join-Path $root 'out\tools\dotnet'
$env:DOTNET_ROOT_X64=$env:DOTNET_ROOT
Write-Output ('Original APP dependencies requested: '+$refs.Count)
if($DryRun){return}
New-Item -ItemType Directory -Force -Path $dest|Out-Null
foreach($a in @('basegame_1_engine.archive','basegame_3_nightcity.archive','basegame_4_gamedata.archive','basegame_4_appearance.archive')){
 $src=Join-Path $Game ('archive\pc\content\'+$a)
 if(-not(Test-Path $src)){continue}
 & $cli unbundle -p $src -o $dest -r $regex -v Quiet
 if($LASTEXITCODE -ne 0){Write-Warning "Nonzero extractor exit $a"}
}
Write-Output ('APP binaries: '+@(Get-ChildItem $dest -Recurse -Filter '*.app' -File).Count)
& $cli convert s $dest -r '\.app$' -v Quiet
if($LASTEXITCODE -ne 0){Write-Warning "APP decode returned $LASTEXITCODE"}
Write-Output ('APP JSON: '+@(Get-ChildItem $dest -Recurse -Filter '*.app.json' -File).Count)
