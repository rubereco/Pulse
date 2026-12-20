param([string]$Executable='Pulse.exe')
$ErrorActionPreference='Stop'
Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public static class TrayCheck {
    [DllImport("kernel32.dll",SetLastError=true)] static extern bool QueryProcessCycleTime(IntPtr p,out ulong value);
    [DllImport("user32.dll")] static extern IntPtr SendMessageTimeout(IntPtr w,uint m,IntPtr wp,IntPtr lp,uint flags,uint timeout,out IntPtr value);
    public static long Read(IntPtr w,int msg,int a=0,int b=0){
        IntPtr v;
        if(SendMessageTimeout(w,(uint)msg,(IntPtr)a,(IntPtr)b,2,4000,out v)==IntPtr.Zero)throw new TimeoutException();
        return v.ToInt64();
    }
    public static ulong Cycles(IntPtr p){
        ulong v;
        if(!QueryProcessCycleTime(p,out v))throw new System.ComponentModel.Win32Exception();
        return v;
    }
}
"@
$app=Start-Process -FilePath (Join-Path $PSScriptRoot $Executable) -ArgumentList '--benchmark','--no-history' -PassThru
try {
    [void]$app.WaitForInputIdle(5000)
    Start-Sleep -Milliseconds 600
    $app.Refresh()
    $w=$app.MainWindowHandle
    foreach($button in 12,40,41){[void][TrayCheck]::Read($w,273,$button,0)}
    foreach($row in 0..2){
        $timer=[Diagnostics.Stopwatch]::StartNew()
        do{
            Start-Sleep -Milliseconds 100
            $id=[TrayCheck]::Read($w,0x800e,0,0)
            if($timer.Elapsed.TotalSeconds -gt 18){throw "No measuring process for row $row"}
        }while(!$id)
        "Testing PID $id"
        $child=Get-Process -Id $id
        try{
            $first=$child.TotalProcessorTime.Ticks
            $cycles=[TrayCheck]::Cycles($child.Handle)
            $clock=[Diagnostics.Stopwatch]::StartNew()
            $last=$first
            $end=$cycles
            $t=0
            while($clock.Elapsed.TotalSeconds -lt 65){
                Start-Sleep -Milliseconds 100
                if([TrayCheck]::Read($w,0x800e,0,0) -ne $id){break}
                $child.Refresh()
                if($child.HasExited){break}
                $ticks=$child.TotalProcessorTime.Ticks
                $c=[TrayCheck]::Cycles($child.Handle)
                if([TrayCheck]::Read($w,0x800e,0,0) -ne $id){break}
                $last=$ticks
                $end=$c
                $t=$clock.Elapsed.TotalSeconds
            }
            $data=0..3|ForEach-Object {[TrayCheck]::Read($w,0x800f,$row,$_)}
            if($data[0] -lt 0 -or $t -lt 58){throw "Invalid or incomplete result on row $row"}
            [pscustomobject]@{
                Test=@('Off','CPU+RAM','All')[$row]
                Samples=$data[3]
                PulseSeconds=$data[2]/1000
                ObserverSeconds=[math]::Round($t,3)
                PulseCpuMs=$data[0]/10000
                ObserverCpuMs=($last-$first)/10000
                PulseCycles=$data[1]
                ObserverCycles=$end-$cycles
                MachinePercent=if($data[0]){100*$data[0]/10000/$data[2]/[Environment]::ProcessorCount}else{'No tick'}
                CountersMatch=($data[0] -eq ($last-$first) -and $data[1] -eq ($end-$cycles))
            } | Format-List
        }finally{$child.Dispose()}
    }
}finally{
    if(!$app.HasExited){[void]$app.CloseMainWindow()}
    $app.Dispose()
}
