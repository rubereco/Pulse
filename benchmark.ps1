param([ValidateRange(5,3600)][int]$Seconds=30,[string[]]$Modes=@("Performance","RAM details","CPU details","Tasks","Minimized"),[string]$OutputName="benchmark.csv")
$ErrorActionPreference='Stop'
Add-Type -Path "$PSScriptRoot\BenchWindows.cs"
$results=foreach($mode in $Modes){
    $opts=@{FilePath="$PSScriptRoot\Pulse.exe";PassThru=$true}
    if($mode -eq 'CPU details'){$opts.ArgumentList='--cores'}
    if($mode -eq 'RAM details'){$opts.ArgumentList='--ram'}
    if($mode -eq 'Tasks'){$opts.ArgumentList='--tasks'}
    if($mode -eq 'Disks'){$opts.ArgumentList='--disks'}
    if($mode -eq '100 ms'){$opts.ArgumentList='--ms=100'}
    if($mode -eq '10 ms'){$opts.ArgumentList='--ms=10'}
    if($mode -eq 'Minimized recording'){$opts.ArgumentList='--record'}
    if($mode -like 'Minimized*'){$opts.WindowStyle='Minimized'}
    # Keep historical baselines independent of persistent user settings.
    $historyFlag=if($mode -eq 'Minimized recording'){'--record'}else{'--no-history'}
    $opts.ArgumentList=@('--benchmark',$historyFlag)+@($opts.ArgumentList | Where-Object {$_})
    $p=Start-Process @opts
    try {
        Start-Sleep -Seconds 6
        $p.Refresh()
        if($p.HasExited){throw "Pulse exited during warmup"}
        $cpu=$p.TotalProcessorTime.TotalMilliseconds
        $startCycles=[BenchWindows]::Cycles($p.Handle)
        $clock=[Diagnostics.Stopwatch]::StartNew()
        $samples=for($i=0;$i -lt $Seconds;$i++){
            Start-Sleep -Seconds 1
            $p.Refresh()
            if($p.HasExited){throw "Pulse exited during benchmark"}
            [pscustomobject]@{Resident=$p.WorkingSet64/1MB;Private=$p.PrivateMemorySize64/1MB}
        }
        $used=$p.TotalProcessorTime.TotalMilliseconds-$cpu
        $cycles=[BenchWindows]::Cycles($p.Handle)-$startCycles
        $elapsed=$clock.Elapsed.TotalMilliseconds
        [pscustomobject]@{
            Mode=$mode
            Seconds=[math]::Round($elapsed/1000,2)
            LogicalCPUs=[Environment]::ProcessorCount
            CpuMs=$used
            Cycles=$cycles
            CpuStatus=if($used){'Measured'}else{'No tick'}
            MachinePercent=if($used){[math]::Round(100*$used/$elapsed/[Environment]::ProcessorCount,6)}
            CorePercent=if($used){[math]::Round(100*$used/$elapsed,5)}
            AvgResidentMiB=[math]::Round(($samples.Resident|Measure-Object -Average).Average,2)
            MaxResidentMiB=[math]::Round(($samples.Resident|Measure-Object -Maximum).Maximum,2)
            AvgPrivateMiB=[math]::Round(($samples.Private|Measure-Object -Average).Average,2)

            Build=(Get-FileHash "$PSScriptRoot\Pulse.exe").Hash
        }
    } finally {
        if(!$p.HasExited){[void]$p.CloseMainWindow();if(!$p.WaitForExit(3000)){$p.Kill()}}
        $p.Dispose()
    }
}
$results | Export-Csv "$PSScriptRoot\$OutputName" -NoTypeInformation
$results | Format-List
