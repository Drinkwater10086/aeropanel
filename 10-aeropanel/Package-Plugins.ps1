param([ValidatePattern('^\d+\.\d+\.\d+(-preview\.\d+)?$')][string]$Version='1.0.0')
$ErrorActionPreference='Stop'
foreach($id in 'AeroFrame','AeroSystemOptimize','AeroFrameLimiter'){
    $tag="$id-v$Version"
    $dir=Join-Path $PSScriptRoot ".build\$tag"
    New-Item -ItemType Directory $dir -Force | Out-Null
    Copy-Item "$PSScriptRoot\.build\Plugins\$id.dll" $dir -Force
    @{abi=1;arch='x86';tag=$tag} | ConvertTo-Json -Compress | Set-Content "$dir\plugin.json" -Encoding ascii
    $zip="$dir-win-x64.zip"
    Compress-Archive -LiteralPath "$dir\$id.dll","$dir\plugin.json" -DestinationPath $zip -Force
    Get-FileHash $zip
}
