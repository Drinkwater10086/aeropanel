param([switch]$CheckOnly,[switch]$Enable,[switch]$Disable,[switch]$Status)
$ErrorActionPreference='Stop'
$root=$PSScriptRoot
$parent=Split-Path $root
if((Split-Path $parent -Leaf) -eq 'versions' -and (Split-Path $root -Leaf) -match '^v\d+\.\d+\.\d+(-preview\.\d+)?$'){
 $root=Split-Path $parent
}
if($Enable -or $Disable -or $Status){
 try {
  $task='AeroPanel Startup'
  $existing=Get-ScheduledTask -TaskName $task -ErrorAction SilentlyContinue
  if($Status){if($existing -and $existing.State -ne 'Disabled'){exit 0}; exit 1}
  if($Disable){
   if($existing){Unregister-ScheduledTask -TaskName $task -Confirm:$false}
   exit 0
  }
  $user=[Security.Principal.WindowsIdentity]::GetCurrent().Name
  $arguments='-NoProfile -WindowStyle Hidden -ExecutionPolicy Bypass -File "'+$PSCommandPath+'"'
  $action=New-ScheduledTaskAction -Execute "$env:SystemRoot\System32\WindowsPowerShell\v1.0\powershell.exe" -Argument $arguments -WorkingDirectory $PSScriptRoot
  $trigger=New-ScheduledTaskTrigger -AtLogOn -User $user
  $principal=New-ScheduledTaskPrincipal -UserId $user -LogonType Interactive -RunLevel Highest
  $settings=New-ScheduledTaskSettingsSet -ExecutionTimeLimit ([TimeSpan]::Zero) -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries
  Register-ScheduledTask -TaskName $task -Action $action -Trigger $trigger -Principal $principal -Settings $settings -Force | Out-Null
  exit 0
 } catch {
  Write-Error -ErrorAction Continue $_
  exit 2
 }
}

$active=Get-Item -LiteralPath (Join-Path $root 'AeroPanel.exe')
$current=[version]$active.VersionInfo.FileVersion
$versions=Join-Path $root 'versions'
if(Test-Path -LiteralPath $versions -PathType Container){
 foreach($folder in Get-ChildItem -LiteralPath $versions -Directory){
  if($folder.Name -notmatch '^v(\d+\.\d+\.\d+)$'){continue}
  $version=[version]$Matches[1]
  if($version -le $current){continue}
  $exe=Get-Item -LiteralPath (Join-Path $folder.FullName 'AeroPanel.exe') -ErrorAction SilentlyContinue
  if($exe -and $exe.VersionInfo.FileVersion -eq $version.ToString()){
   $active=$exe
   $current=$version
  }
 }
}
if($CheckOnly){$active.FullName;return}
if(!(Get-Process AeroPanel -ErrorAction SilentlyContinue)){
 Start-Process -FilePath $active.FullName -WorkingDirectory $active.DirectoryName -WindowStyle Hidden
}

# Explorer creates a separate tray entry for each versioned executable path.
$trayRoot='HKCU:\Control Panel\NotifyIconSettings'
for($attempt=0;$attempt -lt 10;++$attempt){
 try {
  $entries=@(Get-ChildItem -LiteralPath $trayRoot -ErrorAction Stop | ForEach-Object {
   Get-ItemProperty -LiteralPath $_.PSPath -ErrorAction SilentlyContinue
  } | Where-Object {$_.ExecutablePath -eq $active.FullName})
  if($entries.Count){
   foreach($entry in $entries){
    if($entry.IsPromoted -ne 1){
     New-ItemProperty -LiteralPath $entry.PSPath -Name IsPromoted -PropertyType DWord -Value 1 -Force -ErrorAction Stop | Out-Null
    }
   }
   break
  }
 } catch {
  Write-Verbose "Explorer tray preference unavailable: $($_.Exception.Message)"
 }
 if($attempt -lt 9){Start-Sleep -Seconds 1}
}
