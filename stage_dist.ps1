param(
    [ValidateSet('Stage', 'Zip', 'Installer')]
    [string]$Action = 'Stage',
    [string]$BuildDirectory = $env:AXISFLOW_BUILD_DIR,
    [string]$Configuration = $env:CONFIG,
    [string]$BinaryPath = $env:AXISFLOW_PYD,
    [string]$ExpectedSha256 = $env:AXISFLOW_PYD_SHA256
)

$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSHOME 'Modules\Microsoft.PowerShell.Utility')
$root = $PSScriptRoot
$version = ([xml](Get-Content -LiteralPath "$root\package.xml" -Raw)).package.version
$name = "AxisFlow-$version-win64-FC26.3"
$dist = Join-Path $root 'dist'
$stage = Join-Path $dist "$name-stage"
$payload = Join-Path $stage 'AxisFlow'
$manifest = Join-Path $stage 'manifest.json'
$uninstallList = Join-Path $stage 'uninstall.nsh'

function Get-PayloadManifest([string]$Directory) {
    Get-ChildItem -LiteralPath $Directory -Recurse -File -Force | Sort-Object FullName | ForEach-Object {
        [pscustomobject]@{
            path = $_.FullName.Substring($Directory.Length + 1).Replace('\', '/')
            sha256 = (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash
        }
    }
}

if ($Action -eq 'Stage') {
    if (-not $BuildDirectory) { $BuildDirectory = Join-Path $root 'build\fc263-release' }
    if (-not $Configuration) { $Configuration = 'RelWithDebInfo' }
    if (-not $BinaryPath) { $BinaryPath = Join-Path $BuildDirectory "bin\$Configuration\AxisFlow.pyd" }
    if ($ExpectedSha256 -notmatch '^[0-9a-f]{64}$') {
        throw 'Set AXISFLOW_PYD_SHA256 or pass -ExpectedSha256 with the tested module hash.'
    }
    $module = Get-Item -LiteralPath $BinaryPath
    if ((Get-FileHash -LiteralPath $module.FullName -Algorithm SHA256).Hash -ne $ExpectedSha256) {
        throw "AxisFlow.pyd has a different hash: $($module.FullName)"
    }
    New-Item -ItemType Directory -Force $dist | Out-Null
    $pending = Join-Path $dist "$name-stage-$([guid]::NewGuid().ToString('N'))"
    $previous = $null
    $pendingPayload = Join-Path $pending 'AxisFlow'
    New-Item -ItemType Directory -Force "$pendingPayload\translations" | Out-Null
    $files = @('InitGui.py','axisflow_snap.py','axisflow_demo.py','axisflow_settings.py',
               'axisflow_snapping.py','axisflow_transform.py','axisflow_extrude.py',
               'package.xml','hotkeys.ini','README.md','man\CHANGELOG.md','LICENSE')
    try {
        Copy-Item -LiteralPath $module.FullName -Destination "$pendingPayload\AxisFlow.pyd"
        $files | ForEach-Object { Copy-Item -LiteralPath (Join-Path $root $_) -Destination $pendingPayload }
        Copy-Item -LiteralPath "$root\Resources" -Destination $pendingPayload -Recurse
        Get-ChildItem -LiteralPath "$root\translations" -Filter '*.qm' -File | Copy-Item -Destination "$pendingPayload\translations"
        $entries = @(Get-PayloadManifest $pendingPayload)
        if (($entries | Where-Object path -eq 'AxisFlow.pyd').sha256 -ne $ExpectedSha256) {
            throw 'The staged AxisFlow.pyd does not match the tested module.'
        }
        ConvertTo-Json -InputObject $entries | Set-Content -LiteralPath "$pending\manifest.json" -Encoding UTF8
        $removeFiles = $entries | ForEach-Object { 'Delete "$INSTDIR\' + $_.path.Replace('/', '\') + '"' }
        $removeCaches = $entries | Where-Object path -Match '^[^/]+\.py$' | ForEach-Object {
            'Delete "$INSTDIR\__pycache__\' + [IO.Path]::GetFileNameWithoutExtension($_.path) + '.cpython-313*.pyc"'
        }
        $removeDirectories = Get-ChildItem -LiteralPath $pendingPayload -Directory -Recurse |
            Sort-Object { $_.FullName.Length } -Descending | ForEach-Object {
                'RMDir "$INSTDIR\' + $_.FullName.Substring($pendingPayload.Length + 1) + '"'
            }
        @($removeFiles) + @($removeCaches) + @('RMDir "$INSTDIR\__pycache__"') + @($removeDirectories) |
            Set-Content -LiteralPath "$pending\uninstall.nsh" -Encoding ascii

        if (Test-Path -LiteralPath $stage) {
            $existing = Get-Item -LiteralPath $stage
            if ($existing.FullName -ne $stage -or
                ($existing.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
                -not (Test-Path -LiteralPath $manifest -PathType Leaf)) {
                throw "Cannot replace unrecognized staging directory: $stage"
            }
            $previous = "$pending-previous"
            Move-Item -LiteralPath $stage -Destination $previous
        }
        try {
            Move-Item -LiteralPath $pending -Destination $stage
        } catch {
            if ($previous) { Move-Item -LiteralPath $previous -Destination $stage }
            throw
        }
    } finally {
        foreach ($temporary in @($pending, $previous)) {
            if ($temporary -and (Test-Path -LiteralPath $temporary)) {
                $item = Get-Item -LiteralPath $temporary
                if ($item.Parent.FullName -eq $dist) {
                    if ($item.FullName -eq $temporary -and -not ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
                        Remove-Item -LiteralPath $item.FullName -Recurse -Force
                    }
                }
            }
        }
    }
    "Staged $payload"
    return
}

$recorded = ConvertFrom-Json (Get-Content -LiteralPath $manifest -Raw)
$current = @(Get-PayloadManifest $payload)
$expectedFiles = foreach ($entry in $recorded) { "$($entry.path) $($entry.sha256)" }
$actualFiles = foreach ($entry in $current) { "$($entry.path) $($entry.sha256)" }
if (($expectedFiles -join "`n") -cne ($actualFiles -join "`n")) {
    throw "Staged files differ from $manifest. Run the staging step again."
}
if ($Action -eq 'Zip') {
    Import-Module (Join-Path $PSHOME 'Modules\Microsoft.PowerShell.Archive')
    $file = Join-Path $dist "$name.zip"
    Compress-Archive -LiteralPath $payload -DestinationPath $file -Force
} else {
    $maker = $env:MAKENSIS
    if (-not $maker) {
        $maker = (Get-Command makensis.exe -ErrorAction SilentlyContinue).Source
    }
    if (-not $maker) {
        $maker = @("${env:ProgramFiles(x86)}\NSIS\makensis.exe","$env:ProgramFiles\NSIS\makensis.exe") |
            Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } | Select-Object -First 1
    }
    if (-not $maker) { throw 'Set MAKENSIS to the path to makensis.exe.' }
    $file = Join-Path $dist "$name-setup.exe"
    Push-Location $root
    try {
        & $maker /NOCD "/DAPPVERSION=$version" "/DSRCDIR=$payload" "/DUNINSTALL_LIST=$uninstallList" "/DOUTFILE=$file" 'installer\AxisFlow.nsi'
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
    } finally {
        Pop-Location
    }
}
Get-FileHash -LiteralPath $file -Algorithm SHA256
