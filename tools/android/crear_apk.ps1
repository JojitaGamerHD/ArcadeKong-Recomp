param(
    [Parameter(Mandatory)][string]$Sdk,
    [Parameter(Mandatory)][string]$Ndk,
    [Parameter(Mandatory)][string]$SdlSource,
    [Parameter(Mandatory)][string]$Ninja,
    [Parameter(Mandatory)][string]$JavaHome,
    [Parameter(Mandatory)][string]$Python,
    [Parameter(Mandatory)][string]$BuildDirectory,
    [string]$SigningKey,
    [ValidateSet('arm64-v8a', 'x86_64')][string]$Abi = 'arm64-v8a',
    [string]$Platform = 'android-37.0',
    [string]$BuildTools = '36.0.0'
)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../..')).Path
$env:JAVA_HOME = $JavaHome
$build = (New-Item -ItemType Directory -Path $BuildDirectory -Force).FullName
$native = Join-Path $build 'native'
$stage = Join-Path $build 'staging'
$assets = Join-Path $stage 'assets'
$classes = Join-Path $stage 'classes'
$dex = Join-Path $stage 'dex'
New-Item -ItemType Directory -Path $assets, $classes, $dex -Force | Out-Null
$androidJar = Join-Path $Sdk ("platforms/$Platform/android.jar")
$sdkBin = Join-Path $Sdk ("build-tools/$BuildTools")
$javaBin = Join-Path $JavaHome 'bin'
$manifest = Join-Path $PSScriptRoot 'AndroidManifest.xml'
$manifestXml = [xml](Get-Content -LiteralPath $manifest -Raw)
$version = $manifestXml.DocumentElement.GetAttribute('versionName', 'http://schemas.android.com/apk/res/android')
$ppu = if ($Abi -eq 'arm64-v8a') { 'HLE' } else { 'LLE' }

function Invoke-Native([string]$Program, [string[]]$Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program terminó con código $LASTEXITCODE." }
}

Invoke-Native cmake @('-S', $repo, '-B', $native, '-G', 'Ninja',
    "-DCMAKE_MAKE_PROGRAM=$Ninja", "-DCMAKE_TOOLCHAIN_FILE=$Ndk/build/cmake/android.toolchain.cmake",
    "-DANDROID_ABI=$Abi", '-DANDROID_PLATFORM=android-26', '-DANDROID_STL=c++_static',
    "-DNESRECOMP_PPU_IMPL=$ppu",
    '-DCMAKE_BUILD_TYPE=Release', "-DSDL_SOURCE=$SdlSource")
Invoke-Native cmake @('--build', $native, '--parallel', '6', '--target', 'arcade')
$runtime = Join-Path $native 'libarcade.so'
$readelf = Join-Path $Ndk 'toolchains/llvm/prebuilt/windows-x86_64/bin/llvm-readelf.exe'
$entry = & $readelf --dyn-syms $runtime | Select-String '\bFUNC\s+GLOBAL\s+DEFAULT\s+\d+\s+SDL_main$'
if ($LASTEXITCODE -ne 0 -or !$entry) { throw 'La biblioteca no exporta el punto de entrada SDL_main.' }

function Copy-Asset([string]$From, [string]$Relative) {
    $target = Join-Path $assets ('arcade/assets/' + $Relative)
    New-Item -ItemType Directory -Path (Split-Path -Parent $target) -Force | Out-Null
    Copy-Item -LiteralPath $From -Destination $target -Force
}

foreach ($file in @('fonts/PixelifySans.ttf', 'fonts/OFL-PixelifySans.txt',
        'fonts/Super Mario Bros. NES.ttf', 'fonts/OFL-SuperMarioBrosNES.txt',
        'img/arcade_kong_logo.png', 'music/overworld-theme.wav')) {
    Copy-Asset (Join-Path $repo ("assets/$file")) $file
}
foreach ($file in @('fonts/LatoLatin-Bold.ttf', 'fonts/LatoLatin-Regular.ttf',
        'fonts/NotoSansSymbols2-Regular.ttf', 'fonts/OpenMoji-black-glyf.ttf',
        'img/brand_mark.tga', 'img/flags.png', 'img/verdict_bad.tga',
        'img/verdict_none.tga', 'img/verdict_ok.tga', 'img/verdict_warn.tga')) {
    Copy-Asset (Join-Path $repo ("deps/recomp-ui/assets/common/$file")) $file
}
foreach ($file in @('img/pad_nes.tga', 'img/brand_nes.tga')) {
    Copy-Asset (Join-Path $repo ("deps/recomp-ui/assets/consoles/nes/$file")) $file
}
Copy-Asset (Join-Path $repo 'deps/nesrecomp/LICENSE') 'licenses/NESRecomp.txt'
Copy-Asset (Join-Path $repo 'deps/recomp-ui/LICENSE') 'licenses/recomp-ui.txt'
Copy-Asset (Join-Path $repo 'deps/recomp-ui/assets/common/fonts/NOTICE.md') 'licenses/recomp-ui-fonts.md'
Copy-Asset (Join-Path $repo 'deps/recomp-ui/assets/common/img/NOTICE.md') 'licenses/recomp-ui-images.md'
Copy-Asset (Join-Path $SdlSource 'LICENSE.txt') 'licenses/SDL2.txt'
Copy-Asset (Join-Path $repo 'README.md') 'licenses/Arcade-Kong.md'

