# Check real session transitions separately from the fresh-process benchmark.
param([ValidateRange(1,10)][int]$Cycles=2)
$ErrorActionPreference='Stop'
Add-Type -Path "$PSScriptRoot\BenchWindows.cs"
$p=Start-Process -FilePath "$PSScriptRoot\Pulse.exe" -PassThru
function Read-PulseFootprint([string]$view){
    Start-Sleep -Seconds 3
    $p.Refresh()
    if($p.HasExited -or !$p.Responding){throw 'Pulse stopped responding'}
    [pscustomobject]@{
        Cycle=$i
        View=$view
        State=[BenchWindows]::State($hwnd)
        ResidentMiB=[Math]::Round($p.WorkingSet64/1MB,2)
        PrivateMiB=[Math]::Round($p.PrivateMemorySize64/1MB,2)
        Handles=$p.HandleCount
    }
}
try {
    [void]$p.WaitForInputIdle(5000)
    $p.Refresh()
    $hwnd=$p.MainWindowHandle
    $samples=foreach($i in 1..$Cycles){
        Read-PulseFootprint 'Performance'
        foreach($tab in 'Tasks','Performance','RAM details','CPU details','Performance'){
            $children=[BenchWindows]::List($p.Id,$hwnd)
            if($children -notmatch "(?im)^(\d+) Open Button $tab\s*$"){throw "Missing $tab"}
            [void][BenchWindows]::PostMessage([IntPtr][int]$Matches[1],0xf5,[IntPtr]::Zero,[IntPtr]::Zero)
            Read-PulseFootprint $tab
        }
        [void][BenchWindows]::ShowWindowAsync($hwnd,6)
        Read-PulseFootprint 'Minimized'
        [void][BenchWindows]::ShowWindowAsync($hwnd,9)
    }
    $samples | Export-Csv "$PSScriptRoot\session-memory.csv" -NoTypeInformation
    $samples | Format-Table
}finally{
    if(!$p.HasExited){[void]$p.CloseMainWindow()}
    $p.Dispose()
}
