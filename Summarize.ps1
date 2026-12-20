param([string[]]$Paths=@("comparison-Windows.csv","comparison-MSI.csv","comparison-MSI.csv.helpers.csv","comparison-Repeat.csv"))
$ErrorActionPreference="Stop"
$raw=foreach($file in $Paths){Import-Csv -LiteralPath (Join-Path $PSScriptRoot $file)}
foreach($sample in $raw){
    foreach($key in "CpuMs","ElapsedMs","WorkingSetMiB","PrivateCommitMiB"){
        $sample.$key=[double]::Parse($sample.$key.Replace(",","."),[cultureinfo]::InvariantCulture)
    }
}
$report=foreach($g in ($raw | Group-Object App,View,Mode,WindowState)){
    $first=$g.Group[0]
    $elapsed=($g.Group | Measure-Object ElapsedMs -Sum).Sum
    $cpu=($g.Group | Measure-Object CpuMs -Sum).Sum
    $ram=$g.Group | Measure-Object WorkingSetMiB -Average -Maximum
    $privateMemory=$g.Group | Measure-Object PrivateCommitMiB -Average
    [pscustomobject]@{
        App=$first.App
        View=$first.View
        Mode=$first.Mode
        Observed=$first.WindowState
        Seconds=[math]::Round($elapsed/1000,2)
        CpuMs=$cpu
        MachineCPUPercent=[math]::Round(100*$cpu/$elapsed/[int]$first.LogicalCPUs,4)
        AvgResidentMiB=[math]::Round($ram.Average,2)
        PeakResidentMiB=[math]::Round($ram.Maximum,2)
        AvgPrivateCommitMiB=[math]::Round($privateMemory.Average,2)
        Samples=$g.Count
        InForeground=@($g.Group|Where-Object Foreground -eq "True").Count
    }
}
$report | Export-Csv (Join-Path $PSScriptRoot "comparison-summary.csv") -NoTypeInformation
$report | Format-Table -AutoSize | Out-String -Width 240


