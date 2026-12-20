param([ValidateRange(12,600)][int]$Seconds=20,[string]$NewBuild='Pulse.exe',[switch]$CheckRelease)
$ErrorActionPreference='Stop'
Add-Type -Path "$PSScriptRoot\BenchWindows.cs"
$logical=[Environment]::ProcessorCount
$dest=Join-Path $PSScriptRoot ("benchmark-batches-"+(Get-Date -Format yyyyMMddHHmmss)+".csv")
$cases=@(
    @{Name='Baseline';Tray=$false;Period=5}
    @{Name='Adaptive';Tray=$false;Period=1}
    @{Name='Full';Tray=$false;Period=1}
    @{Name='Baseline';Tray=$true;Period=5}
    @{Name='Adaptive';Tray=$true;Period=5}
    @{Name='Adaptive';Tray=$true;Period=1}
    @{Name='Full';Tray=$true;Period=1}
    @{Name='Baseline';Tray=$true;Period=1}
)
$passes=1,2
if($CheckRelease){
    $passes=1
    $cases=@($cases[1],$cases[5])
}
foreach($pass in $passes){
foreach($case in $cases){
    $tray=$case.Tray
    $exe=if($case.Name -eq 'Baseline'){Join-Path $PSScriptRoot 'previous\Pulse-before-batched-history.exe'}else{Join-Path $PSScriptRoot $NewBuild}
    $sha=(Get-FileHash $exe).Hash
    $cli=@('--benchmark','--record','--ms=500',"--history-seconds=$($case.Period)")
    if($case.Name -eq 'Full'){$cli+='--full-history'}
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
        if(($tray -and $updates) -or (!$tray -and !$updates) -or !$writes){throw "Unexpected counters"}
        if(!$tray -and $case.Name -ne 'Baseline' -and [math]::Abs($updates-$writes) -gt 1){throw "Live readings missing"}
        $row=[pscustomobject]@{
            View=if($tray){'Tray'}else{'Overview'}
            Pass=$pass
            Version=$case.Name
            RefreshMs=500
            SampleMs=if($tray -or $case.Name -eq 'Baseline'){1000*$case.Period}else{500}
            Groups="All"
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
        "$pass $($row.Version) $($row.View) $($row.SampleMs) ms - $updates updates, $writes samples, $share CPU, $cycles cycles, $($row.AvgResidentMiB) MiB"
    }finally{
        if(!$proc.HasExited){
            if($hwnd){[void][BenchWindows]::PostMessage($hwnd,16,[IntPtr]::Zero,[IntPtr]::Zero)}
            if(!$proc.WaitForExit(3000)){$proc.Kill()}
        }
        $proc.Dispose()
    }
}
[array]::Reverse($cases)
}
"Saved $dest"
