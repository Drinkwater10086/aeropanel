param([ValidatePattern('^\d+\.\d+\.\d+(-preview\.\d+)?$')][string]$Version='1.0.2')
$ErrorActionPreference='Stop'
$tag="AeroResolutionSwitcher-v$Version"
$dir=Join-Path $PSScriptRoot '.build\Plugins'
$meta=Join-Path $dir 'plugin.json'
@{abi=1;arch='x86';tag=$tag} | ConvertTo-Json -Compress | Set-Content -LiteralPath $meta -Encoding ascii
$zip=Join-Path $PSScriptRoot ".build\$tag-win-x64.zip"
Compress-Archive -LiteralPath @($meta,(Join-Path $dir 'AeroResolutionSwitcher.dll')) -DestinationPath $zip -Force
Get-FileHash -LiteralPath $zip -Algorithm SHA256
