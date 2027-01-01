param(
    [Parameter(Mandatory)][string]$RuntimeRoot,
    [Parameter(Mandatory)][ValidatePattern('^v\d+\.\d+\.\d+(-preview\.\d+)?$')][string]$Tag,
    [string]$PluginVersion='1.0.2',
    [string]$SwitcherPackage,
    [string]$ProcessManagerPackage,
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
# Main-product releases must bundle the exact independently published plugins,
# not relabel the DLL built from the current (possibly preview) source tree.
$index = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'channels.json') -Raw | ConvertFrom-Json
$payload = [Convert]::FromBase64String($index.payload)
$publicKey = [regex]::Match((Get-Content -LiteralPath (Join-Path $PSScriptRoot 'Start-AeroPanel.ps1') -Raw), '<RSAKeyValue><Modulus>[^<]+</Modulus><Exponent>[^<]+</Exponent></RSAKeyValue>').Value
if (!$publicKey) { throw 'Missing update index public key' }
$rsa = [Security.Cryptography.RSACryptoServiceProvider]::new()
$rsa.PersistKeyInCsp = $false
try {
    $rsa.FromXmlString($publicKey)
    if (!$rsa.VerifyData($payload,'SHA256',[Convert]::FromBase64String($index.signature))) { throw 'Invalid signed update index' }
} finally { $rsa.Dispose() }
$releases = ([Text.Encoding]::UTF8.GetString($payload) | ConvertFrom-Json).releases
Add-Type -AssemblyName System.IO.Compression.FileSystem
function Copy-PublishedPlugin($package,$tag,$arch,$binary,$manifestPath) {
    $assetName="$tag-win-x64.zip"
    if (!$package) { $package=Join-Path $build $assetName }
    if ((Split-Path $package -Leaf) -cne $assetName) { throw "Wrong package name: $assetName" }
    $entry=@($releases | Where-Object { !$_.draft -and $_.tag_name -ceq $tag })
    if ($entry.Count -ne 1) { throw "Missing unique signed release: $tag" }
    $asset=@($entry[0].assets | Where-Object { $_.name -ceq $assetName })
    if ($asset.Count -ne 1 -or $asset[0].digest -ne ('sha256:'+(Get-FileHash -LiteralPath $package -Algorithm SHA256).Hash)) { throw "Package digest mismatch: $assetName" }
    $zip=[IO.Compression.ZipFile]::OpenRead((Resolve-Path -LiteralPath $package).Path)
    try {
        $meta=$zip.GetEntry('plugin.json');$file=$zip.GetEntry($binary)
        if (!$meta -or !$file -or $zip.Entries.Count -ne 2) { throw "Unexpected archive members: $assetName" }
        $reader=[IO.StreamReader]::new($meta.Open())
        try { $json=$reader.ReadToEnd() | ConvertFrom-Json } finally { $reader.Dispose() }
        if ($json.tag -cne $tag -or $json.abi -ne 1 -or $json.arch -cne $arch) { throw "Invalid plugin manifest: $tag" }
        New-Item -ItemType Directory -Force -Path (Join-Path $build 'Plugins'),(Split-Path $manifestPath) | Out-Null
        [IO.Compression.ZipFileExtensions]::ExtractToFile($meta,$manifestPath,$true)
        [IO.Compression.ZipFileExtensions]::ExtractToFile($file,(Join-Path $build "Plugins\$binary"),$true)
    } finally { $zip.Dispose() }
}
Copy-PublishedPlugin $SwitcherPackage "AeroResolutionSwitcher-v$PluginVersion" 'x86' 'AeroResolutionSwitcher.dll' (Join-Path $build 'Plugins\plugin.json')
Copy-PublishedPlugin $ProcessManagerPackage 'AeroProcessManager-v1.1.2' 'x64' 'AeroProcessManager.exe' (Join-Path $build 'AeroProcessManager-v1.1.2\plugin.json')
Set-Content -LiteralPath "$build\release-channel.txt" -Value $Tag -Encoding ascii
$output="AeroPanel-$Tag-Setup"
$switcherDigest=(Get-FileHash -LiteralPath (Join-Path $build 'Plugins\AeroResolutionSwitcher.dll') -Algorithm SHA256).Hash
$options=@("/DTag=$Tag","/DRuntimeRoot=$runtime","/DSwitcherDigest=$switcherDigest")
if ($Smoke) {$options+='/DSmoke';$output="SandboxSetup-$Tag"}
& $Compiler /Q @options "/DOutput=$output" "$PSScriptRoot\AeroPanel.iss"
if ($LASTEXITCODE) {throw 'Inno Setup failed'}
Get-FileHash -LiteralPath "$build\$output.exe"
