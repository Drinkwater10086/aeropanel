param(
    [Parameter(Mandatory)][string]$RuntimeRoot,
    [Parameter(Mandatory)][ValidatePattern('^v\d+\.\d+\.\d+(-preview\.\d+)?$')][string]$Tag,
    [string]$PluginVersion='1.0.0',
    [string]$Compiler="$PSScriptRoot\.build\inno\ISCC.exe",
    [switch]$Smoke
)
$ErrorActionPreference='Stop'
$build=Join-Path $PSScriptRoot '.build'
$runtime=(Resolve-Path -LiteralPath $RuntimeRoot).Path
$exe=Get-Item -LiteralPath (Join-Path $build 'AeroPanel.exe')
if ($exe.VersionInfo.FileVersion -ne ($Tag.Substring(1) -split '-')[0]) {throw 'Tag and EXE version disagree'}
$isl=Join-Path $build 'ChineseSimplified.isl'
if (!(Test-Path $isl)) {
    Invoke-WebRequest -UseBasicParsing -Uri 'https://cdn.jsdelivr.net/gh/kira-96/Inno-Setup-Chinese-Simplified-Translation@master/ChineseSimplified.isl' -OutFile $isl
}
if ((Get-FileHash -LiteralPath $isl).Hash -ne 'BF0751FA176569C6FAA2F6E17ED2734617BEF325D5CC06EAE030FDD0258EE778'){throw 'Unexpected language file'}
& "$PSScriptRoot\Package-Switcher.ps1" -Version $PluginVersion
Set-Content -LiteralPath "$build\release-channel.txt" -Value $Tag -Encoding ascii
$output="AeroPanel-$Tag-Setup"
$options=@("/DTag=$Tag","/DRuntimeRoot=$runtime")
if ($Smoke) {$options+='/DSmoke';$output="SandboxSetup-$Tag"}
& $Compiler /Q @options "/DOutput=$output" "$PSScriptRoot\AeroPanel.iss"
if ($LASTEXITCODE) {throw 'Inno Setup failed'}
Get-FileHash -LiteralPath "$build\$output.exe"
