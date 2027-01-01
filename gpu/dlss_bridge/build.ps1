# Builds ps4rt_dlss.dll (MSVC x64) and copies it with NVIDIA's nvngx_dlss.dll and nvngx_dlssg.dll into -Out.
# Both go next to ps4rt.exe. Neither is part of this repository: nvngx_dlss.dll is NVIDIA's,
# under the licence in the SDK (LICENSE.txt).
#   -Sdk            checkout of https://github.com/NVIDIA/DLSS
#   -VulkanInclude  directory holding vulkan/vulkan.h
param(
    [string]$Sdk = "$PSScriptRoot\..\..\out\dlss-sdk",
    [string]$VulkanInclude = 'C:\msys64\clang64\include',
    [string]$Out = "$PSScriptRoot\..\..\out\dlss"
)
$ErrorActionPreference = 'Stop'
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'Visual Studio C++ build tools not found' }
New-Item -ItemType Directory -Force $Out | Out-Null
$Out = (Resolve-Path $Out).Path
$Sdk = (Resolve-Path $Sdk).Path
# Only the Vulkan headers: the MinGW C headers beside them do not work with MSVC.
$inc = Join-Path $Out 'include'
New-Item -ItemType Directory -Force $inc | Out-Null
foreach ($d in 'vulkan', 'vk_video') {
    Copy-Item -Recurse -Force (Join-Path $VulkanInclude $d) $inc
}
$lib = "$Sdk\lib\Windows_x86_64"
$bat = Join-Path $Out 'build.bat'
@"
@call "$vs\VC\Auxiliary\Build\vcvars64.bat" >nul
@cl /nologo /std:c++20 /O2 /MT /EHsc /W3 /LD /DWIN32_LEAN_AND_MEAN /DNOMINMAX /I"$inc" /I"$Sdk\include" /Fo"$Out\\" "$PSScriptRoot\ps4rt_dlss_bridge.cpp" /link /OUT:"$Out\ps4rt_dlss.dll" /IMPLIB:"$Out\ps4rt_dlss.lib" "$lib\x64\nvsdk_ngx_s.lib" advapi32.lib user32.lib shell32.lib
"@ | Out-File -Encoding ascii $bat
& cmd /c $bat
if ($LASTEXITCODE) { throw 'build failed' }
Copy-Item -Force "$lib\rel\nvngx_dlss.dll", "$lib\rel\nvngx_dlssg.dll" $Out
Get-Item "$Out\ps4rt_dlss.dll", "$Out\nvngx_dlss.dll", "$Out\nvngx_dlssg.dll" | Select-Object Name, Length
