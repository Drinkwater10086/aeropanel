param([ValidatePattern('^\d+\.\d+\.\d+(-preview\.\d+)?$')][string]$Version='1.0.0')
$ErrorActionPreference='Stop'
foreach($id in 'AeroFrame','AeroSystemOptimize','AeroFrameLimiter','AeroProcessManager'){
    $tag="$id-v$Version"
    $dir=Join-Path $PSScriptRoot ".build\$tag"
    New-Item -ItemType Directory $dir -Force | Out-Null
    $file=if($id -eq 'AeroProcessManager'){"$id.exe"}else{"$id.dll"}
    $arch=if($id -eq 'AeroProcessManager'){'x64'}else{'x86'}
    Copy-Item "$PSScriptRoot\.build\Plugins\$file" $dir -Force
    @{abi=1;arch=$arch;tag=$tag} | ConvertTo-Json -Compress | Set-Content "$dir\plugin.json" -Encoding ascii
    $zip="$dir-win-x64.zip"
    Compress-Archive -LiteralPath "$dir\$file","$dir\plugin.json" -DestinationPath $zip -Force
    Get-FileHash $zip
}
