param([Parameter(Mandatory)][string[]]$Packages,[Parameter(Mandatory)][string]$KeyFile,
    [string]$OutputFile=(Join-Path $PSScriptRoot 'channels.json'))
$ErrorActionPreference='Stop'
# Supply the latest stable and preview packages of both components together.
$releases = foreach ($package in $Packages) {
    $name = Split-Path $package -Leaf
    if ($name -cnotmatch '^(AeroPanel-|AeroResolutionSwitcher-|AeroFrame-|AeroSystemOptimize-|AeroFrameLimiter-|AeroProcessManager-)(v\d+\.\d+\.\d+(-preview\.\d+)?)(-win-x64\.zip|-Setup\.exe)$') {throw "Invalid filename: $name"}
    if (($Matches[1] -eq 'AeroPanel-') -ne ($Matches[4] -eq '-Setup.exe')) {throw 'Wrong package type'}
    $tag = if ($Matches[1] -eq 'AeroPanel-') {$Matches[2]} else {$Matches[1]+$Matches[2]}
    $digest = (Get-FileHash -LiteralPath $package -Algorithm SHA256).Hash
    @{tag_name=$tag;prerelease=($tag -match '-preview\.');draft=$false;assets=@(@{name=$name;digest="sha256:$digest"})}
}
$bytes=[Text.Encoding]::UTF8.GetBytes((@{releases=@($releases)} | ConvertTo-Json -Depth 6 -Compress))
$rsa=[Security.Cryptography.RSACryptoServiceProvider]::new()
$rsa.PersistKeyInCsp=$false
try {
    $secret=Get-Content -LiteralPath $KeyFile | ConvertTo-SecureString
    $rsa.FromXmlString(([Net.NetworkCredential]::new('',$secret)).Password)
    if (!(Get-Content -LiteralPath (Join-Path $PSScriptRoot 'Start-AeroPanel.ps1') -Raw).Contains($rsa.ToXmlString($false))) {throw 'Wrong signing key.'}
    $sig=$rsa.SignData($bytes,'SHA256')
    @{payload=[Convert]::ToBase64String($bytes);signature=[Convert]::ToBase64String($sig)} |
        ConvertTo-Json -Compress | Set-Content -LiteralPath $OutputFile -Encoding ascii
} finally { $rsa.Dispose() }
