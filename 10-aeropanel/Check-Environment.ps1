param([string]$PawnIOInstaller, [switch]$OpenPawnIODownload, [switch]$DownloadMissing)
$ErrorActionPreference = 'Stop'

$identity = [Security.Principal.WindowsIdentity]::GetCurrent()
$principal = [Security.Principal.WindowsPrincipal]::new($identity)
$admin = $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
$performanceGroup = [Security.Principal.SecurityIdentifier]::new('S-1-5-32-559')
$performanceUser = $principal.IsInRole($performanceGroup)

function ShowEnvironment {
    try {
        $driver = Get-CimInstance Win32_SystemDriver -Filter "Name='PawnIO'"
        $driverState = if ($driver) { $driver.State } else { 'Not registered' }
    } catch {
        $driverState = 'Unknown'
        Write-Warning "Unable to query PawnIO: $($_.Exception.Message)"
    }
    [pscustomobject]@{
        WindowsBuild = [Environment]::OSVersion.Version.Build
        Is64BitOS = [Environment]::Is64BitOperatingSystem
        Administrator = $admin
        PerformanceLogUsers = $performanceUser
        PresentMonPermission = if ($admin -or $performanceUser) { 'Eligible' } else { 'Missing' }
        PawnIO = $driverState
    } | Format-List | Out-Host
    if (-not ($admin -or $performanceUser)) {
        Write-Host 'For frame capture, exit AeroPanel and run AeroPanel.exe as administrator, or ask an administrator to grant Performance Log Users membership and sign in again.'
    }
    if ($driverState -eq 'Not registered') {
        Write-Host 'For low-level hardware sensors, download PawnIO from https://pawnio.eu/. Hardware support varies by CPU and motherboard.'
    }
    return $driverState
}

$state = ShowEnvironment
if ($OpenPawnIODownload) { Start-Process 'https://pawnio.eu/' }
function AssertPawnIOSignature([string]$Path) {
    $signature = Get-AuthenticodeSignature -LiteralPath $Path
    if ($signature.Status -ne 'Valid' -or
        $signature.SignerCertificate.GetNameInfo([Security.Cryptography.X509Certificates.X509NameType]::SimpleName, $false) -ne 'namazso.eu') {
        throw 'Expected a valid Authenticode signature from namazso.eu. Download the installer from https://pawnio.eu/.'
    }
}

if ($DownloadMissing -and -not $PawnIOInstaller -and $state -eq 'Not registered') {
    $releasePath = 'github.com/namazso/PawnIO.Setup/releases/download/2.2.0/PawnIO_setup.exe'
    $expected = '1f519a22e47187f70a1379a48ca604981c4fcf694f4e65b734aaa74a9fba3032'
    $downloadDir = Join-Path ([IO.Path]::GetTempPath()) ('AeroPanel-PawnIO-' + [guid]::NewGuid())
    New-Item -ItemType Directory -Path $downloadDir | Out-Null
    $download = Join-Path $downloadDir 'PawnIO_setup.exe'
    $sources = @("https://api.gitproxy.dev/$releasePath", "https://$releasePath")
    foreach ($source in $sources) {
        try {
            Write-Host "Downloading PawnIO from $source"
            Invoke-WebRequest -Uri $source -UseBasicParsing -OutFile $download -TimeoutSec 30
            if ((Get-FileHash -LiteralPath $download -Algorithm SHA256).Hash -ne $expected) {
                throw 'PawnIO installer SHA-256 mismatch.'
            }
            AssertPawnIOSignature $download
            break
        } catch {
            if (Test-Path -LiteralPath $download) { Remove-Item -LiteralPath $download -Force }
            if ($source -eq $sources[-1]) { throw }
            Write-Warning 'Accelerated download failed. Trying official GitHub instead.'
        }
    }
    Write-Host "Verified installer: $download"
    if ((Read-Host 'Open the PawnIO installer now? [y/N]') -eq 'y') { $PawnIOInstaller = $download }
}

if ($PawnIOInstaller) {
    $installer = Get-Item -LiteralPath $PawnIOInstaller
    if ($installer.PSIsContainer -or $installer.Extension -ne '.exe') {
        throw 'Specify the official PawnIO Windows installer executable.'
    }
    AssertPawnIOSignature $installer.FullName
    $process = Start-Process -FilePath $installer.FullName -Verb RunAs -PassThru -Wait
    if ($process.ExitCode -eq 3010) { Write-Host 'Installation requires a Windows restart.' }
    elseif ($process.ExitCode -ne 0) { throw "PawnIO installer exited with code $($process.ExitCode)." }
    $null = ShowEnvironment
    Write-Host 'Restart AeroPanel to reload the hardware sensor reader.'
}