$sdlJava = Join-Path $SdlSource 'android-project/app/src/main/java/org/libsdl/app'
$java = @((Get-ChildItem -LiteralPath $sdlJava -File -Filter '*.java').FullName)
if ($java.Count -lt 2) { throw 'Faltan las clases de SDL para Android.' }
$java += Join-Path $PSScriptRoot 'ArcadeActivity.java'
$java += Join-Path $PSScriptRoot 'BundledAssets.java'
Invoke-Native (Join-Path $javaBin 'javac.exe') (@('--release', '8', '-encoding', 'UTF-8',
    '-classpath', $androidJar, '-d', $classes) + $java)
$jar = Join-Path $stage 'classes.jar'
Invoke-Native (Join-Path $javaBin 'jar.exe') @('--create', '--file', $jar, '-C', $classes, '.')
Invoke-Native (Join-Path $sdkBin 'd8.bat') @('--lib', $androidJar, '--min-api', '26', '--output', $dex, $jar)

$resourceApk = Join-Path $stage 'resources.apk'
Invoke-Native (Join-Path $sdkBin 'aapt2.exe') @('link', '-o', $resourceApk,
    '-I', $androidJar, '-A', $assets, '--manifest', $manifest,
    '--min-sdk-version', '26', '--target-sdk-version', '34')
$plainApk = Join-Path $stage 'unsigned.apk'
$sdl = @(Get-ChildItem -LiteralPath (Join-Path $native 'SDL') -Recurse -File -Filter 'libSDL2.so')
if ($sdl.Count -ne 1) { throw 'No se encontró una copia única de libSDL2.so.' }
Invoke-Native $Python @((Join-Path $PSScriptRoot 'ensamblar_apk.py'), $resourceApk, $plainApk,
    (Join-Path $dex 'classes.dex'), $runtime, $sdl[0].FullName, $Abi)
$aligned = Join-Path $stage 'aligned.apk'
Invoke-Native (Join-Path $sdkBin 'zipalign.exe') @('-f', '-P', '16', '4', $plainApk, $aligned)
$key = if ($SigningKey) { (Resolve-Path -LiteralPath $SigningKey).Path }
       else { Join-Path (Split-Path -Parent $build) 'arcade-kong-android-debug.keystore' }
if (!(Test-Path -LiteralPath $key)) {
    Invoke-Native (Join-Path $javaBin 'keytool.exe') @('-genkeypair', '-keystore', $key,
        '-storepass', 'android', '-keypass', 'android', '-alias', 'arcadeandroiddebug',
        '-dname', 'CN=Arcade Kong Android Test,O=Development,C=CL', '-keyalg', 'RSA',
        '-keysize', '2048', '-validity', '10000')
}
$apk = Join-Path $build ("ArcadeKong-Recomp-$version-$Abi.apk")
Invoke-Native (Join-Path $sdkBin 'apksigner.bat') @('sign', '--ks', $key, '--ks-key-alias',
    'arcadeandroiddebug', '--ks-pass', 'pass:android', '--key-pass', 'pass:android',
    '--out', $apk, $aligned)
Invoke-Native (Join-Path $sdkBin 'apksigner.bat') @('verify', '--verbose', $apk)
Invoke-Native (Join-Path $sdkBin 'zipalign.exe') @('-c', '-P', '16', '4', $apk)
$sha = (Get-FileHash -LiteralPath $apk -Algorithm SHA256).Hash.ToLowerInvariant()
[IO.File]::WriteAllText($apk + '.sha256', "$sha  $(Split-Path -Leaf $apk)`n")
Write-Output $apk
