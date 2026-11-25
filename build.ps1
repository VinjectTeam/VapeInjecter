param(
    [ValidateSet('Release','Debug')][string]$Configuration = 'Release',
    [switch]$BuildNativeBridge,
    [string]$ProductJar = '',
    [string]$JdkHome = $env:JAVA_HOME
)
$ErrorActionPreference = 'Stop'
$vswherePath = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vsInstall = & $vswherePath -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsInstall) { throw 'Visual Studio C++ tools were not found.' }
$cmakePath = Join-Path $vsInstall 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
Push-Location $PSScriptRoot
try {
    $configureArguments = @('--preset', 'vs2022-x64', "-DBUILD_NATIVE_BRIDGE=$($BuildNativeBridge.IsPresent.ToString().ToUpperInvariant())")
    if ($BuildNativeBridge) {
        if (-not $ProductJar -or -not $JdkHome) { throw 'Set -ProductJar and -JdkHome (or JAVA_HOME) to build the native bridge.' }
        $configureArguments += "-DPRODUCT_JAR=$ProductJar", "-DJDK_HOME=$JdkHome"
    }
    & $cmakePath @configureArguments
    if ($LASTEXITCODE -ne 0) { throw 'CMake configuration failed.' }
    & $cmakePath --build --preset $Configuration.ToLowerInvariant()
    if ($LASTEXITCODE -ne 0) { throw 'C++ build failed.' }
    if ($Configuration -eq 'Release') {
        New-Item -ItemType Directory -Path 'bin' -Force | Out-Null
        Copy-Item -LiteralPath 'build\Release\inject.exe' -Destination 'bin\inject.exe'
        if ($BuildNativeBridge) {
            New-Item -ItemType Directory -Path 'publish' -Force | Out-Null
            Copy-Item -LiteralPath 'build\Release\VapeLauncherAgent.dll' -Destination 'publish\VapeLauncherAgent.dll'
        }
    }
} finally { Pop-Location }
