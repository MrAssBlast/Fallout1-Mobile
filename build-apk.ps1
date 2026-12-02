[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$GameDir,
    [string]$SdkDir = $env:ANDROID_HOME,
    [string]$JdkDir = $env:JAVA_HOME,
    [string]$Python = 'python',
    [string]$UiExportDir,
    [string]$SigningHome,
    [string]$DependencyCache,
    [string]$GradleCache,
    [switch]$Offline
)

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot

function Invoke-Checked([string]$Program, [string[]]$Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program failed with exit code $LASTEXITCODE" }
}

function Get-Dependency([string]$Name, [string]$Url, [string]$Revision) {
    $destination = Join-Path $root ".local\sources\$Name"
    if (-not (Test-Path -LiteralPath (Join-Path $destination '.git'))) {
        if (Test-Path -LiteralPath $destination) { throw "Incomplete dependency: $destination" }
        $origin = $Url
        if ($DependencyCache) {
            $origin = Join-Path $DependencyCache $Name
            if (-not (Test-Path -LiteralPath (Join-Path $origin '.git'))) {
                throw "Missing cached Git source: $origin"
            }
        } elseif ($Offline) {
            throw "Offline build requires a local $Name checkout or -DependencyCache"
        }
        New-Item -ItemType Directory -Path $destination | Out-Null
        Invoke-Checked git @('-C', $destination, 'init', '--quiet')
        Invoke-Checked git @('-C', $destination, 'config', 'core.autocrlf', 'false')
        Invoke-Checked git @('-C', $destination, 'fetch', '--quiet', '--depth=1', $origin, $Revision)
        Invoke-Checked git @('-C', $destination, '-c', 'advice.detachedHead=false', 'checkout', '--quiet', '--detach', 'FETCH_HEAD')
    }
    $head = & git -C $destination rev-parse HEAD
    if ($LASTEXITCODE -ne 0 -or $head -ne $Revision) { throw "Unexpected $Name revision in $destination" }
}

if (-not $SdkDir) { $SdkDir = $env:ANDROID_SDK_ROOT }
if (-not $SdkDir) { throw 'Set ANDROID_HOME or pass -SdkDir.' }
if (-not $JdkDir) { throw 'Set JAVA_HOME or pass -JdkDir (JDK 17).' }

$GameDir = (Resolve-Path -LiteralPath $GameDir).ProviderPath
$SdkDir = (Resolve-Path -LiteralPath $SdkDir).ProviderPath
$JdkDir = (Resolve-Path -LiteralPath $JdkDir).ProviderPath
if ($UiExportDir) { $UiExportDir = (Resolve-Path -LiteralPath $UiExportDir).ProviderPath }
$java = Join-Path $JdkDir 'bin\java.exe'
$sdkFiles = @(
    'platforms\android-36\android.jar',
    'build-tools\36.0.0\apksigner.bat',
    'cmake\3.22.1\bin\cmake.exe',
    'ndk\29.0.14206865\source.properties'
)
if (-not (Test-Path -LiteralPath $java -PathType Leaf)) { throw "Missing JDK: $java" }
foreach ($sdkFile in $sdkFiles) {
    if (-not (Test-Path -LiteralPath (Join-Path $SdkDir $sdkFile) -PathType Leaf)) {
        throw "Missing Android SDK component: $sdkFile. See docs/build.md."
    }
}
Invoke-Checked $Python @('-c', 'import sys; sys.exit(0 if sys.version_info >= (3, 10) else "Python 3.10+ required")')

# Gradle and key generation stay under this checkout unless explicitly directed elsewhere.
$environment = @{
    JAVA_HOME = $JdkDir
    ANDROID_HOME = $SdkDir
    ANDROID_SDK_ROOT = $SdkDir
    ANDROID_USER_HOME = $(if ($SigningHome) { (Resolve-Path -LiteralPath $SigningHome).ProviderPath } else { Join-Path $root '.local\android-user' })
    GRADLE_USER_HOME = $(if ($GradleCache) { (Resolve-Path -LiteralPath $GradleCache).ProviderPath } else { Join-Path $root '.local\gradle' })
    CMAKE_BUILD_PARALLEL_LEVEL = '4'
}
$previous = @{}
foreach ($name in $environment.Keys) {
    $previous[$name] = [Environment]::GetEnvironmentVariable($name, 'Process')
    [Environment]::SetEnvironmentVariable($name, $environment[$name], 'Process')
}
try {
    Get-Dependency SDL 'https://github.com/libsdl-org/SDL.git' 'f17058b562c8a1090c0c996b42982721ace90903'
    Get-Dependency adecode 'https://github.com/alexbatalov/adecode.git' 'e4a8b0f3b66826e0b7779a25d79df8497f8f8087'
    Invoke-Checked $Python @('-B', (Join-Path $root 'tools/apply_sdl_compat.py'))
    Invoke-Checked $Python @('-B', (Join-Path $root 'tools/stage_game.py'), '--game-dir', $GameDir)

    $uiArgs = @('-B', (Join-Path $root 'tools/stage_mobile_ui.py'), '--game-dir', $GameDir)
    if ($UiExportDir) { $uiArgs += @('--ui-export-dir', $UiExportDir) }
    Invoke-Checked $Python $uiArgs

    $gradleArgs = @('--no-daemon', '--max-workers=2', '--console=plain', ':app:assembleStandaloneDebug')
    if ($Offline) { $gradleArgs += '--offline' }
    $android = Join-Path $root 'os\android'
    Push-Location -LiteralPath $android
    try {
        Invoke-Checked (Join-Path $android 'gradlew.bat') $gradleArgs
    } finally {
        Pop-Location
    }
    $output = Join-Path $android 'app\build\outputs\apk\standalone\debug'
    foreach ($abi in 'arm64-v8a', 'x86_64') {
        $apk = Join-Path $output "app-standalone-$abi-debug.apk"
        Get-FileHash -LiteralPath $apk -Algorithm SHA256 | Format-List Path, Hash
    }
} finally {
    foreach ($name in $previous.Keys) {
        [Environment]::SetEnvironmentVariable($name, $previous[$name], 'Process')
    }
}
