# Read-only extraction of the exact full RED4 .mltemplate/.mlmask dependency
# graph required by the user's original benchmark scene.
[CmdletBinding()]
param([string]$Game='C:\Games\Cyberpunk 2077',
      [ValidateSet('all','templates','masks')][string]$Stage='all',
      [switch]$DryRun)
$ErrorActionPreference='Stop'
$repo=Split-Path $PSScriptRoot -Parent
$project=Join-Path $repo '..\Projects\CyberpunkRendererBenchmark'
$graph=Get-Content (Join-Path $project 'cp77_full_multilayer_selection.json') -Raw | ConvertFrom-Json
$cli=Join-Path $repo 'out\tools\WolvenKit.Console-10.0.0-beta.1\WolvenKit.CLI.exe'
$env:DOTNET_ROOT=Join-Path $repo 'out\tools\dotnet'
$env:DOTNET_ROOT_X64=$env:DOTNET_ROOT
$archives=@('basegame_1_engine.archive','basegame_3_nightcity.archive',
            'basegame_4_gamedata.archive','basegame_4_appearance.archive')
foreach($kind in @('templates','masks')){
 if($Stage -ne 'all' -and $Stage -ne $kind){continue}
 $refs=@(if($kind -eq 'templates'){$graph.selected_templates}else{$graph.selected_masks})
 $names=@($refs|ForEach-Object{[IO.Path]::GetFileName($_)}|Sort-Object -Unique)
 $regex='(?i)(?:^|[\\/])(?:'+(($names|ForEach-Object{[regex]::Escape($_)})-join '|')+')$'
 $dir=Join-Path $project ('cp77_full_'+$kind+'_raw')
 New-Item -ItemType Directory -Force -Path $dir|Out-Null
 Write-Output ("[$kind] selection="+$refs.Count+" regex_size="+$regex.Length)
 if($DryRun){continue}
 foreach($a in $archives){
    $archive=Join-Path $Game ('archive\pc\content\'+$a)
    if(-not(Test-Path $archive)){continue}
    & $cli unbundle -p $archive -o $dir -r $regex -v Quiet
    if($LASTEXITCODE -ne 0){throw "Source archive failed: $a"}
 }
 $extension=if($kind -eq 'templates'){'mltemplate'}else{'mlmask'}
 Write-Output ("[$kind] extracted="+@(Get-ChildItem $dir -Recurse -File -Filter ('*.'+$extension)).Count)
 if($kind -eq 'templates'){
    & $cli convert s $dir -r '\.mltemplate$' -v Quiet
    if($LASTEXITCODE -ne 0){throw "MLTemplate conversion failed"}
    Write-Output ("[$kind] json="+@(Get-ChildItem $dir -Recurse -File -Filter '*.mltemplate.json').Count)
 }else{
    $output=Join-Path $project 'cp77_full_masks_export'
    New-Item -ItemType Directory -Force -Path $output|Out-Null
    & $cli export $dir -o $output -gp $Game --uext png -v Quiet
    if($LASTEXITCODE -ne 0){throw "Original MLMask to PNG export failed"}
    Write-Output ("[$kind] png="+@(Get-ChildItem $output -Recurse -File -Filter '*.png').Count)
    Write-Output ("[$kind] masklists="+@(Get-ChildItem $output -Recurse -File -Filter '*.masklist').Count)
 }
}
