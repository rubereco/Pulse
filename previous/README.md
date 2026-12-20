# Pulse

Launch Pulse.exe on x64 Windows with .NET Framework 4.8. The executable contains its AMD sensor module. It needs no separate monitoring application. The signed PawnIO system driver is required for CPU temperature and power. Standard Windows metrics continue working without it.

## Monitoring

- Performance shows the last minute of CPU and GPU load, RAM and VRAM. Graphs use a fixed 0–100% scale. Power needs two samples. Click the seconds button to select 1, 2 or 5 seconds. Pause and minimize suspend sampling. Resuming starts fresh graphs.
- CPU details reads logical processor times and physical core energy only while visible. Each core shows mean thread utilization and watts averaged over the sampling interval. The two logical processors on each 3800X core share hardware. Each has a separate load graph. The temperature displayed above them is the shared CPU Tctl/Tdie reading. The package power includes components outside the cores. No per-thread temperature or power estimates are generated.
- Tasks shows searchable, sortable process data. RAM % divides working set bytes by total usable physical memory. Shared pages can count toward several processes. I/O includes file, device and network reads and writes. CPU is normalized across logical processors. End task checks the selected process creation time and asks before forcing it to exit. Unsaved work can be lost.
- Sensor guide explains counters. Pulse impact shows process CPU over about five seconds and current resident memory.

## Hardware

Tested on a Ryzen 7 3800X with 8 physical cores and 16 logical processors, and a GeForce RTX 2070. CPU power and temperature support targets Ryzen 3000 Matisse desktop models. Thread charts support one Windows processor group. GPU readings use the first NVIDIA card via the driver NVML library in C:\Windows\System32. Neither watt reading measures total wall power.

For supported Ryzen sensors, download the signed installer linked under Third-party components, install PawnIO once, then restart Pulse. If Pulse reports access denied, use Run as administrator. To remove the driver, close Pulse and uninstall PawnIO in Windows Installed apps. Other applications may also use that driver.

## Build and verification

Close Pulse before rebuilding. Run in PowerShell from this folder.

    .\build.cmd
    .\test.cmd
    .\benchmark.ps1 -Seconds 15

Tests verify Windows counters, processor grouping, RAM percentages, thermal decoding and energy counter rollover. Inspect the printed live readings for hardware availability. The benchmark opens four instances sequentially, with six seconds of warmup each. Leave them in the initial view. benchmark.csv records elapsed time, SHA-256, process CPU time and memory sampled once per second.

Machine CPU is process CPU time divided by wall time and logical processor count. CorePercent uses one logical processor as its denominator. Resident memory includes shared pages. Private committed bytes can include nonresident pages. These short desktop measurements exclude startup, independent driver activity, game frame times and GPU rendering costs.

## Third-party components

- [PawnIO Setup 2.2.0](https://github.com/namazso/PawnIO.Setup/releases/tag/2.2.0), unmodified signed installer. SHA-256 1F519A22E47187F70A1379A48CA604981C4FCF694F4E65B734AAA74A9FBA3032.
- [PawnIO.Modules 0.2.11](https://github.com/namazso/PawnIO.Modules/tree/0.2.11), signed AMDFamily17.bin from the [LibreHardwareMonitor resource directory](https://github.com/LibreHardwareMonitor/LibreHardwareMonitor/tree/master/LibreHardwareMonitorLib/Resources/PawnIo). See vendor/COPYING and vendor/README. The module can be replaced and re-embedded with build.cmd. Module SHA-256 DAE74615761B78BDF064DFB3E136252DDCC6FC727D88F14738D0E5800D427A91.

## RAM details

Open Performance and click RAM details, or launch Pulse.exe --ram. The extra counters are read only in this view. Switching away clears its history, and pausing or minimizing stops sampling. Leave the view open while gaming if you want to check the last minute afterward.

The composition bar partitions usable physical memory. In use is the remainder after subtracting modified, standby, and free or zeroed pages. Modified pages hold changes awaiting writeback. Standby holds cached data that Windows can reuse. Free includes zeroed pages. The overview includes modified pages in its usage figure.

Available equals standby plus free and zeroed memory. Cached equals standby plus modified memory. The two graphs share standby pages, so adding them double-counts memory. Both graphs use total usable RAM as their vertical scale. Low is the lowest available amount sampled in the displayed minute.

Committed shows system memory commitments against the Windows commit limit. Pages read from storage counts pages brought in to resolve hard faults, including mapped files. Look for low available memory together with sustained reads during stutters. A high standby count by itself does not establish a memory problem. No cache is cleared.

The readings use GetPerformanceInfo, SystemMemoryListInformation and SystemPerformanceInformation. Missing counters appear as dashes. The native memory list layout targets x64 Windows. To repeat the RAM comparison, close Pulse and run the following in PowerShell.

    .\benchmark.ps1 -Seconds 20 -Modes 'Performance','RAM details','Minimized' -OutputName 'benchmark-ram.csv'
