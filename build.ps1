[CmdletBinding()]
param(
    [switch]$NoPreview,
    [string]$VcpkgRoot,
    [ValidateRange(1, 256)]
    [int]$Jobs = 4
)

$ErrorActionPreference = 'Stop'
$previousPath = $env:PATH
$previousPlugins = $env:QT_PLUGIN_PATH
$previousFonts = $env:QT_QPA_FONTDIR
$previousUtf8 = $env:PYTHONUTF8
Push-Location -LiteralPath $PSScriptRoot
try {
    $locator = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (!(Test-Path -LiteralPath $locator)) {
        throw 'Install Visual Studio 2022 with Desktop development with C++ and vcpkg.'
    }
    $vs = & $locator -latest -products '*' -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (!$vs) { throw 'Install the Visual Studio 2022 x64 C++ build tools.' }

    $bin = "$vs\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin"
    if (!$VcpkgRoot) { $VcpkgRoot = "$vs\VC\vcpkg" }
    $toolchain = "$VcpkgRoot\scripts\buildsystems\vcpkg.cmake"
    foreach ($file in @("$bin\cmake.exe", "$bin\ctest.exe", "$VcpkgRoot\vcpkg.exe", $toolchain)) {
        if (!(Test-Path -LiteralPath $file)) {
            throw "Missing $file. Enable C++ CMake tools for Windows and vcpkg in Visual Studio Installer."
        }
    }

    $build = Join-Path $PSScriptRoot 'build-msvc'
    $env:PATH = "$bin;$previousPath"
    $env:PYTHONUTF8 = '1'
    Write-Host 'Configuring x64 and installing dependencies with vcpkg...'
    & "$bin\cmake.exe" -S . -B $build -G 'Visual Studio 17 2022' -A x64 `
        "-DCMAKE_TOOLCHAIN_FILE=$toolchain" "-DVCPKG_MANIFEST_DIR=$PSScriptRoot\tools\windows" `
        -DVCPKG_MANIFEST_MODE=ON -DVCPKG_MANIFEST_INSTALL=ON -DVCPKG_TARGET_TRIPLET=x64-windows `
        -DBUILD_TESTING=ON -DBUILD_CHAT_PROBE=ON
    if ($LASTEXITCODE) { throw "Configuration failed. Check the output above and $build\vcpkg-manifest-install.log." }

    Write-Host 'Building Release...'
    & "$bin\cmake.exe" --build $build --config Release --parallel $Jobs
    if ($LASTEXITCODE) { throw 'Release build failed.' }

    # Exercise the deployed plugins without relying on a developer Qt installation.
    $env:QT_PLUGIN_PATH = $null
    Write-Host 'Running CTest...'
    $env:QT_QPA_FONTDIR = "$env:WINDIR\Fonts"
    & "$bin\ctest.exe" --test-dir $build -C Release --output-on-failure --no-tests=error
    $env:QT_QPA_FONTDIR = $previousFonts
    if ($LASTEXITCODE) { throw 'Tests failed. See the CTest output above.' }

    if (!$NoPreview) {
        Write-Host 'Starting the standalone demo. Enter quit in the overlay console to exit.'
        & "$build\Release\rloverlay.exe" --mode demo --preview --console
        if ($LASTEXITCODE) { throw "Preview exited with code $LASTEXITCODE." }
    }
}
finally {
    $env:QT_QPA_FONTDIR = $previousFonts
    $env:PATH = $previousPath
    $env:QT_PLUGIN_PATH = $previousPlugins
    $env:PYTHONUTF8 = $previousUtf8
    Pop-Location
}
