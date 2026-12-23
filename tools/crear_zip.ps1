param(
    [string]$ReleaseDirectory,
    [string]$OutputDirectory,
    [string]$NesRecompRoot,
    [string]$RecompUiRoot,
    [string]$Version = '0.3.0'
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
if (!$ReleaseDirectory) { $ReleaseDirectory = Join-Path $repo 'build/Release' }
if (!$OutputDirectory) { $OutputDirectory = Join-Path $repo 'build/dist' }
if (!$NesRecompRoot) { $NesRecompRoot = Join-Path $repo 'deps/nesrecomp' }
if (!$RecompUiRoot) { $RecompUiRoot = Join-Path $repo 'deps/recomp-ui' }
if ($Version -notmatch '^\d+\.\d+\.\d+(?:-[0-9A-Za-z]+(?:[.-][0-9A-Za-z]+)*)?$') {
    throw 'La versión debe usar SemVer, por ejemplo 0.3.0.'
}
$out = (New-Item -ItemType Directory -Force -Path $OutputDirectory).FullName
$stage = (New-Item -ItemType Directory -Path (Join-Path $out ('stage-' + [guid]::NewGuid()))).FullName
$packageName = "ArcadeKong-Recomp-v$Version"
$portable = (New-Item -ItemType Directory -Path (Join-Path $stage $packageName)).FullName
$zip = Join-Path $out "$packageName-Windows-x64.zip"

try {
    $assets = (New-Item -ItemType Directory -Path (Join-Path $portable 'assets')).FullName
    $docs = (New-Item -ItemType Directory -Path (Join-Path $assets 'Documentacion')).FullName
    $rom = (New-Item -ItemType Directory -Path (Join-Path $portable 'rom')).FullName
    $data = (New-Item -ItemType Directory -Path (Join-Path $portable 'data')).FullName
    Copy-Item -LiteralPath (Join-Path $ReleaseDirectory 'KongPortable.exe') -Destination (Join-Path $portable 'ArcadeKongRecomp.exe')
    Copy-Item -LiteralPath (Join-Path $ReleaseDirectory 'ArcadeKongRecomp.exe') -Destination (Join-Path $assets 'ArcadeKongEngine.exe')
    Copy-Item -LiteralPath (Join-Path $ReleaseDirectory 'SDL2.dll') -Destination $assets
    Copy-Item -LiteralPath (Join-Path $ReleaseDirectory 'assets') -Destination $assets -Recurse
    Copy-Item -LiteralPath (Join-Path $repo 'README.md') -Destination $docs
    $licenses = (New-Item -ItemType Directory -Path (Join-Path $assets 'Licencias')).FullName
    $licenseFiles = @{
        'NESRecomp.txt' = (Join-Path $NesRecompRoot 'LICENSE')
        'recomp-ui.txt' = (Join-Path $RecompUiRoot 'LICENSE')
        'SDL2.txt' = (Join-Path $NesRecompRoot 'runner/external/SDL2/COPYING.txt')
        'recomp-ui-fonts.md' = (Join-Path $RecompUiRoot 'assets/common/fonts/NOTICE.md')
        'recomp-ui-images.md' = (Join-Path $RecompUiRoot 'assets/common/img/NOTICE.md')
    }
    foreach ($entry in $licenseFiles.GetEnumerator()) {
        Copy-Item -LiteralPath $entry.Value -Destination (Join-Path $licenses $entry.Key)
    }
    Set-Content -LiteralPath (Join-Path $rom 'LEEME.txt') -Encoding utf8 -Value 'Puedes guardar aquí tu ROM compatible. También puedes seleccionarla desde el menú Cargar ROM.'
    Set-Content -LiteralPath (Join-Path $data 'LEEME.txt') -Encoding utf8 -Value 'Aquí se guardan tus ajustes, récords, capturas y partidas. Conserva esta carpeta al actualizar.'
    $rootNames = @((Get-ChildItem -LiteralPath $portable | ForEach-Object Name) | Sort-Object)
    $expectedRootNames = @('ArcadeKongRecomp.exe', 'assets', 'data', 'rom') | Sort-Object
    if (($rootNames -join '|') -cne ($expectedRootNames -join '|')) {
        throw 'El portable debe mostrar solo el ejecutable principal y las carpetas assets, rom y data.'
    }
    $privateFiles = @(Get-ChildItem -LiteralPath $portable -File -Recurse |
        Where-Object { $_.Extension -match '^\.(nes|fds|m4a|ini|raw)$' -or $_.Name -eq 'rom.cfg' })
    if ($privateFiles.Count) { throw 'Se encontraron datos locales dentro del paquete.' }

    $manifest = foreach ($file in (Get-ChildItem -LiteralPath $portable -File -Recurse | Sort-Object FullName)) {
        $relative = $file.FullName.Substring($portable.Length + 1).Replace('\', '/')
        $hash = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
        "$hash  $relative"
    }
    $manifest | Set-Content -LiteralPath (Join-Path $docs 'MANIFIESTO-SHA256.txt') -Encoding utf8
    Compress-Archive -LiteralPath $portable -DestinationPath $zip -Force
    $zipHash = (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash.ToLowerInvariant()
    "$zipHash  $(Split-Path -Leaf $zip)" | Set-Content -LiteralPath ($zip + '.sha256') -Encoding ascii
    Write-Output $zip
} finally {
    $resolved = (Resolve-Path -LiteralPath $stage).Path
    if ((Split-Path -Parent $resolved) -eq $out -and (Split-Path -Leaf $resolved).StartsWith('stage-')) {
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}
