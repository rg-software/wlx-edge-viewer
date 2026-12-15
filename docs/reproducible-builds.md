# Reproducible builds

A release of EdgeViewer for Windows can be rebuilt by anyone from the
tagged source, and the rebuilt `EdgeViewer.wlx` / `EdgeViewer.wlx64` and
release ZIP are meant to be byte-for-byte identical to the published
ones. That makes it possible to check that a release contains exactly
the public source and nothing else.

## What is pinned

| Input | Pinned by | Where |
|---|---|---|
| Compiler, linker, STL, ATL | Visual Studio 2022 Build Tools 17.14.47, fixed-version bootstrapper and its SHA-256; components in `.vsconfig` | `.github/workflows/release.yml`, `tools/build-release.ps1` |
| Windows SDK | 10.0.26100.0 (`WindowsTargetPlatformVersion` passed to MSBuild) | `tools/build-release.ps1` |
| wil, WebView2 SDK, mINI, Catch2 | vcpkg `builtin-baseline` commit; every port pins its source archive by SHA-512 | `vcpkg.json` |
| vcpkg tool | release 2025-01-29, `vcpkg.exe` SHA-256 | `.github/workflows/release.yml` |
| GitHub Actions | full commit SHAs | `.github/workflows/release.yml` |
| aqtinstall (Linux Qt 6.8 job) | every wheel by SHA-256 | `tools/aqtinstall-requirements.txt` |
| JavaScript libraries | committed under `Resources/assets/` | the repository |

## What makes the output deterministic

- Compiler: `/Brepro /experimental:deterministic` (no timestamps, an
  error on `__DATE__`/`__TIME__`), and `/pathmap:` so the checkout
  location does not end up in the binary (Release configurations of
  `EdgeViewer/EdgeViewer.vcxproj`).
- Linker: `/Brepro` (the PE timestamp becomes a content hash) and
  `/PDBALTPATH:%_PDB%` (only the PDB file name, not its path).
- vcpkg runs with `VCPKG_BINARY_SOURCES=clear`: dependencies are built
  from source by the pinned toolchain, never taken from a cache.
- Sources are checked out with `core.autocrlf=false`: raw string literals
  would otherwise carry the checkout's line endings into the binary.
- `tools/make_release_zip.py` takes the files under version control from
  the git object store, gives every entry the commit time of `HEAD`,
  fixed attributes and a sorted position, and adds `sha256sums.txt` for
  the contents.
- `buildinfo.txt` next to the ZIP records the commit, Visual Studio,
  MSVC, SDK and vcpkg versions actually used.

## Rebuilding a release

On Windows 10/11 x64 with Git and Python 3:

```powershell
git config --global core.autocrlf false
git clone https://github.com/rg-software/wlx-edge-viewer
cd wlx-edge-viewer
git checkout vX.Y.Z

# Visual Studio 2022 Build Tools 17.14.47 (URL and SHA-256 in release.yml)
Invoke-WebRequest <VS_BOOTSTRAPPER_URL> -OutFile vs_BuildTools.exe
(Get-FileHash vs_BuildTools.exe).Hash   # must equal VS_BOOTSTRAPPER_SHA256
.\vs_BuildTools.exe --wait --norestart --installPath C:\BuildTools --config "$PWD\.vsconfig"

# vcpkg at the baseline, with the pinned tool
git clone https://github.com/microsoft/vcpkg C:\vcpkg
git -C C:\vcpkg checkout e9c53cd6c198a5c16c2e249ae67f5a73aab84b17
Invoke-WebRequest <VCPKG_TOOL_URL> -OutFile C:\vcpkg\vcpkg.exe
(Get-FileHash C:\vcpkg\vcpkg.exe).Hash  # must equal VCPKG_TOOL_SHA256

powershell -ExecutionPolicy Bypass -File tools\build-release.ps1 -VsPath C:\BuildTools -VcpkgRoot C:\vcpkg
```

Then compare `dist\*.zip` (or the `sha256sums.txt` inside it) with the
release's `SHA256SUMS`. If they differ, compare `buildinfo.txt` first:
a different toolchain or SDK version explains most differences.

## Limits

- The Linux binaries are built against the runner's apt packages (Qt
  6.4) or the Qt 6.8 binaries from the Qt mirror and are not bit-for-bit
  reproducible; their ZIP layout is.
- The pinned `vcpkg.exe` hash was recorded from the vcpkg-tool GitHub
  release when it was pinned; GitHub does not publish a digest for it.
- `BuildMakeSetup.bat` is the quick local build and is not pinned.
