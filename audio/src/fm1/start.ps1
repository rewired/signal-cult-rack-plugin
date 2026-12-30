param([string]$RackHome='D:\Program Files\VCV',[string]$ProbePackage,[string]$Patch,[switch]$Reopen,[switch]$TrustTransferTest)
$ErrorActionPreference = 'Stop'
$base = (Resolve-Path "$PSScriptRoot\..\..\..\build\fm1").Path
$session = "$base\profile"
if (!(Test-Path "$session\plugins-win-x64\SignalCult\plugin.dll")) { throw 'Run build.ps1 first' }
if ($ProbePackage) {
    $qa = "$base\qa"
    if ($TrustTransferTest) {
        if (!$Reopen) {throw 'Use -Reopen with -TrustTransferTest'}
        $qa=Join-Path $base ('transfer-'+[guid]::NewGuid().ToString('N'))
        Write-Output "Fresh profile $qa"
    }
    if (!$Reopen -or $TrustTransferTest) {
        New-Item -ItemType Directory -Force "$qa\plugins-win-x64\SignalCult" | Out-Null
        Copy-Item "$session\plugins-win-x64\SignalCult\*" "$qa\plugins-win-x64\SignalCult" -Recurse -Force
    }
    $session=$qa
    Set-Content "$session\settings.json" '{"checkUpdates":false,"showTipsOnLaunch":false,"preferDarkPanels":false,"threads":1,"pixelRatio":1.0,"windowSize":[1024.0,720.0],"windowMaximized":false}' -Encoding ascii
}
$old = $env:SC_FM1_PROBE
$oldTransfer=$env:SC_ACCEPT_TEST
$oldReopen = $env:SC_REOPEN
try {
    $env:SC_ACCEPT_TEST=$null
    $env:SC_FM1_PROBE = $null
    if ($ProbePackage) { $env:SC_FM1_PROBE = (Resolve-Path $ProbePackage).Path }
    $fixture = "$base\probe.json"
    if ($Patch) { $fixture = (Resolve-Path $Patch).Path }
    if ($Reopen -and $ProbePackage) {
        $env:SC_REOPEN='1'
        $fixture = (Resolve-Path "$base\qa\restore.vcv").Path
        if($TrustTransferTest){$env:SC_ACCEPT_TEST="1"}
    } else { $env:SC_REOPEN=$null }
    $options = @{
        FilePath = "$RackHome\Rack.exe"
        WorkingDirectory = $RackHome
        ArgumentList = "-u `"$session`" -s `"$RackHome`" `"$fixture`""
        PassThru = $true
    }
    if ($ProbePackage) { $options.WindowStyle = 'Hidden' }
    $proc = Start-Process @options
    if ($ProbePackage) {
        if (!$proc.WaitForExit(60000)) { $proc.Kill(); throw 'Probe timed out' }
        $report = Get-Content "$session\log.txt" | Select-String 'FM1 probe|FM1 capture'
        $report
        if (!(Select-String -Quiet -Path "$session\log.txt" -Pattern 'FM1 controls 41 keys 7 dials capture 1')) { throw 'Panel check failed' }
        if (!(Select-String -Quiet -Path "$session\log.txt" -Pattern 'Pocketport bindings 53/53')) { throw 'Assignment recall failed' }
        if ($TrustTransferTest -and !(Select-String -Quiet -Path "$session\log.txt" -Pattern 'Pocketport portable waiting=1 started=1')) {throw 'Transfer failed'}
        if (!$Reopen -and !(Select-String -Quiet -Path "$session\log.txt" -Pattern 'Pocketport MIDI routing PASS')) {throw 'MIDI route check failed'}
        if ($proc.ExitCode -ne 0 -or (!$Reopen -and ($report.Count -ne 3 -or "$report" -notmatch 'LCD [1-9]\d*, L ([\d.]+) V, R ([\d.]+) V' -or [double]$Matches[1] -le 0 -or [double]$Matches[2] -le 0))) { throw 'Rack probe failed' }
        if ($Reopen -and $report.Count -ne 2) { throw 'Restore failed' }
    }
} finally { $env:SC_ACCEPT_TEST = $oldTransfer; $env:SC_FM1_PROBE = $old; $env:SC_REOPEN = $oldReopen }
