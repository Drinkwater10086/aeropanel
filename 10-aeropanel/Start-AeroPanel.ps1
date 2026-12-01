param([switch]$CheckOnly, [int]$UpdateFromProcessId, [ValidateSet("Stable","Preview")][string]$Channel = "Stable")
$ErrorActionPreference = 'Stop'
$repo = 'Drinkwater10086/aeropanel'
$versions = Join-Path $PSScriptRoot 'versions'
$active = Get-Item -LiteralPath (Join-Path $PSScriptRoot 'AeroPanel.exe')
$local = [version]$active.VersionInfo.FileVersion
$marker = Join-Path $active.DirectoryName 'release-channel.txt'
$localTag = if (Test-Path -LiteralPath $marker) { (Get-Content -LiteralPath $marker -Raw).Trim() } else { "v$local" }
if ($Channel -eq 'Preview' -and $local -lt [version]'3.0.20') { throw 'Install v3.0.20 stable first.' }
$parent = $active.Directory.Parent
if ($parent -and $parent.Name -eq 'versions' -and $active.Directory.Name -match '^v\d+\.\d+\.\d+(-preview\.\d+)?$') {
    $versions = $parent.FullName
}

# Keep prior versions intact and only discover completely staged installations.
if (-not $UpdateFromProcessId -and $Channel -eq 'Stable' -and (Test-Path -LiteralPath $versions)) {
    foreach ($dir in Get-ChildItem -LiteralPath $versions -Directory) {
        if ($dir.Name -notmatch '^v(\d+\.\d+\.\d+)$') { continue }
        $candidateVersion = [version]$Matches[1]
        $exe = Get-Item -LiteralPath (Join-Path $dir.FullName 'AeroPanel.exe') -ErrorAction SilentlyContinue
        if ($exe -and $candidateVersion -gt $local -and [version]$exe.VersionInfo.FileVersion -eq $candidateVersion) {
            $local = $candidateVersion
            $localTag = $dir.Name
            $active = $exe
        }
    }
}

$stage = $null
$restart = -not $UpdateFromProcessId
try {
    $headers = @{'User-Agent'='AeroPanel-Updater'; Accept='application/vnd.github+json'}
    $api = "https://api.github.com/repos/$repo/releases"
    if ($Channel -eq 'Preview') {
        $items = Invoke-RestMethod -Uri "${api}?per_page=100" -UseBasicParsing -TimeoutSec 10 -Headers $headers
        $release = $items | Where-Object {$_.prerelease -and -not $_.draft -and $_.tag_name -match '^v\d+\.\d+\.\d+-preview\.\d+$'} |
            Sort-Object { [version]($_.tag_name.TrimStart('v').Replace('-preview.','.')) } -Descending | Select-Object -First 1
    } else {
        $release = Invoke-RestMethod -Uri "$api/latest" -UseBasicParsing -TimeoutSec 10 -Headers $headers
    }
    $tag = $release.tag_name
    if ($tag -notmatch '^v(\d+\.\d+\.\d+)(-preview\.\d+)?$') { throw "No valid $Channel release found." }
    $version = [version]$Matches[1]
    $switching = ($localTag -match '-preview\.') -ne ($Channel -eq 'Preview')
    $newerPreview = $Channel -eq 'Preview' -and -not $switching -and
        [version]($tag.TrimStart('v').Replace('-preview.','.')) -gt [version]($localTag.TrimStart('v').Replace('-preview.','.'))
    $shouldInstall = $tag -ne $localTag -and ($switching -or $version -gt $local -or $newerPreview)
    if ($CheckOnly) {
        Write-Output "Installed: $local; GitHub ($Channel): $tag"
        return
    }
    if (!$shouldInstall -and $UpdateFromProcessId) {
        Write-Host "AeroPanel $local is up to date."
        return
    }
    if ($shouldInstall) {
        $name = "AeroPanel-$tag-win-x64.zip"
        $asset = @($release.assets | Where-Object name -eq $name)
        if ($asset.Count -ne 1 -or $asset[0].digest -notmatch '^sha256:[0-9a-f]{64}$') {
            throw 'GitHub did not provide a SHA-256 digest for the Windows package.'
        }
        $expected = $asset[0].digest.Substring(7)
        New-Item -ItemType Directory -Path $versions -Force | Out-Null
        $stage = Join-Path $versions ([guid]::NewGuid().ToString('N'))
        New-Item -ItemType Directory -Path $stage | Out-Null
        $zip = Join-Path $stage $name
        $direct = "https://github.com/$repo/releases/download/$tag/$name"
        $proxy = "https://api.gitproxy.dev/github.com/$repo/releases/download/$tag/$name"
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
        $destination = Join-Path $versions $tag
        if ($Channel -eq 'Preview' -and (Get-Content -LiteralPath (Join-Path $payload 'release-channel.txt') -Raw).Trim() -ne $tag) {
            throw 'Preview channel marker mismatch.'
        }
        if ($UpdateFromProcessId) {
            $running = Get-Process -Id $UpdateFromProcessId
            if ($running.Path -ne $active.FullName) { throw 'The running AeroPanel path changed.' }
            Start-Process -FilePath $active.FullName -ArgumentList '--quit' -WindowStyle Hidden -Wait
            $running | Wait-Process -Timeout 15
            $restart = $true
        }
        foreach ($file in 'AeroPanel.ini','AeroPanel.ini.rules') {
            $config = Join-Path $active.DirectoryName $file
            if (Test-Path -LiteralPath $config -PathType Leaf) { Copy-Item -LiteralPath $config -Destination $payload -Force }
        }
        $prior = $null
        if (Test-Path -LiteralPath $destination) {
            $prior = Join-Path $versions ('backup-' + $tag + '-' + [guid]::NewGuid())
            [IO.Directory]::Move($destination,$prior)
        }
        try { [IO.Directory]::Move($payload,$destination) }
        catch {
            if ($prior) { [IO.Directory]::Move($prior,$destination) }
            throw
        }
        $active = Get-Item -LiteralPath (Join-Path $destination 'AeroPanel.exe')
    }
} catch {
    if ($CheckOnly) { throw }
    Write-Warning "Update failed. $($_.Exception.Message)"
} finally {
    if ($stage -and (Test-Path -LiteralPath $stage)) {
        Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue
    }
}
if ($restart) {
    Start-Process -FilePath $active.FullName -WorkingDirectory $active.DirectoryName -WindowStyle Hidden
}
