$ErrorActionPreference='Stop'
$project=Split-Path $PSScriptRoot
$taskName='AeroPanel Startup Test '+[guid]::NewGuid()
$folder=Join-Path $env:ProgramFiles $taskName
$report=Join-Path $project '.build\startup-report.txt'
$user=[Security.Principal.WindowsIdentity]::GetCurrent().Name
$before=(Get-ScheduledTask -TaskName 'AeroPanel Startup').Actions.Arguments
$script=Join-Path $folder 'Start-InstalledAeroPanel.ps1'
New-Item -ItemType Directory -Path $folder | Out-Null
try {
    $contents=(Get-Content (Join-Path $project 'Start-InstalledAeroPanel.ps1') -Raw).Replace("'AeroPanel Startup'","'$taskName'").Replace("'AeroPanel.lnk'","'$taskName.lnk'")
    $contents | Set-Content -LiteralPath $script -Encoding UTF8
    foreach($switch in '-Enable','-Status','-Enable','-Disable'){
        & "$env:SystemRoot\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File $script $switch
        if($LASTEXITCODE){throw "$switch returned $LASTEXITCODE"}
        $found=@(Get-ScheduledTask -TaskName $taskName -ErrorAction SilentlyContinue)
        if($switch -eq '-Disable'){
            if($found.Count){throw 'Task still present'}
        } elseif ($found.Count -ne 1 -or $found[0].Actions.WorkingDirectory -ne $folder -or $found[0].Principal.RunLevel -ne 'Highest' -or $found[0].State -ne 'Ready') {throw 'Unexpected registration'}
    }
    if((Get-ScheduledTask -TaskName 'AeroPanel Startup').Actions.Arguments -ne $before){throw 'Existing task changed'}
    'PASS enable, status, repeat enable, disable, original unchanged'|Set-Content $report
} catch { $_|Out-String|Set-Content $report;throw }
finally {
    if(Get-ScheduledTask -TaskName $taskName -ErrorAction SilentlyContinue){Unregister-ScheduledTask -TaskName $taskName -Confirm:$false}
    if(Test-Path -LiteralPath $script){Remove-Item -LiteralPath $script}
    [IO.Directory]::Delete($folder,$false)
}
