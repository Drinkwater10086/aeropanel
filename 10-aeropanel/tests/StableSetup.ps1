param([string]$Tag='v4.2.5',[string]$PreviousPreview='v4.2.5-preview.1',[string]$PreviousPreviewExe)
$ErrorActionPreference='Stop'
$build=Join-Path (Split-Path $PSScriptRoot) '.build'
$root=Join-Path $build ('stable-smoke-'+[guid]::NewGuid().ToString('N'))
$key='HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\AeroPanel.Setup.Sandbox_is1'
if(Test-Path $key){throw 'Existing sandbox installation; refusing overwrite'}
function RunSetup($exe,$tasks){
    $args='/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /DIR="'+$root+'" /LOG="'+$root+'.log" '+$tasks
    (Start-Process -FilePath $exe -ArgumentList $args -Wait -PassThru -WindowStyle Hidden).ExitCode
}
function Hash($file){(Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash}
function ManifestTag($file){(Get-Content -LiteralPath $file -Raw|ConvertFrom-Json).tag}
$preview=Join-Path $build "SandboxSetup-$PreviousPreview.exe"
$stable=Join-Path $build "SandboxSetup-$Tag.exe"
try {
    if((RunSetup $preview '/TASKS=!switcher,!startup,!desktop') -ne 0){throw 'fresh preview smoke failed'}
    if((Get-Content -LiteralPath "$root\release-channel.txt") -ne $PreviousPreview -or (Test-Path "$root\Plugins\AeroResolutionSwitcher.dll") -or (Test-Path "$root\Plugins\AeroProcessManager.exe")){throw 'fresh install marker/plugins invalid'}
    'PASS fresh install: plugins not auto-installed'
    New-Item -ItemType Directory -Force "$root\Plugins"|Out-Null
    'old plugin fixture'|Set-Content -LiteralPath "$root\Plugins\AeroProcessManager.exe"
    '{"tag":"AeroProcessManager-v1.1.1","abi":1,"arch":"x64"}'|Set-Content -LiteralPath "$root\Plugins\AeroProcessManager.json" -Encoding ascii
    if($PreviousPreviewExe){Copy-Item -LiteralPath $PreviousPreviewExe -Destination "$root\AeroPanel.exe" -Force}
    '[Capture]','Enabled=1','[Sensors]','Timing_4=1'|Set-Content -LiteralPath "$root\AeroPanel.ini" -Encoding ascii
    'fixture rules'|Set-Content -LiteralPath "$root\AeroPanel.ini.rules"
    '[Rules]','Count=0'|Set-Content -LiteralPath "$root\Plugins\ProcessRules.ini"
    $config=Hash "$root\AeroPanel.ini";$rules=Hash "$root\AeroPanel.ini.rules";$processRules=Hash "$root\Plugins\ProcessRules.ini"
    'pending'|Set-Content -LiteralPath "$root\display-recovery.bin"
    if((RunSetup $stable '/TASKS=switcher') -eq 0){throw 'recovery guard accepted upgrade'}
    Remove-Item -LiteralPath "$root\display-recovery.bin"
    'PASS active recovery record blocks upgrade'
    if((RunSetup $stable '/TASKS=switcher,!startup,!desktop') -ne 0){throw 'stable upgrade failed'}
    if((Get-Content -LiteralPath "$root\release-channel.txt") -ne $Tag -or (Hash "$root\AeroPanel.exe") -ne (Hash "$build\AeroPanel.exe") -or (Hash "$root\AeroPanel.ini") -ne $config -or (Hash "$root\AeroPanel.ini.rules") -ne $rules -or (Hash "$root\Plugins\ProcessRules.ini") -ne $processRules){throw 'upgrade marker/binary/config mismatch'}
    $sw=Join-Path $root 'Plugins\AeroResolutionSwitcher.dll';$meta=Join-Path $root 'Plugins\plugin.json'
    if((Hash $sw) -ne (Hash "$build\Plugins\AeroResolutionSwitcher.dll") -or (ManifestTag $meta) -ne 'AeroResolutionSwitcher-v1.0.2'){throw 'wrong stable switcher'}
    if((Hash "$root\Plugins\AeroProcessManager.exe") -ne (Hash "$build\Plugins\AeroProcessManager.exe") -or (ManifestTag "$root\Plugins\AeroProcessManager.json") -ne 'AeroProcessManager-v1.1.2'){throw 'wrong stable manager'}
    if(!(Test-Path "$root\runtime\board-voltage\BoardVoltage.exe")){throw 'hardware helper missing'}
    'PASS preview-to-stable, plugin manifest and verified binaries, settings and rules retained'
    $saved=Hash $sw;$savedMeta=Hash $meta;Remove-Item -LiteralPath $meta
    if((RunSetup $stable '/TASKS=!switcher,!startup,!desktop') -ne 0 -or (Hash $sw) -ne $saved -or (Hash $meta) -ne $savedMeta){throw 'trusted DLL manifest repair failed'}
    'PASS missing manifest repaired only with matching stable DLL hash'
    [IO.File]::AppendAllText($sw,'fixture-existing-plugin');$saved=Hash $sw;Remove-Item -LiteralPath $meta
    if((RunSetup $stable '/TASKS=switcher,!startup,!desktop') -ne 0 -or (Hash $sw) -ne $saved -or (Test-Path $meta)){throw 'unknown DLL was mislabeled'}
    'PASS unknown existing DLL not relabeled'
    '{"tag":"AeroResolutionSwitcher-v1.0.3-preview.1","abi":1,"arch":"x86"}'|Set-Content -LiteralPath $meta -Encoding ascii;$savedMeta=Hash $meta
    if((RunSetup $stable '/TASKS=switcher,!startup,!desktop') -ne 0 -or (Hash $sw) -ne $saved -or (Hash $meta) -ne $savedMeta){throw 'existing preview plugin was overwritten'}
    'PASS existing independently installed preview plugin preserved'
} finally {
    if(Test-Path -LiteralPath "$root\unins000.exe"){
        $result=Start-Process -FilePath "$root\unins000.exe" -ArgumentList '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART' -Wait -PassThru -WindowStyle Hidden
        if($result.ExitCode -ne 0){throw 'sandbox uninstall failed'}
    }
}
if((Test-Path $key) -or (Test-Path -LiteralPath "$root\AeroPanel.exe")){throw 'sandbox cleanup failed'}
if((Hash "$root\AeroPanel.ini.rules") -ne $rules){throw 'rules lost on uninstall'}
'PASS isolated uninstall and rules retained'