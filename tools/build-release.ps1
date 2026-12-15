# Reproducible Windows release build of EdgeViewer.wlx / EdgeViewer.wlx64.
# See docs/reproducible-builds.md for what is pinned and how to compare.
#
#   powershell -ExecutionPolicy Bypass -File tools\build-release.ps1 [-VsPath C:\BuildTools] [-VcpkgRoot C:\vcpkg]
#
# The toolchain versions below are those of the pinned VS 2022 Build Tools
# installer (.github/workflows/release.yml); a different toolchain still
# builds, but with a warning, because its binaries will differ.
[CmdletBinding()]
param(
    [string]$VsPath = "",
    [string]$VcpkgRoot = $env:VCPKG_ROOT,
    [string]$Out = "dist"
)
$ErrorActionPreference = "Stop"
Set-StrictMode -Version Latest

$ExpectedVs = "17.14.47"             # Visual Studio 2022 Build Tools
$ExpectedSdk = "10.0.26100.0"        # Windows SDK
$VcpkgCommit = "e9c53cd6c198a5c16c2e249ae67f5a73aab84b17"   # = vcpkg.json builtin-baseline

$Root = Split-Path -Parent $PSScriptRoot
Set-Location $Root

if (-not $VsPath) {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $VsPath = & $vswhere -products * -version "[17.0,18.0)" -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -latest -property installationPath
    if (-not $VsPath) { throw "Visual Studio 2022 with the C++ tools was not found (see .vsconfig)." }
}
$vsVersion = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -path $VsPath -property catalog_productDisplayVersion
if ($vsVersion -ne $ExpectedVs) { Write-Warning "Visual Studio $vsVersion, the release uses ${ExpectedVs}; the binaries will differ." }

if (-not $VcpkgRoot -or -not (Test-Path "$VcpkgRoot\.vcpkg-root")) { throw "Set -VcpkgRoot (or VCPKG_ROOT) to a vcpkg clone at $VcpkgCommit." }
$vcpkgHead = (git -C $VcpkgRoot rev-parse HEAD).Trim()
if ($vcpkgHead -ne $VcpkgCommit) { Write-Warning "vcpkg is at $vcpkgHead, the release uses $VcpkgCommit." }

# Dependencies are built from source on every release build: no binary
# cache from another machine or toolchain can end up in the plugin.
$env:VCPKG_ROOT = $VcpkgRoot
$env:VCPKG_BINARY_SOURCES = "clear"
$env:VCPKG_DISABLE_METRICS = "1"

function Enter-DevShell([string]$arch) {
    $vars = cmd /c "`"$VsPath\Common7\Tools\VsDevCmd.bat`" -no_logo -arch=$arch -host_arch=x64 && set"
    if ($LASTEXITCODE -ne 0) { throw "VsDevCmd failed for $arch" }
    foreach ($line in $vars) { if ($line -match '^([^=]+)=(.*)$') { Set-Item "env:$($Matches[1])" $Matches[2] } }
}

$info = @("source $(git rev-parse HEAD)", "visual-studio $vsVersion", "vcpkg $vcpkgHead")
foreach ($p in @(@{Arch="x86"; Platform="Win32"}, @{Arch="amd64"; Platform="x64"})) {
    Enter-DevShell $p.Arch
    if ($env:WindowsSDKVersion.TrimEnd('\') -ne $ExpectedSdk) { Write-Warning "Windows SDK $env:WindowsSDKVersion, the release uses $ExpectedSdk." }
    $info += "$($p.Platform) msvc $env:VCToolsVersion sdk $($env:WindowsSDKVersion.TrimEnd('\'))"
    # vcpkg's MSBuild integration is imported explicitly from the pinned
    # clone, not from a user-wide "vcpkg integrate install".
    msbuild EdgeViewer.sln /nologo /m /t:Rebuild `
        "/p:Configuration=Release;Platform=$($p.Platform);WindowsTargetPlatformVersion=$ExpectedSdk" `
        "/p:ForceImportBeforeCppProps=$VcpkgRoot\scripts\buildsystems\msbuild\vcpkg.props" `
        "/p:ForceImportAfterCppTargets=$VcpkgRoot\scripts\buildsystems\msbuild\vcpkg.targets"
    if ($LASTEXITCODE -ne 0) { throw "msbuild failed for $($p.Platform)" }
    & "winbuild\EdgeViewer.Tests_$($p.Platform)_Release\EdgeViewer.Tests.exe"
    if ($LASTEXITCODE -ne 0) { throw "tests failed for $($p.Platform)" }
}

New-Item -ItemType Directory -Force -Path $Out | Out-Null
$info | Set-Content -Encoding ascii "$Out\buildinfo.txt"
# CI checks out the tag alone (no history to describe): use its name.
$tag = if ($env:GITHUB_REF_NAME) { $env:GITHUB_REF_NAME } else { (git describe --tags --always).Trim() }
python tools\make_release_zip.py --out "$Out\wlx-edge-viewer-$tag-Windows.zip" `
    --git Resources/assets=assets `
    --git Resources/pluginst.inf=pluginst.inf `
    --git Resources/edgeviewer.ini=edgeviewer.ini.sample `
    --file winbuild/EdgeViewer_Win32_Release/EdgeViewer-Win32.dll=EdgeViewer.wlx `
    --file winbuild/EdgeViewer_x64_Release/EdgeViewer-x64.dll=EdgeViewer.wlx64
if ($LASTEXITCODE -ne 0) { throw "packaging failed" }
Get-Content "$Out\buildinfo.txt"
