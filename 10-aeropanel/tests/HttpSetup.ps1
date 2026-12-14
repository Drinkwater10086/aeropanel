param([int]$Port)
$ErrorActionPreference='Stop'
Import-Module "$PSHOME\Modules\Microsoft.PowerShell.Utility\Microsoft.PowerShell.Utility.psd1" -Force
$ProgressPreference='SilentlyContinue'
$base="http://127.0.0.1:$Port"
$build=Join-Path (Split-Path $PSScriptRoot) '.build'
$root=Join-Path $build ('web-test-'+[guid]::NewGuid())
$key='HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\AeroPanel.Setup.Sandbox_is1'
if(Test-Path $key){throw 'Existing sandbox installation'}
function Invoke-RestMethod($Uri,$Headers,$TimeoutSec,[switch]$UseBasicParsing) {
    if(!$Uri.StartsWith('https://api.github.com/')){throw "Unexpected endpoint $Uri"}
    Microsoft.PowerShell.Utility\Invoke-RestMethod -Uri ($base+([uri]$Uri).PathAndQuery) -UseBasicParsing -TimeoutSec 10
}
function Invoke-WebRequest($Uri,$TimeoutSec,$OutFile,[switch]$UseBasicParsing) {
    if(!$Uri.StartsWith('https://api.gitproxy.dev/')){throw "Unexpected package endpoint $Uri"}
    Microsoft.PowerShell.Utility\Invoke-WebRequest -Uri ($base+([uri]$Uri).PathAndQuery) -UseBasicParsing -OutFile $OutFile -TimeoutSec 30
}
$first=Join-Path $build 'http-first-setup.exe'
$update=Join-Path $root 'Start-AeroPanel.ps1'
$dll=Join-Path $root 'Plugins\AeroResolutionSwitcher.dll'
try {
    $release=Invoke-RestMethod 'https://api.github.com/repos/Drinkwater10086/aeropanel/releases/latest'
    Invoke-WebRequest -Uri "https://api.gitproxy.dev/github.com/Drinkwater10086/aeropanel/releases/download/v4.0.0/$($release.assets[0].name)" -OutFile $first
    if((Get-FileHash $first).Hash -ne (Get-FileHash "$build\SandboxSetup-v4.0.0.exe").Hash){throw 'Bad download'}
    $p=Start-Process $first -ArgumentList ('/VERYSILENT /NORESTART /SUPPRESSMSGBOXES /TASKS=startup /DIR="'+$root+'"') -PassThru -WindowStyle Hidden -Wait
    if($p.ExitCode -or !(Test-Path "$root\startup.test")){throw 'Install failed'}
    'PASS initial HTTP setup'
    foreach($channel in 'Stable','Preview','Stable'){
        & $update -Plugin Install -Channel $channel
        $meta=Get-Content "$root\Plugins\plugin.json" -Raw|ConvertFrom-Json
        if(($meta.tag -like '*preview*') -ne ($channel -eq 'Preview')){throw 'Plugin channel failed'}
        $env:AEROPANEL_TEST_DLL=$dll
        & "$build\SuiteTests.exe"
        if($LASTEXITCODE){throw 'Plugin integration failed'}
    }
    & $update -Plugin Remove
    if(Test-Path $dll){throw 'Removal failed'}
    foreach($channel in 'Preview','Stable'){
        & $update -Channel $channel
        $tag=(Get-Content "$root\release-channel.txt" -Raw).Trim()
        if(($tag -like '*preview*') -ne ($channel -eq 'Preview')){throw "Update failed $tag"}
        if(!(Test-Path "$root\startup.test") -or (Test-Path $dll)){throw 'Unwanted settings change'}
        "PASS app $tag, startup retained, plugin still removed"
    }
} finally {
    if(Test-Path "$root\unins000.exe"){
        Start-Process "$root\unins000.exe" -ArgumentList '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART' -WindowStyle Hidden -Wait
    }
    if(Test-Path $first){Remove-Item -LiteralPath $first}
}
if((Test-Path "$root\AeroPanel.exe") -or (Test-Path $key)){throw 'Uninstall failed'}
'PASS HTTP scenario'
