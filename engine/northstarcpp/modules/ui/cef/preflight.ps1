param([string]$CefRoot = $env:NORTHSTARCPP_CEF_ROOT)
$gcc = Get-Command g++.exe -ErrorAction SilentlyContinue
$checks = [ordered]@{
    gnu_gcc = [bool]$gcc
    cef_capi_headers = [bool]($CefRoot -and (Test-Path (Join-Path $CefRoot 'include/capi/cef_app_capi.h')))
    cef_runtime_dll = [bool]($CefRoot -and (Test-Path (Join-Path $CefRoot 'Release/libcef.dll')))
    cef_resources = [bool]($CefRoot -and (Test-Path (Join-Path $CefRoot 'Resources')))
}
$ready = -not ($checks.Values -contains $false)
# These release gates are independent of developer-build availability.
$sandboxHelper = [bool]($CefRoot -and
  (Test-Path (Join-Path $CefRoot 'Release/cef_sandbox.lib')))
[ordered]@{
  ready_for_build = $ready
  ready_for_production = $false
  compiler = $(if($gcc){$gcc.Source}else{'not found'})
  cef_root = $CefRoot
  checks = $checks
  acceptance = [ordered]@{
    multiple_concurrent_contexts = $true
    unicode_commit_smoke = $true
    native_windows_ime_full = $false
    sandbox_helper_present = $sandboxHelper
    sandbox_deployment_ready = $false
    d3d12_vulkan_gpu_zero_copy_ready = $false
    full_player_gpu_acceptance = $false
  }
} | ConvertTo-Json -Depth 5
if(-not $ready){exit 2}
exit 0
