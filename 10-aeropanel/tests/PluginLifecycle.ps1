param([Parameter(Mandatory)][string]$SwitcherZip)
$ErrorActionPreference='Stop'
$src=Split-Path $PSScriptRoot
$stage=Join-Path $src ('.build\lifecycle-'+[guid]::NewGuid().ToString('N'))
$offline=Join-Path $stage Offline
New-Item -ItemType Directory $offline | Out-Null
Copy-Item "$src\.build\AeroPanel.exe","$src\Start-AeroPanel.ps1" $stage
Copy-Item "$src\channels.json",$SwitcherZip,"$src\.build\*-v1.0.0-win-x64.zip" $offline
function Invoke-RestMethod { throw 'Offline fixture' }
function Invoke-WebRequest { throw 'Unexpected package download' }
$up=Join-Path $stage Start-AeroPanel.ps1
$ids='AeroResolutionSwitcher','AeroFrame','AeroSystemOptimize','AeroFrameLimiter'
foreach($id in $ids){
    & $up -Plugin Install -ComponentName $id
    $path="$stage\Plugins\$id.dll"
    $sha=(Get-FileHash $path).Hash
    $meta=if($id -eq $ids[0]){'plugin.json'}else{"$id.json"}
    $info="$stage\Plugins\$meta"
    if(!(Get-Content $info -Raw|ConvertFrom-Json).tag.StartsWith("$id-v")){throw 'Metadata mismatch'}
    Set-Content $info ('{"tag":"'+$id+'-v0.0.1"}') -Encoding ascii
    Set-Content $path 'old test bytes'
    & $up -Plugin Install -ComponentName $id
    if((Get-FileHash $path).Hash -ne $sha){throw 'Update failed'}
    & $up -Plugin Install -ComponentName $id
}
$count=4
foreach($id in $ids){
    & $up -Plugin Remove -ComponentName $id
    $count--
    if(@(Get-ChildItem "$stage\Plugins\*.dll").Count -ne $count -or @(Get-ChildItem "$stage\Plugins\*.json").Count -ne $count){throw 'Unexpected removal'}
}
'Four plugins installed, updated, rechecked and removed independently.'
