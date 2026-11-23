# NorthStarCpp Material Editor UI / native GPU smoke verification.
# Uses the exact existing CMake-generated GCC compile/link commands.
# The custom path deliberately does NOT publish shared NSP, whose separate
# YMAT registry identity migration can currently block normal CMake builds.
param([switch]$RunGpu)
$ErrorActionPreference='Stop'
$project=(Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$build=Join-Path $project 'out/build'
$qa=Join-Path $project 'out/qa/material_editor_ue_style'
New-Item -ItemType Directory -Force -Path $qa|Out-Null
$log=Join-Path $qa 'visual_qa_build.log'
"Material Editor Qt visual QA; generated CMake GCC commands" | Set-Content -Path $log

function Invoke-Generated {
    param([string]$Target,[string]$Needle,[bool]$Compile)
    $commands=@(& ninja -C $build -t commands $Target)
    if($LASTEXITCODE -ne 0){throw "ninja -t commands failed for $Target"}
    if($Compile) {
        $line=@($commands|Where-Object{
            $_.Contains($Needle) -and $_.Contains(' -c ')})[-1]
    } else {
        $line=@($commands|Where-Object{
            $_.Contains($Needle) -and !$_.Contains(' -c ')})[-1]
    }
    if([string]::IsNullOrWhiteSpace($line)){throw "No generated command for $Needle"}
    if($Target -eq 'northstarcpp_editor_qt.exe' -and !$Compile) {
        # Never overwrite a potentially running Editor during QA.
        $alternate=(Join-Path $build 'northstarcpp_editor_qt_ue_visual_qa.exe').Replace('\','/')
        $needle=' -o northstarcpp_editor_qt.exe '
        if(!$line.Contains($needle)){throw 'Generated editor link output not found'}
        $line=$line.Replace($needle,' -o '+$alternate+' ')
    }
    Write-Output "Executing generated $Needle"
    Push-Location $build
    try {
        if($Compile){& cmd.exe /S /C $line 2>&1 |
            ForEach-Object{$_.ToString()}|Tee-Object -FilePath $log -Append|Out-Null}
        else {Invoke-Expression $line 2>&1 |
            ForEach-Object{$_.ToString()}|Tee-Object -FilePath $log -Append|Out-Null}
        $code=$LASTEXITCODE
    } finally { Pop-Location }
    if($code -ne 0) {
        Get-Content $log|Select-Object -Last 22
        throw "GCC command failed ($code): $Needle"
    }
    Write-Output "PASS: $Needle"
}

Invoke-Generated 'lib/libnorthstarcpp_content_browser_qt.a' 'qt_material_graph_editor.cpp.obj' $true
Invoke-Generated 'northstarcpp_qt_material_graph_workflow_smoke.exe' 'qt_material_graph_workflow_smoke.cpp.obj' $true
Invoke-Generated 'northstarcpp_material_function_gpu_smoke.exe' 'qt_material_gpu_preview.cpp.obj' $true
Invoke-Generated 'northstarcpp_material_function_gpu_smoke.exe' 'qt_material_function_smoke.cpp.obj' $true
Invoke-Generated 'northstarcpp_editor_qt.exe' 'qt_material_gpu_preview.cpp.obj' $true
Invoke-Generated 'northstarcpp_editor_qt.exe' 'qt_material_function_smoke.cpp.obj' $true
Invoke-Generated 'northstarcpp_editor_qt.exe' 'qt_editor_main.cpp.obj' $true

Invoke-Generated 'lib/libnorthstarcpp_content_browser_qt.a' 'ar.exe qc lib\libnorthstarcpp_content_browser_qt.a' $false
Invoke-Generated 'northstarcpp_qt_material_graph_workflow_smoke.exe' 'northstarcpp_qt_material_graph_workflow_smoke.exe -Wl,' $false
Invoke-Generated 'northstarcpp_material_function_gpu_smoke.exe' 'northstarcpp_material_function_gpu_smoke.exe -Wl,' $false
Invoke-Generated 'northstarcpp_editor_qt.exe' 'northstarcpp_editor_qt.exe -Wl,' $false

if($RunGpu) {
    $env:NORTHSTAR_MATERIAL_GRAPH_QA_CAPTURE_DIR=$qa
    $env:NORTHSTAR_MATERIAL_QA_CAPTURE_DIR=$qa
    foreach($provider in @('d3d12','vulkan')) {
        $env:NORTHSTARCPP_RENDER_PROVIDER=$provider
        Write-Output "GPU provider: $provider"
        & ctest --test-dir $build --output-on-failure -R '^northstarcpp_qt_material_function_gpu$'
        if($LASTEXITCODE -ne 0){throw "$provider GPU material preview failed"}
    }
    Remove-Item Env:NORTHSTARCPP_RENDER_PROVIDER -ErrorAction SilentlyContinue
    & ctest --test-dir $build --output-on-failure -R '^northstarcpp_(qt_material_graph_workflow|qt_material_graph_authoring|material_graph_typed|material_graph_hlsl)$'
    if($LASTEXITCODE -ne 0){throw 'Graph authoring/regression CTest failed'}
}
Write-Output "Material Editor visual QA: PASS (no clean shared NSP production package attempted)"
