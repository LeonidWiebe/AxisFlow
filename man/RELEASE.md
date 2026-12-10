# Releasing AxisFlow

AxisFlow is a **compiled C++ workbench** (`AxisFlow.pyd`). That shapes how it can
be distributed.

## Why not the Addon Manager (auto-install)

FreeCAD's Addon Manager installs external addons by cloning their git repo into
the `Mod` folder — it does **not** compile anything. Per the FreeCAD wiki,
*external workbenches distributed via the Addon Manager must be Python-only*. For
a C++ workbench the documented options are:

1. **host precompiled binaries yourself** (per OS / FreeCAD version), or
2. get the code merged into the FreeCAD source tree (LGPL2+, forum review).

For an alpha, option 1 is the way: publish prebuilt ZIPs on **GitHub Releases**.

## The ABI rule (read this first)

A `.pyd` only loads in a FreeCAD build whose **Python + Qt + Coin ABI matches**
the one it was compiled against. A binary built in your pixi/conda-forge
environment may fail to load in the official freecad.org installer build, and
vice-versa. Therefore:

- Build the release against the **same FreeCAD distribution your users run**
  (state exactly which one), and
- **test the ZIP on a clean install** of that FreeCAD before publishing.

Name releases accordingly, e.g. `AxisFlow-0.3.0-win64-FC26.3.zip`.

## Cutting a Windows release

Build and test AxisFlow against the target FreeCAD SDK. AxisFlow 0.3.0 uses
official FreeCAD 26.3 (build 20261203), Windows x64, and Python 3.13.
Use the official application to verify runtime compatibility.
[Windows build instructions](BUILD_WINDOWS.md) · [Test instructions](TESTING.md)

Run staging once with the hash of the tested module. The default binary path
is `build\fc263-release\bin\RelWithDebInfo\AxisFlow.pyd`. Set `AXISFLOW_PYD`
to select a specific file, or set `AXISFLOW_BUILD_DIR` and `CONFIG` to select
a build tree and configuration.

```bat
set "AXISFLOW_PYD_SHA256=REPLACE_WITH_TESTED_SHA256"
stage_dist.bat
make_release.bat
build_installer.bat
```

Staging records the SHA-256 of every payload file. The ZIP and NSIS build
verify that manifest and consume the same tree. The outputs in `dist` are
`AxisFlow-0.3.0-win64-FC26.3.zip` and
`AxisFlow-0.3.0-win64-FC26.3-setup.exe`. The stage's `manifest.json` is next to
its `AxisFlow` folder. Each package includes the workbench, resources,
translations and documentation.

After running the package checks, write the SHA-256 file from the repository
root in PowerShell. The module entry uses its path inside the ZIP.

```powershell
$name = 'AxisFlow-0.3.0-win64-FC26.3'
$files = [ordered]@{
    'AxisFlow/AxisFlow.pyd' = "dist/$name-stage/AxisFlow/AxisFlow.pyd"
    "$name.zip" = "dist/$name.zip"
    "$name-setup.exe" = "dist/$name-setup.exe"
}
$files.GetEnumerator() | ForEach-Object {
    $hash = (Get-FileHash -LiteralPath $_.Value -Algorithm SHA256).Hash
    "{0}  {1}" -f $hash.ToLowerInvariant(), $_.Key
} | Set-Content -LiteralPath "dist/$name-SHA256SUMS.txt" -Encoding ascii
```

`build_installer.bat` checks PATH and the standard NSIS install locations.
Set `MAKENSIS` to select a different compiler. NSIS uses the artwork in
`installer\assets` when present.

For a new release, update the version in `package.xml`, `CMakeLists.txt`,
`installer/AxisFlow.nsi`, the README and the changelog. When changing the
target FreeCAD, also update the package metadata, archive name and installer
profile. Test the ZIP and installer on a clean target FreeCAD and alongside
the previous version. Tag the tested source as `v0.3.0`, create a GitHub
release for the tag, and attach the ZIP, NSIS installer and
`AxisFlow-0.3.0-win64-FC26.3-SHA256SUMS.txt`. Verify the uploaded files
against the local hashes before publishing.

## Installing the Windows binary

Use the NSIS installer or extract the ZIP so the `AxisFlow` folder lands in
`%APPDATA%\FreeCAD\v26-3\Mod`, creating the directory if needed. The
installer records its own per-user uninstall entry. For a dedicated custom
FreeCAD 26.3 profile, use its `Mod\AxisFlow` folder. Check the active data
directory with `App.getUserAppDataDir()` in FreeCAD's Python console.
Restart FreeCAD 26.3 and select AxisFlow.

Keep FreeCAD 1.1 and AxisFlow 0.2.1 in the 1.1 profile.

## Optional distribution niceties

- **Addon Manager custom repository**: users can add your repo URL under
  *Tools → Addon Manager → gear → Custom repositories*. This still won't compile
  C++, but if you **commit a prebuilt `AxisFlow.pyd`** (for one platform/ABI)
  into the repo alongside the `.py`/`Resources`, matching users get a one-click
  install. It only works for that one platform/ABI, so keep the ZIP as the main
  channel.
- **Linux (prebuilt tarball + one-liner)**: `stage_dist.sh` builds the module and
  packages `AxisFlow-1_1-linux-<arch>-FC1.1.tar.gz` plus `SHA256SUMS.txt`. Upload
  both to the GitHub Release (tag `v<version>`). Users install with one command,
  `curl -fsSL …/install.sh | bash`, which detects their FreeCAD, **refuses** to
  install on a non-1.1.x FreeCAD (unless `--force`), verifies the checksum and
  drops the workbench into their Mod folder. The tarball asset name is stable (no
  app version) so `install.sh` can fetch it from the *latest* release; the version
  lives in the tag and in `package.xml`.
  Prerequisite: the current `CMakeLists.txt` is Windows-only — it must be made
  cross-platform (find FreeCAD/Qt/Coin, emit a prefix-less `AxisFlow.so`) before
  `stage_dist.sh` can build the Linux binary. Flatpak/Snap FreeCAD are out of
  scope for a prebuilt (their `.so` must be built inside their SDK/runtime).
