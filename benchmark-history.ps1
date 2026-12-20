param([ValidateRange(12,600)][int]$Seconds=20)
$ErrorActionPreference='Stop'
Add-Type -Path "$PSScriptRoot\BenchWindows.cs"
$exe=Join-Path $PSScriptRoot "Pulse.exe"
$sha=(Get-FileHash $exe).Hash
$logical=[Environment]::ProcessorCount
$dest=Join-Path $PSScriptRoot "benchmark-history.csv"
if(Test-Path $dest){$dest=Join-Path $PSScriptRoot ("benchmark-history-"+(Get-Date -Format yyyyMMddHHmmss)+".csv")}
$cases=@(
    @{Ms=2000;Period=0}
    @{Ms=2000;Period=5}
    @{Ms=1000;Period=5}
    @{Ms=100;Period=5}
    @{Ms=10;Period=5}
    @{Ms=0;Period=0}
    @{Ms=0;Period=1}
    @{Ms=0;Period=5}
    @{Ms=0;Period=10}
    @{Ms=0;Period=5;Light=$true}
)
foreach($case in $cases){
    $cli=@('--benchmark',"--ms=$($case.Ms)")
    if($case.Period){$cli+="--history-seconds=$($case.Period)"}else{$cli+='--no-history'}
    if($case.Light){$cli+='--light'}
    $tray=$case.Ms -eq 0
    if($tray){$cli+='--tray'}
    $proc=Start-Process -FilePath $exe -ArgumentList $cli -PassThru
    $hwnd=[IntPtr]::Zero
    try{
        [void]$proc.WaitForInputIdle(5000)
        for($i=0;$i -lt 50;$i++){
            $proc.Refresh()
            $hwnd=$proc.MainWindowHandle
            if($hwnd -ne [IntPtr]::Zero){break}
            Start-Sleep -Milliseconds 100
        }
        if(!$hwnd){throw "No Pulse window"}
        if($tray){[void][BenchWindows]::ShowWindowAsync($hwnd,6)}
        Start-Sleep -Seconds 4
        $expected=if($tray){'Hidden'}else{'Open'}
        if([BenchWindows]::Counter($hwnd,12) -ne [int]$tray){throw "Unexpected tray state"}
        $first=[BenchWindows]::Counter($hwnd,10)
        $live=[BenchWindows]::Counter($hwnd,11)
        $proc.Refresh()
        $cpu=$proc.TotalProcessorTime.TotalMilliseconds
        $startCycles=[BenchWindows]::Cycles($proc.Handle)
        $clock=[Diagnostics.Stopwatch]::StartNew()
        $ram=for($i=0;$i -lt $Seconds;$i++){
            Start-Sleep -Seconds 1
            $proc.Refresh()
            if($proc.HasExited -or [BenchWindows]::State($hwnd) -ne $expected){throw "Window changed state"}
            $proc.WorkingSet64/1MB
        }
        $used=$proc.TotalProcessorTime.TotalMilliseconds-$cpu
        $cycles=[BenchWindows]::Cycles($proc.Handle)-$startCycles
        $elapsed=$clock.Elapsed.TotalMilliseconds
        $writes=[BenchWindows]::Counter($hwnd,10)-$first
        $updates=[BenchWindows]::Counter($hwnd,11)-$live
        if(($tray -and $updates) -or (!$tray -and !$updates) -or ([bool]$writes -ne [bool]$case.Period)){throw "Unexpected counters"}
        $row=[pscustomobject]@{
            View=if($tray){'Tray'}else{'Overview'}
            RefreshMs=$case.Ms
            RecordSeconds=$case.Period
            Groups=if(!$case.Period){'Off'}elseif($case.Light){'CPU+RAM'}else{'All'}
            LiveUpdates=$updates
            HistorySamples=$writes
            Seconds=[math]::Round($elapsed/1000,3)
            LogicalCPUs=$logical
            CpuMs=$used
            Cycles=$cycles
            CpuStatus=if($used){'Measured'}else{'No tick'}
            MachinePercent=if($used){[math]::Round(100*$used/$elapsed/$logical,6)}
            AvgResidentMiB=[math]::Round(($ram|Measure-Object -Average).Average,2)
            Build=$sha
        }
        $row|Export-Csv $dest -NoTypeInformation -Append
        $share=if($used){"$($row.MachinePercent)%"}else{'No tick'}
        "$($row.View) $($row.RefreshMs) ms / $($row.RecordSeconds) s $($row.Groups) - $updates updates, $writes samples, $share CPU, $cycles cycles, $($row.AvgResidentMiB) MiB"
    }finally{
        if(!$proc.HasExited){
            if($hwnd){[void][BenchWindows]::PostMessage($hwnd,16,[IntPtr]::Zero,[IntPtr]::Zero)}
            if(!$proc.WaitForExit(3000)){$proc.Kill()}
        }
        $proc.Dispose()
    }
}
"Saved $dest"
