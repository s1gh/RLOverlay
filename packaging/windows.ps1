[CmdletBinding()]
param([switch]$ZipOnly)
$ErrorActionPreference = 'Stop'
Push-Location (Split-Path -Parent $PSScriptRoot)
try {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $vs = & $vswhere -latest -products '*' -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    $cmake = "$vs\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
    $version = ((Get-Content build-msvc/CMakeCache.txt | Select-String '^CMAKE_PROJECT_VERSION:STATIC=').Line -split '=')[1]
    if ($version -notmatch '^\d+\.\d+\.\d+$') { throw 'Run build.ps1 first.' }
    $stage = Join-Path $PWD ('build-msvc\stage-' + [guid]::NewGuid())
    $out = Join-Path $PWD 'build-msvc\packages'
    New-Item -ItemType Directory -Force -Path $out | Out-Null
    & $cmake --install build-msvc --config Release --prefix $stage
    if ($LASTEXITCODE) { throw 'Staging failed.' }
    foreach ($runtime in 'platforms\qwindows.dll','platforms\qoffscreen.dll','imageformats\qico.dll','sqldrivers\qsqlite.dll','tls\qschannelbackend.dll','lua.dll','sqlite3.dll','vcruntime140.dll','plugins\session\main.lua') {
        if (!(Test-Path -LiteralPath (Join-Path $stage $runtime))) { throw "Missing $runtime" }
    }
    $previousPlatform = $env:QT_QPA_PLATFORM
    $previousFonts = $env:QT_QPA_FONTDIR
    $previousPlugins = $env:QT_PLUGIN_PATH
    Push-Location $out
    try {
        $env:QT_QPA_PLATFORM = 'offscreen'
        $env:QT_QPA_FONTDIR = "$env:WINDIR\Fonts"
        $env:QT_PLUGIN_PATH = $null
        & "$stage\rloverlay.exe" --mode static --no-shortcuts --preview --duration 400 --layout-file "$out\smoke\layouts.json" --diagnostics "$out\smoke.json" | Out-Host
        if ($LASTEXITCODE -or !(Get-Content -Raw smoke.json | ConvertFrom-Json).plugins.scoreboard) { throw 'Installed application smoke test failed.' }
    } finally {
        $env:QT_QPA_PLATFORM = $previousPlatform
        $env:QT_QPA_FONTDIR = $previousFonts
        $env:QT_PLUGIN_PATH = $previousPlugins
        Pop-Location
    }
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archive = Join-Path $out 'RLOverlay-Windows-x64.zip'
    if (Test-Path -LiteralPath $archive) { Remove-Item -LiteralPath $archive }
    [IO.Compression.ZipFile]::CreateFromDirectory($stage, $archive)
    if (!$ZipOnly) {
        $compiler = "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe"
        if (!(Test-Path -LiteralPath $compiler)) { $compiler = (Get-Command ISCC.exe).Source }
        & $compiler "/DVersion=$version" "/DStage=$stage" "/DOutput=$out" packaging/installer.iss
        if ($LASTEXITCODE) { throw 'Inno Setup failed.' }
    }
    Write-Host "Packages in $out"
} finally { Pop-Location }
