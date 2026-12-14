$ErrorActionPreference='Stop'
$build=Join-Path (Split-Path $PSScriptRoot) '.build'
$root=Join-Path $build ('setup-test-'+[guid]::NewGuid())
$key='HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\AeroPanel.Setup.Sandbox_is1'
if(Test-Path $key){throw 'Existing sandbox installation'}
$setup=Join-Path $build 'SandboxSetup-v4.0.0.exe'
function Invoke-SetupTest($dir,$opts=''){
    $argsLine='/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /DIR="'+$dir+'" /LOG="'+$root+'.log" '+$opts
    (Start-Process -FilePath $setup -ArgumentList $argsLine -Wait -PassThru -WindowStyle Hidden).ExitCode
}
try {
    if ((Invoke-SetupTest $root) -ne 0 -or !(Test-Path "$root\AeroPanel.exe") -or (Test-Path "$root\Plugins\AeroResolutionSwitcher.dll")) {throw 'fresh install'}
    if (!(Test-Path $key)) {throw 'uninstall registration'}
    if ((Invoke-SetupTest $root '/TASKS=switcher,startup') -ne 0 -or !(Test-Path "$root\Plugins\AeroResolutionSwitcher.dll")) {throw 'plugin option'}
    if(!(Test-Path "$root\startup.test")){throw 'startup enable failed'}
    if((Invoke-SetupTest $root '/TASKS=!startup') -ne 0 -or (Test-Path "$root\startup.test")){throw 'startup disable failed'}
    'rules' | Set-Content "$root\AeroPanel.ini.rules"
    'settings' | Set-Content "$root\AeroPanel.ini"
    'pending' | Set-Content "$root\display-recovery.bin"
    if ((Invoke-SetupTest $root) -eq 0) {throw 'recovery guard'}
    Remove-Item -LiteralPath "$root\display-recovery.bin"
    $setup=Join-Path $build 'SandboxSetup-v4.0.0-preview.1.exe'
    if ((Invoke-SetupTest $root '/TASKS=switcher,startup') -ne 0) {throw 'upgrade'}
    if ((Get-Content "$root\release-channel.txt") -ne 'v4.0.0-preview.1'){throw 'channel switch'}
    $setup=Join-Path $build 'SandboxSetup-v4.0.0.exe'
    if ((Invoke-SetupTest $root) -ne 0 -or (Get-Content "$root\release-channel.txt") -ne 'v4.0.0') {throw 'return to stable'}
    if ((Get-Content "$root\AeroPanel.ini.rules") -ne 'rules' -or (Get-Content "$root\AeroPanel.ini") -ne 'settings'){throw 'settings lost'}
    if (!(Test-Path "$root\Plugins\AeroResolutionSwitcher.dll")) {throw 'lost plugin'}
    $result=Invoke-SetupTest "$root-other"
    if(Test-Path "$root-other\AeroPanel.exe"){throw 'duplicate'}
    if ((Get-ChildItem -LiteralPath $root -Filter AeroPanel.exe -Recurse).Count -ne 1){throw 'not unique'}
    'PASS install, registration, recovery guard, upgrade, settings, duplicate prevention'
} finally {
    if (Test-Path "$root\unins000.exe"){
        Start-Process -FilePath "$root\unins000.exe" -ArgumentList '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART' -WindowStyle Hidden -Wait
    }
}
if((Test-Path "$root\AeroPanel.exe") -or (Test-Path $key)){throw 'uninstall failed'}
if ((Get-Content "$root\AeroPanel.ini.rules") -ne 'rules'){throw 'rules removed'}
'PASS uninstall, saved rules'
