param([switch]$CheckOnly, [int]$UpdateFromProcessId, [ValidateSet("Stable","Preview")][string]$Channel = "Stable", [ValidateSet("Install","Remove")][string]$Plugin,
    [ValidateSet('AeroResolutionSwitcher','AeroFrame','AeroSystemOptimize','AeroFrameLimiter','AeroProcessManager')][string]$ComponentName='AeroResolutionSwitcher')
$ErrorActionPreference = 'Stop'
$repo = 'Drinkwater10086/aeropanel'
$active = Get-Item -LiteralPath (Join-Path $PSScriptRoot 'AeroPanel.exe')
$local = [version]$active.VersionInfo.FileVersion
$marker = Join-Path $active.DirectoryName 'release-channel.txt'
$localTag = if (Test-Path -LiteralPath $marker) { (Get-Content -LiteralPath $marker -Raw).Trim() } else { "v$local" }
if (!$Plugin -and $Channel -eq 'Preview' -and $local -lt [version]'3.0.20') { throw 'Install v3.0.20 stable first.' }
$offline = Join-Path $PSScriptRoot 'Offline'
function Find-Release($component) {
    $headers = @{'User-Agent'='AeroPanel-Updater'; Accept='application/vnd.github+json'}
    $api = "https://api.github.com/repos/$repo/releases"
    $prefix = if ($component -eq 'AeroPanel') { 'v' } else { "$component-v" }
    $preview = $Channel -eq 'Preview'
    $pattern = "^$prefix\d+\.\d+\.\d+" + $(if ($preview) {'-preview\.\d+$'} else {'$'})
    function Select-Release($items) {
        $items | Where-Object {
            !$_.draft -and $_.prerelease -eq $preview -and $_.tag_name -cmatch $pattern
        } | Sort-Object { [version]($_.tag_name.Substring($prefix.Length).Replace('-preview.','.')) } -Descending | Select-Object -First 1
    }
    $sources = @('github',"https://api.gitproxy.dev/raw.githubusercontent.com/$repo/main/10-aeropanel/channels.json","https://cdn.jsdelivr.net/gh/$repo@main/10-aeropanel/channels.json")
    $localIndex = Join-Path $offline 'channels.json'
    if (Test-Path -LiteralPath $localIndex) {
        if ($component -eq 'AeroPanel' -or (Test-Path -LiteralPath (Join-Path $PSScriptRoot "Plugins\$component.dll"))) {
            $sources += 'offline'
        } else { $sources = @('offline') + $sources }
    }
    foreach ($url in $sources) {
        try {
            if ($url -eq 'github') {
                $endpoint = if (!$preview -and $component -eq 'AeroPanel') {"$api/latest"} else {"$($api)?per_page=100"}
                $items = Invoke-RestMethod -Uri $endpoint -UseBasicParsing -TimeoutSec 8 -Headers $headers
                $result = Select-Release $items
                if ($result -and ($component -ne 'AeroPanel' -or $result.assets.name -contains "AeroPanel-$($result.tag_name)-Setup.exe")) { return $result }
                continue
            }
            $index = if ($url -eq 'offline') { Get-Content -LiteralPath $localIndex -Raw | ConvertFrom-Json }
                     else { Invoke-RestMethod -Uri $url -UseBasicParsing -TimeoutSec 10 }
            $bytes = [Convert]::FromBase64String($index.payload)
            $rsa = [Security.Cryptography.RSACryptoServiceProvider]::new()
            $rsa.PersistKeyInCsp = $false
            try {
                $rsa.FromXmlString('<RSAKeyValue><Modulus>wDxvGntIaDgB7PuU1QfOM4gSK6ZOTtcLelZFTlq9i1wUqQXtXFumnNJE1FXOeYhg++kfUSpDLLoRAXpWPp29qGjDrNq9lS/XQF8L98Z9NNQUJtkl796HNr0UDnjlXtOeN37GHymdFCrWbJmL2fwxEkpgUjQ8AknZIpVOTPKEVfdolViNxizTs1B3TQIax7YhBw/ZGMzjA+zHqBlP22RwQMhIfoMVfYfqBXwKh5zSOZLmfSivzeDTxL3hfvHp+gdKBHL5LiP7xPHjrEAd96c/9F1vTddomiBpvHoGdSNnlbSGWMrGW9rvMjcPrPHR3J0b71ORVzj4SuPzE00nX7wxhe2Eur0HITPQtpY3kHJQ4bnYXzXDReUyz+fiMq2uG0SSbMnwwp261cX54RCymgW/+r4HOGfiyrD7UEZbV9V919cq1r0a7tOJOvQ8L2YJ9I0l30OdGYQX9EE+ytp5h4vPQautiilbfcKhUP5NSkD71kb88XqIXr+OqSSYKTYeDmA5</Modulus><Exponent>AQAB</Exponent></RSAKeyValue>')
                if (!$rsa.VerifyData($bytes,'SHA256',[Convert]::FromBase64String($index.signature))) { throw 'Invalid index signature.' }
            } finally { $rsa.Dispose() }
            $catalog = [Text.Encoding]::UTF8.GetString($bytes) | ConvertFrom-Json
            $result = Select-Release $catalog.releases
            if ($result) {
                $file = if ($component -eq 'AeroPanel') {"AeroPanel-$($result.tag_name)-Setup.exe"} else {"$($result.tag_name)-win-x64.zip"}
                if ($url -eq 'offline' -and !(Test-Path -LiteralPath (Join-Path $offline $file))) { continue }
                return $result
            }
        } catch { Write-Warning "Mirror index unavailable: $($_.Exception.Message)" }
    }
    throw "No verified $component release available ($Channel)."
}
function Receive-Package($release,$name,$stage) {
    $tag = $release.tag_name
    $asset = @($release.assets | Where-Object name -eq $name)
    if ($asset.Count -ne 1 -or $asset[0].digest -notmatch '^sha256:[0-9a-f]{64}$') {
        throw 'GitHub did not provide a SHA-256 digest for the Windows package.'
    }
    $expected = $asset[0].digest.Substring(7)
    $zip = Join-Path $stage $name
    $cache = Join-Path $offline $name
    if (Test-Path -LiteralPath $cache -PathType Leaf) {
        Copy-Item -LiteralPath $cache -Destination $zip
        if ((Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash -eq $expected) {return $zip}
    }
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

    return $zip
}

function Invoke-PluginChange {
    $root = Join-Path $PSScriptRoot 'Plugins'
    $dll = if ($ComponentName -eq "AeroProcessManager") {"AeroProcessManager.exe"} else {"$ComponentName.dll"}
    $metadata = if ($ComponentName -eq 'AeroResolutionSwitcher') {'plugin.json'} else {"$ComponentName.json"}
    $prefix = "$ComponentName-v"
    $live = Join-Path $root $dll
    $info = Join-Path $root $metadata
    # File ownership is defined locally, never inferred from untrusted package contents.
    # Shared services reside in AeroPanel.exe and are never plugin uninstall targets.
    $owners = @{
        'AeroResolutionSwitcher.dll'=@('AeroResolutionSwitcher')
        'AeroFrame.dll'=@('AeroFrame')
        'AeroSystemOptimize.dll'=@('AeroSystemOptimize')
        'AeroFrameLimiter.dll'=@('AeroFrameLimiter')
        'AeroProcessManager.exe'=@('AeroProcessManager')
    }
    function Test-OtherOwner($leaf) {
        foreach ($owner in $owners[$leaf]) {
            if ($owner -eq $ComponentName) {continue}
            if ($owner -eq 'AeroPanel') {return $true}
            $entry=if($owner -eq 'AeroProcessManager'){"$owner.exe"}else{"$owner.dll"}
            if(Test-Path -LiteralPath (Join-Path $root $entry)){return $true}
        }
        return $false
    }
    if ($Plugin -eq 'Remove' -and !(Test-Path -LiteralPath $live)) { return }
    if (Test-Path -LiteralPath (Join-Path $PSScriptRoot 'display-recovery.bin')) {
        throw 'Restore the display mode before changing the plugin.'
    }
    $restartPanel = $false
    $tmp = Join-Path $PSScriptRoot ([guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $tmp | Out-Null
    try {
        if ($Plugin -eq 'Install') {
            $release = Find-Release $ComponentName
            $tag = $release.tag_name
            $name = "$tag-win-x64.zip"
            if ((Test-Path -LiteralPath $info) -and (Test-Path -LiteralPath $live)) {
                $installed = (Get-Content -LiteralPath $info -Raw | ConvertFrom-Json).tag
                if ($installed -match ('^'+$prefix+'(\d+\.\d+\.\d+(-preview\.\d+)?)$') -and
                    $installed.Contains('-preview.') -eq $tag.Contains('-preview.') -and
                    [version]$installed.Substring($prefix.Length).Replace('-preview.','.') -gt [version]$tag.Substring($prefix.Length).Replace('-preview.','.')) {
                    Write-Host 'Installed plugin is newer than the index.'; return
                }
            }
            if ($CheckOnly) { Write-Output $tag; return }
            $zip = Receive-Package $release $name $tmp
            Add-Type -AssemblyName System.IO.Compression.FileSystem
            $archive = [IO.Compression.ZipFile]::OpenRead($zip)
            try {
                if ($archive.Entries.Count -ne 2) { throw 'Unexpected plugin package contents.' }
                foreach ($leaf in $dll,$metadata) {
                    $entry = if ($leaf -eq $metadata) { $archive.GetEntry('plugin.json') } else { $archive.GetEntry($leaf) }
                    if (!$entry -or $entry.Length -gt 16MB) { throw 'Invalid plugin archive.' }
                    [IO.Compression.ZipFileExtensions]::ExtractToFile($entry,(Join-Path $tmp $leaf))
                }
            } finally { $archive.Dispose() }
            $meta = Get-Content -LiteralPath (Join-Path $tmp $metadata) -Raw | ConvertFrom-Json
            if ($meta.abi -ne 1 -or $meta.tag -cne $tag -or $meta.arch -ne $(if ($ComponentName -eq 'AeroProcessManager') {'x64'} else {'x86'})) { throw 'Incompatible plugin.' }
            if ((Test-Path -LiteralPath $live) -and (Test-Path -LiteralPath $info) -and
                (Get-FileHash -LiteralPath $live).Hash -eq (Get-FileHash -LiteralPath (Join-Path $tmp $dll)).Hash -and
                (Get-FileHash -LiteralPath $info).Hash -eq (Get-FileHash -LiteralPath (Join-Path $tmp $metadata)).Hash) {
                Write-Host 'Plugin already up to date.'; return
            }
        }
        if ($CheckOnly) { return }
        if ($UpdateFromProcessId) {
            $running = Get-Process -Id $UpdateFromProcessId
            if ($running.Path -ne $active.FullName) { throw 'Running path changed.' }
            Start-Process -FilePath $active.FullName -ArgumentList '--quit' -WindowStyle Hidden -Wait
            $running | Wait-Process -Timeout 15
            $restartPanel = $true
        }
        if (Test-Path -LiteralPath (Join-Path $PSScriptRoot 'display-recovery.bin')) { throw 'Display restore pending.' }
        New-Item -ItemType Directory -Path $root -Force | Out-Null
        if ((Get-Item -LiteralPath $root).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Linked plugin directory rejected.' }
        if ($ComponentName -eq 'AeroProcessManager') {
            $worker = Get-Process -Name AeroProcessManager -ErrorAction SilentlyContinue
            foreach ($proc in $worker) {
                if ($proc.Path -ne $live) {continue}
                Start-Process -FilePath $live -ArgumentList '--quit' -WindowStyle Hidden -Wait
                if (!$proc.WaitForExit(10000)) {throw 'Close process manager and restore managed processes before changing plugin.'}
            }
        }
        $saved = @()
        $added = @()
        try {
            foreach ($leaf in $dll,$metadata) {
                if ($Plugin -eq 'Remove' -and (Test-OtherOwner $leaf)) {
                    Write-Host "Retaining shared backend: $leaf"; continue
                }
                $dest = Join-Path $root $leaf
                if (Test-Path -LiteralPath $dest) {
                    [IO.File]::Move($dest,(Join-Path $tmp "old-$leaf"))
                    $saved += $leaf
                }
                if ($Plugin -eq 'Install') {
                    [IO.File]::Move((Join-Path $tmp $leaf),$dest)
                    $added += $leaf
                }
            }
        } catch {
            foreach ($leaf in $added) { [IO.File]::Delete((Join-Path $root $leaf)) }
            foreach ($leaf in $saved) { [IO.File]::Move((Join-Path $tmp "old-$leaf"),(Join-Path $root $leaf)) }
            throw
        }
        Write-Host "$ComponentName $Plugin OK"
    } finally {
        Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue
        if ($restartPanel) { Start-Process -FilePath $active.FullName -WorkingDirectory $active.DirectoryName -WindowStyle Hidden }
    }
}
if ($Plugin) { Invoke-PluginChange; return }

$stage = $null
$restart = -not $UpdateFromProcessId
try {
    $release = Find-Release 'AeroPanel'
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
        if (Test-Path -LiteralPath (Join-Path $PSScriptRoot 'display-recovery.bin')) {
            throw 'Restore the current display mode before updating.'
        }
        $name = "AeroPanel-$tag-Setup.exe"
        $stage = Join-Path $PSScriptRoot ([guid]::NewGuid().ToString('N'))
        New-Item -ItemType Directory -Path $stage | Out-Null
        $setup = Receive-Package $release $name $stage
        if ($UpdateFromProcessId) {
            $running = Get-Process -Id $UpdateFromProcessId
            if ($running.Path -ne $active.FullName) { throw 'The running AeroPanel path changed.' }
        }
        # Setup owns shutdown, rollback and restart. Never create a versions tree.
        $argsSetup = '/SILENT /NORESTART /RELAUNCH=1 /DIR="' + $PSScriptRoot + '"'
        $process = Start-Process -FilePath $setup -ArgumentList $argsSetup -PassThru -WindowStyle Hidden
        $process.WaitForExit()
        if ($process.ExitCode -ne 0) { throw "Setup failed ($($process.ExitCode))." }
        $restart = $false
    }
} catch {
    if ($CheckOnly -or $UpdateFromProcessId) { throw }
    Write-Warning "Update failed. $($_.Exception.Message)"
} finally {
    if ($stage -and (Test-Path -LiteralPath $stage)) {
        Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue
    }
}
if ($restart) {
    Start-Process -FilePath $active.FullName -WorkingDirectory $active.DirectoryName -WindowStyle Hidden
}
