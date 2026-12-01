param(
    [string]$ReleaseDirectory,
    [string]$OutputDirectory
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
if (!$ReleaseDirectory) { $ReleaseDirectory = Join-Path $repo 'build/Release' }
if (!$OutputDirectory) { $OutputDirectory = Join-Path $repo 'build/dist' }
$out = (New-Item -ItemType Directory -Force -Path $OutputDirectory).FullName
$stage = (New-Item -ItemType Directory -Path (Join-Path $out ('stage-' + [guid]::NewGuid()))).FullName
$portable = (New-Item -ItemType Directory -Path (Join-Path $stage 'ArcadeKong-Recomp')).FullName
$zip = Join-Path $out 'ArcadeKong-Recomp-Windows-x64.zip'

try {
    foreach ($name in @('ArcadeKongRecomp.exe', 'SDL2.dll', 'assets')) {
        Copy-Item -LiteralPath (Join-Path $ReleaseDirectory $name) -Destination $portable -Recurse
    }
    Copy-Item -LiteralPath (Join-Path $repo 'README.md') -Destination $portable
    $licenses = (New-Item -ItemType Directory -Path (Join-Path $portable 'Licencias')).FullName
    $licenseFiles = @{
        'NESRecomp.txt' = 'deps/nesrecomp/LICENSE'
        'recomp-ui.txt' = 'deps/recomp-ui/LICENSE'
        'SDL2.txt' = 'deps/nesrecomp/runner/external/SDL2/COPYING.txt'
        'recomp-ui-fonts.md' = 'deps/recomp-ui/assets/common/fonts/NOTICE.md'
        'recomp-ui-images.md' = 'deps/recomp-ui/assets/common/img/NOTICE.md'
    }
    foreach ($entry in $licenseFiles.GetEnumerator()) {
        Copy-Item -LiteralPath (Join-Path $repo $entry.Value) -Destination (Join-Path $licenses $entry.Key)
    }
    $privateFiles = @(Get-ChildItem -LiteralPath $portable -File -Recurse |
        Where-Object { $_.Extension -match '^\.(nes|fds|m4a|ini|raw)$' -or $_.Name -eq 'rom.cfg' })
    if ($privateFiles.Count) { throw 'Se encontraron datos locales dentro del paquete.' }

    $manifest = foreach ($file in (Get-ChildItem -LiteralPath $portable -File -Recurse | Sort-Object FullName)) {
        $relative = [IO.Path]::GetRelativePath($portable, $file.FullName).Replace('\', '/')
        $hash = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
        "$hash  $relative"
    }
    $manifest | Set-Content -LiteralPath (Join-Path $portable 'MANIFIESTO-SHA256.txt') -Encoding utf8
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
