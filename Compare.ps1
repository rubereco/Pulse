param([ValidateSet("Windows","MSI","Repeat")][string]$Group="Windows",[ValidateRange(10,300)][int]$Seconds=30)
$ErrorActionPreference="Stop"
Add-Type -Path "$PSScriptRoot\BenchWindows.cs"
$logical=[Environment]::ProcessorCount
$dest=Join-Path $PSScriptRoot "comparison-$Group.csv"
function Set-BenchState($window,$mode){
    if($mode -eq "Open"){
        if([BenchWindows]::State($window) -ne "Open"){[void][BenchWindows]::ShowWindowAsync($window,9)}
        Start-Sleep -Milliseconds 400
        [void][BenchWindows]::SetForegroundWindow($window)
    }else{
        [void][BenchWindows]::PostMessage($window,0x112,[IntPtr]0xf020,[IntPtr]::Zero)
    }
    Start-Sleep -Milliseconds 900
    $state=[BenchWindows]::State($window)
    if($state -ne $mode -and !($mode -eq "Minimized" -and $state -eq "Hidden")){throw "Expected $mode got $state"}
}
function Measure-Monitor($proc,$window,$view,$mode){
    Set-BenchState $window $mode
    Start-Sleep -Seconds 6
    $state=[BenchWindows]::State($window)
    if($state -ne $mode -and !($mode -eq "Minimized" -and $state -eq "Hidden")){throw "$view changed state"}
    $proc.Refresh()
    $prev=$proc.TotalProcessorTime.TotalMilliseconds
    $helpers=@()
    if($proc.ProcessName -eq "MSIAfterburner"){$helpers=@(Get-Process RTSS* -ErrorAction SilentlyContinue)}
    $helperPrev=@{}
    foreach($h in $helpers){$helperPrev[$h.Id]=$h.TotalProcessorTime.TotalMilliseconds}
    $extra=[Collections.Generic.List[object]]::new()
    $clock=[Diagnostics.Stopwatch]::StartNew()
    $last=0
    $samples=for($i=1;$i -le $Seconds;$i++){
        Start-Sleep -Milliseconds 1000
        $proc.Refresh()
        if($proc.HasExited -or [BenchWindows]::State($window) -ne $state){throw "Window state changed during $view $mode"}
        $cpu=$proc.TotalProcessorTime.TotalMilliseconds
        $now=$clock.Elapsed.TotalMilliseconds
        [pscustomobject]@{
            Time=[DateTimeOffset]::Now.ToString("o")
            App=$proc.ProcessName
            ProcessId=$proc.Id
            View=$view
            Mode=$mode
            WindowState=$state
            Foreground=([BenchWindows]::GetForegroundWindow() -eq $window)
            LogicalCPUs=$logical
            ElapsedMs=($now-$last)
            CpuMs=($cpu-$prev)
            WorkingSetMiB=($proc.WorkingSet64/1MB)
            PrivateCommitMiB=($proc.PrivateMemorySize64/1MB)
        }
        foreach($h in $helpers){
            $h.Refresh()
            if($h.HasExited){continue}
            $hcpu=$h.TotalProcessorTime.TotalMilliseconds
            $extra.Add([pscustomobject]@{
                App=$h.ProcessName
                ProcessId=$h.Id
                Mode=$mode
                WindowState=$state
                LogicalCPUs=$logical
                ElapsedMs=($now-$last)
                CpuMs=($hcpu-$helperPrev[$h.Id])
                WorkingSetMiB=($h.WorkingSet64/1MB)
                PrivateCommitMiB=($h.PrivateMemorySize64/1MB)
            })
            $helperPrev[$h.Id]=$hcpu
        }
        $prev=$cpu;$last=$now
    }
    if($extra.Count){$extra | Export-Csv -LiteralPath ($dest+".helpers.csv") -NoTypeInformation -Append}
    $samples | Export-Csv -LiteralPath $dest -NoTypeInformation -Append
    $total=($samples.CpuMs|Measure-Object -Sum).Sum
    "$view $state CPU $([math]::Round(100*$total/$last/$logical,4))% RAM $([math]::Round(($samples.WorkingSetMiB|Measure-Object -Average).Average,2)) MiB"
}
function Select-PulseView($proc,$window,$label){
    $buttons=[BenchWindows]::List($proc.Id,$window)
    if($buttons -notmatch "(?m)^(\d+) Open (?:WindowsForms10\.)?BUTTON\S* $label\s*$"){throw "Missing Pulse tab $label"}
    [void][BenchWindows]::PostMessage([IntPtr][int]$Matches[1],0xf5,[IntPtr]::Zero,[IntPtr]::Zero)
    Start-Sleep -Milliseconds 700
    $showingTasks=[BenchWindows]::List($proc.Id,$window) -match 'Open (?:WindowsForms10\.)?SysListView32'
    if($showingTasks -ne ($label -eq "Tasks")){throw "Could not select $label"}
}
if(Test-Path $dest){$dest=Join-Path $PSScriptRoot ("comparison-$Group-"+(Get-Date -Format yyyyMMddHHmmss)+".csv")}
if($Group -eq "Repeat"){
    $pw=(Get-Process Pulse).MainWindowHandle
    if(Get-Process Taskmgr -ErrorAction SilentlyContinue){throw "Task Manager already running"}
    try{
        Set-BenchState $pw Minimized
        Start-Process -FilePath "$env:windir\System32\Taskmgr.exe"
        Start-Sleep -Seconds 3
        $t=Get-Process Taskmgr
        Measure-Monitor $t $t.MainWindowHandle "Processes repeat" Open
    }finally{
        if($t -and !$t.HasExited){[void]$t.CloseMainWindow()}
        Set-BenchState $pw Open
    }
}elseif($Group -eq "Windows"){
    $p=Get-Process Pulse
    $t=Get-Process Taskmgr
    $pw=$p.MainWindowHandle;$tw=$t.MainWindowHandle
    try{
        Set-BenchState $pw Minimized
        Measure-Monitor $t $tw "Processes" Open
        Measure-Monitor $t $tw "Processes" Minimized
        Set-BenchState $pw Open
        Select-PulseView $p $pw "Tasks"
        Measure-Monitor $p $pw "Tasks" Open
        Select-PulseView $p $pw "Performance"
        Measure-Monitor $p $pw "Performance" Open
        Measure-Monitor $p $pw "Performance" Minimized
    }finally{
        if(!$t.HasExited){[void]$t.CloseMainWindow()}
        Set-BenchState $pw Open
        Select-PulseView $p $pw "Performance"
    }
}else{
    $m=Get-Process MSIAfterburner
    $mw=$m.MainWindowHandle
    if(!$mw){throw "Restore the MSI Afterburner window first"}
    $pw=(Get-Process Pulse).MainWindowHandle
    try{
        Set-BenchState $pw Minimized
        Measure-Monitor $m $mw "Main" Open
        Measure-Monitor $m $mw "Main" Minimized
    }finally{Set-BenchState $pw Open}
}




