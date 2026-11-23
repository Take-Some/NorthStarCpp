# NorthStarCpp development-only CEF demonstration launcher.
# Never enables unsandboxed Chromium for an untrusted page or production build.
[CmdletBinding()]
param(
    [switch]$Headless,
    [switch]$Html,
    [switch]$OpenCapture,
    [string]$RuntimeDirectory,
    [string]$EngineExecutable
)
$ErrorActionPreference = 'Stop'
$repository = (Resolve-Path (Join-Path $PSScriptRoot '../../../../..')).Path
if (-not $RuntimeDirectory) {
    $RuntimeDirectory = Join-Path $repository 'out/cef-gcc/cef_runtime'
}
$runtime = (Resolve-Path $RuntimeDirectory).Path
$provider = Join-Path $runtime 'ui_cef.dll'
$process = Join-Path $runtime 'northstarcpp_cef_subprocess.exe'
$demo = Join-Path $runtime 'northstarcpp_cef_demo.exe'
$cef = Join-Path $runtime 'libcef.dll'
foreach ($file in @($provider, $process, $demo, $cef)) {
    if (-not (Test-Path -LiteralPath $file -PathType Leaf)) {
        throw "Missing staged CEF runtime file: $file"
    }
}
$enginePath = if ($EngineExecutable) { (Resolve-Path -LiteralPath $EngineExecutable).Path } else { $null }
$oldAllow = $env:NORTHSTARCPP_CEF_ALLOW_UNSANDBOXED_PREVIEW
$oldProvider = $env:NORTHSTARCPP_UI_PROVIDER
$oldPlugin = $env:NORTHSTARCPP_UI_PLUGIN
Push-Location $runtime
try {
    # Explicit opt-in, scoped only to this launched development process.
    $env:NORTHSTARCPP_CEF_ALLOW_UNSANDBOXED_PREVIEW = '1'
    $env:NORTHSTARCPP_UI_PROVIDER = 'cef'
    $env:NORTHSTARCPP_UI_PLUGIN = $provider
    if ($enginePath) {
        & $enginePath
    } elseif ($Headless -and $Html) {
        & $demo --headless-html
    } elseif ($Headless) {
        & $demo --headless
    } elseif ($Html) {
        & $demo --html
    } else {
        & $demo
    }
    if ($LASTEXITCODE -ne 0) {
        throw "CEF demonstration exited with code $LASTEXITCODE"
    }
    if ($OpenCapture -and $Headless) {
        $capture = Join-Path $runtime $(if($Html){'northstar_cef_html_demo.bmp'}else{'northstar_cef_demo.bmp'})
        if (Test-Path -LiteralPath $capture) {
            Invoke-Item -LiteralPath $capture
        }
    }
} finally {
    Pop-Location
    $env:NORTHSTARCPP_CEF_ALLOW_UNSANDBOXED_PREVIEW = $oldAllow
    $env:NORTHSTARCPP_UI_PROVIDER = $oldProvider
    $env:NORTHSTARCPP_UI_PLUGIN = $oldPlugin
}
