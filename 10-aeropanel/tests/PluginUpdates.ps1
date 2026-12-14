$ErrorActionPreference='Stop'
$project=Split-Path $PSScriptRoot
$build=Join-Path $project '.build'
$testDir=Join-Path $build ('plugin-test-'+[guid]::NewGuid())
New-Item -ItemType Directory -Path $testDir | Out-Null
$scriptPath=Join-Path $testDir 'Start-AeroPanel.ps1'
Copy-Item (Join-Path $project 'Start-AeroPanel.ps1') $scriptPath
Copy-Item (Join-Path $build 'AeroPanel.exe') $testDir
$rules=Join-Path $testDir 'AeroPanel.ini.rules'
'keep' | Set-Content $rules
$dll=Join-Path $testDir 'Plugins\AeroResolutionSwitcher.dll'
$info=Join-Path $testDir 'Plugins\plugin.json'
$script:requests=0
function Invoke-RestMethod($Uri,$Headers,$TimeoutSec,[switch]$UseBasicParsing) {
    $script:requests++
    if ($Uri -like 'https://api.github.com/*') {throw 'simulated offline'}
    $data=Get-Content (Join-Path $build 'channels.json') -Raw | ConvertFrom-Json
    if ($badIndex) { $data.payload = 'ZmFrZQ==' }
    return $data
}
function Invoke-WebRequest($Uri,$TimeoutSec,$OutFile,[switch]$UseBasicParsing) {
    $script:requests++
    if ($badZip) { 'bad' | Set-Content $OutFile; return }
    if ($Uri -notlike 'https://api.gitproxy.dev/github.com/*') {throw 'GitHub blocked'}
    Copy-Item (Join-Path $build ($Uri.Split('/')[-1])) $OutFile
}
& $scriptPath -Plugin Install
if (!(Test-Path $dll) -or (Get-Content $info -Raw|ConvertFrom-Json).tag -ne 'AeroResolutionSwitcher-v1.0.0') { throw 'Install failed' }
& $scriptPath -Plugin Install -Channel Preview
if ((Get-Content $info -Raw|ConvertFrom-Json).tag -ne 'AeroResolutionSwitcher-v1.0.1-preview.1') {throw 'Update failed'}
$badIndex=$true
try { & $scriptPath -Plugin Install; throw 'Invalid index accepted' } catch { if ($_.Exception.Message -notlike 'No verified*') {throw} }
$badIndex=$false
$badZip=$true
try { & $scriptPath -Plugin Install; throw 'Invalid zip accepted' } catch { if ($_.Exception.Message -notlike '*SHA-256 mismatch*') {throw} }
if ((Get-Content $info -Raw|ConvertFrom-Json).tag -ne 'AeroResolutionSwitcher-v1.0.1-preview.1') {throw 'Lost plugin'}
$before=$script:requests
& $scriptPath -Plugin Remove
if ((Test-Path $dll) -or (Test-Path $info) -or (Get-Content $rules) -ne 'keep' -or $before -ne $script:requests) {throw 'Offline removal failed'}
'PASS: blocked GitHub, stable install, preview update, bad signature, bad digest, offline removal, saved rules'
