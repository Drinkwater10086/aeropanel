param([string]$PawnIOInstaller, [switch]$OpenPawnIODownload)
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
    } | Format-List
    if (-not ($admin -or $performanceUser)) {
        Write-Host 'For frame capture, exit AeroPanel and run AeroPanel.exe as administrator, or ask an administrator to grant Performance Log Users membership and sign in again.'
    }
    if ($driverState -eq 'Not registered') {
        Write-Host 'For low-level hardware sensors, download PawnIO from https://pawnio.eu/. Hardware support varies by CPU and motherboard.'
    }
}

ShowEnvironment
if ($OpenPawnIODownload) { Start-Process 'https://pawnio.eu/' }
if ($PawnIOInstaller) {
    $installer = Get-Item -LiteralPath $PawnIOInstaller
    if ($installer.PSIsContainer -or $installer.Extension -ne '.exe') {
        throw 'Specify the official PawnIO Windows installer executable.'
    }
    $signature = Get-AuthenticodeSignature -LiteralPath $installer.FullName
    if ($signature.Status -ne 'Valid' -or
        $signature.SignerCertificate.GetNameInfo([Security.Cryptography.X509Certificates.X509NameType]::SimpleName, $false) -ne 'namazso.eu') {
        throw 'Expected a valid Authenticode signature from namazso.eu. Download the installer from https://pawnio.eu/.'
    }
    $process = Start-Process -FilePath $installer.FullName -Verb RunAs -PassThru -Wait
    if ($process.ExitCode -eq 3010) { Write-Host 'Installation requires a Windows restart.' }
    elseif ($process.ExitCode -ne 0) { throw "PawnIO installer exited with code $($process.ExitCode)." }
    ShowEnvironment
    Write-Host 'Restart AeroPanel to reload the hardware sensor reader.'
}
