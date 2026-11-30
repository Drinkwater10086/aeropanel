param([switch]$CheckOnly)
$ErrorActionPreference = 'Stop'
$repo = 'Drinkwater10086/aeropanel'
$versions = Join-Path $PSScriptRoot 'versions'
$active = Get-Item -LiteralPath (Join-Path $PSScriptRoot 'AeroPanel.exe')
$local = [version]$active.VersionInfo.FileVersion

# Keep prior versions intact and only discover completely staged installations.
if (Test-Path -LiteralPath $versions) {
    foreach ($dir in Get-ChildItem -LiteralPath $versions -Directory) {
        if ($dir.Name -notmatch '^v(\d+\.\d+\.\d+)$') { continue }
        $candidateVersion = [version]$Matches[1]
        $exe = Get-Item -LiteralPath (Join-Path $dir.FullName 'AeroPanel.exe') -ErrorAction SilentlyContinue
        if ($exe -and $candidateVersion -gt $local -and [version]$exe.VersionInfo.FileVersion -eq $candidateVersion) {
            $local = $candidateVersion
            $active = $exe
        }
    }
}

$stage = $null
try {
    $release = Invoke-RestMethod -Uri "https://api.github.com/repos/$repo/releases/latest" -UseBasicParsing -TimeoutSec 10 -Headers @{'User-Agent'='AeroPanel-Updater'; Accept='application/vnd.github+json'}
    if ($release.tag_name -notmatch '^v(\d+\.\d+\.\d+)$') { throw 'Unexpected release tag.' }
    $version = $Matches[1]
    if ($CheckOnly) {
        Write-Output "Installed: $local; GitHub: $version"
        return
    }
    if ([version]$version -gt $local) {
        $name = "AeroPanel-v$version-win-x64.zip"
        $asset = @($release.assets | Where-Object name -eq $name)
        if ($asset.Count -ne 1 -or $asset[0].digest -notmatch '^sha256:[0-9a-f]{64}$') {
            throw 'GitHub did not provide a SHA-256 digest for the Windows package.'
        }
        $expected = $asset[0].digest.Substring(7)
        New-Item -ItemType Directory -Path $versions -Force | Out-Null
        $stage = Join-Path $versions ([guid]::NewGuid().ToString('N'))
        New-Item -ItemType Directory -Path $stage | Out-Null
        $zip = Join-Path $stage $name
        $direct = "https://github.com/$repo/releases/download/v$version/$name"
        $proxy = "https://api.gitproxy.dev/github.com/$repo/releases/download/v$version/$name"
        foreach ($url in @($proxy,$direct)) {
            try {
                Invoke-WebRequest -Uri $url -UseBasicParsing -OutFile $zip -TimeoutSec 45
                if ((Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash -ne $expected) {
                    throw 'Package SHA-256 mismatch.'
                }
                break
            } catch {
                if ($url -eq $direct) { throw }
                Write-Warning "GitProxy download failed verification or could not finish. Retrying GitHub directly."
            }
        }

        $payload = Join-Path $stage 'payload'
        Expand-Archive -LiteralPath $zip -DestinationPath $payload
        $newExe = Get-Item -LiteralPath (Join-Path $payload 'AeroPanel.exe')
        if ([version]$newExe.VersionInfo.FileVersion -ne [version]$version) { throw 'Executable version mismatch.' }
        foreach ($file in 'AeroPanel.ini','AeroPanel.ini.rules') {
            $config = Join-Path $active.DirectoryName $file
            if (Test-Path -LiteralPath $config -PathType Leaf) { Copy-Item -LiteralPath $config -Destination $payload -Force }
        }
        $destination = Join-Path $versions "v$version"
        [IO.Directory]::Move($payload,$destination)
        $active = Get-Item -LiteralPath (Join-Path $destination 'AeroPanel.exe')
    }
} catch {
    if ($CheckOnly) { throw }
    Write-Warning "Update failed. Starting the installed version. $($_.Exception.Message)"
} finally {
    if ($stage -and (Test-Path -LiteralPath $stage)) {
        Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue
    }
}
Start-Process -FilePath $active.FullName -WorkingDirectory $active.DirectoryName -WindowStyle Hidden
