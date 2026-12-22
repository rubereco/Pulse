# Pulse

**[Download Pulse.exe for Windows 10 and 11 x64](https://github.com/rubereco/Pulse/releases/latest/download/Pulse.exe)** · [Release notes and SHA-256](https://github.com/rubereco/Pulse/releases/latest)

Save and open Pulse.exe. No installer is needed. The executable is unsigned, so Windows may show a publisher warning. To check your download, compare the output of `Get-FileHash .\Pulse.exe` with the release notes.

Pulse is a native Win32 program written in C. The compiler and .NET are unnecessary at runtime. The executable contains its AMD sensor module. It needs no separate monitoring application. The signed PawnIO system driver is required for CPU temperature and power. Standard Windows metrics continue working without it.

## Repository contents

Git tracks the source, tests, build and benchmark scripts, icon and signed AMD module. Benchmark CSVs, screen captures, local reports and installers stay local. Portable builds are distributed through GitHub Releases. Run build.cmd to create Pulse.exe.

## Refresh, tray and history

- Open Settings or click the current interval. Type a value in seconds from 0.01 to 60 with up to three decimal places, for example 0.1, 0.05 or 0,025. Press Enter or Apply. The 1, 2 and 5 second buttons are shortcuts. The default is one second. Existing saved refresh rates take precedence. Apply saves the interval for future launches.
- CPU load uses the requested interval. Very fast sampling increases work, especially on Tasks. Windows scheduling and CPU time accounting limit effective precision. Graphs coalesce points at high rates. Live temperature, power, GPU and disk polling are throttled to around four reads per second at most. Hardware can update more slowly.
- **Performance** has one timeline shared by Summary, Cores, GPU, Memory and Disks. Recording starts with the latest minute in view. With recording off, the timeline controls disappear and the current section continues showing up to one minute of readings.
- Select Disks to see each drive. Disk activity is the busiest physical drive, alongside combined read and write throughput. The details page shows individual disks, drive letters where available, model, capacity, active time, queue depth and transfer rates. Rescan refreshes the device list. The reader probes physical disk indices 0 through 31. A dash means the counter is unavailable or needs a second reading.
- History starts automatically by default. Pulse retains a timestamped history reading for each live timer update, with a matching recording timer on pages without a live graph. The visible page and history share CPU, graphics, disk and memory reads where applicable. Hardware values can repeat when refreshing faster than the sensor limit. Stop recording disables automatic recording until you turn it back on. Pause is temporary and suspends live updates and recording. Stopping hides previous samples. Restart recording to see them again. Clear or exit to discard them.
- **Batch** cycles through 1, 2, 5, 10 and 30 seconds. Performance displays pending readings immediately. Pulse processes them together on the first sampling tick at or after the interval. Five seconds is the default. At a 500 ms refresh, a typical five-second batch contains ten separate timestamps. Leaving Performance, pausing and stopping also publish unfinished batches. Switching hardware sections preserves the current batch. A longer batch interval alone does not reduce sensor polling.
- **In tray every** independently sets the minimized sampling interval to 1, 2, 5, 10 or 30 seconds. The default is one second. Choose five seconds to match the old background cadence. Minimized windows stop all live refreshes.
- **Adaptive** is enabled by default. The newest five minutes retain all points. From age 5 to 30 minutes Pulse groups faster samples into half-second buckets. Older samples use one-second buckets. Each grouped value can show its sample mean, minimum or maximum. Use the Average button in Performance to cycle through these views. The timestamp is the first reading in a bucket. The extrema of different metrics may occur at different times. With Adaptive off, no further grouping takes place. Existing grouped readings cannot be expanded.
- The history data budget is 16 MiB including the point index and reusable blocks. This excludes the rest of the application and Windows heap overhead. Older points expire first if this limit is reached before two hours. Increasing refresh frequency or recording more sensors can shorten retention. Data stays in RAM with no database or temporary log.
- Minimize to tray is on by default. The minimize button hides Pulse in the Windows notification area. Click its icon to restore or right-click for Open and Exit. Windows controls overflow icon placement. Close and Exit both discard history.
- Pulse stores preferences under `HKEY_CURRENT_USER\Software\PulseMonitor` in the PreferencesV1, HistoryV2 and ExecutionMode values. These include live refresh, batch interval, tray cadence, adaptive history, enabled groups, recording on/off, minimize to tray and execution mode. Changes to toggles and preset buttons save immediately. No monitoring samples are uploaded, saved in the registry or written to a log.
- The rolling buffer (up to two hours) is held in process memory. While recording, drag any graph to inspect an earlier reading. Choose 30 seconds, 1 minute, 5 minutes, 15 minutes, 1 hour or All. The window follows the latest reading until you select a time. Scroll about 30 seconds at a time. Shift + scroll or the left and right arrow keys step by one sample. Select **Latest** to follow incoming readings in the same section. Switch detail tabs to inspect the same timestamp. Clear removes all points and starts a fresh buffer if still recording.
- Use `--ms=100` for 0.1 seconds, `--gpu` for graphics, `--disks` for the disk view, or `--history-seconds=5` for the minimized interval. Use `--full-history` to turn off adaptive grouping. Other flags include `--record`, `--no-history`, `--light` (CPU and RAM only), and `--no-tray`. Benchmark mode ignores and never saves user preferences.

### Reading the history graphs

All five Performance sections use the same timeline. Drag any plot, use the left and right arrow keys to step between readings, or select Latest to return. Switching pages keeps the selection. Use Average to cycle through minimum and maximum values for adaptive buckets. A gap means that metric was unavailable or recording was interrupted.

- Summary shows processor and graphics temperatures, loads and watts, GPU clock and fan, physical and video memory use and overall disk activity.
- Cores shows up to eight physical cores at a time with thread load graphs and per-core power. Package temperature and power apply to the entire CPU. Next cycles through additional cores.
- GPU has separate graphs for load, temperature, power, clock, fan and dedicated memory.
- Memory shows in-use, modified, standby, free, available and cached memory, usable capacity, commit metrics and page reads. Available low is the minimum in the displayed time range.
- Disks shows three physical drives per page with their recorded model, drive letters and capacity. Each drive has separate activity, read, write and queue graphs. Next cycles through additional drives. A change to a drive’s number, name, size or letters starts a separate trace.

Load and activity graphs use 0–100%. Temperatures use 0–125 °C. Power, throughput, queue depth, clock and page read plots scale independently to their observed peaks. Use the displayed values for exact comparisons. The graph cache is released when leaving History or minimizing Pulse. Recording settings control what is available to rewind.

### Recording groups

| Setting | History data |
|---|---|
| CPU | Average utilization, package temperature and average package watts |
| Cores | Logical processor loads and watts for each physical core |
| GPU | Driver utilization, temperature, watts, graphics clock and fan speed |
| VRAM | Dedicated video memory in use |
| RAM | Used, available, standby, modified and free memory, commit, limit and page-ins per second |
| Disks | Read and write rates, busy time and queue depth for each physical disk |

CPU load, energy-based watts, page-ins and disk throughput use differences between consecutive samples. Instantaneous readings such as temperature can miss a spike between samples. Dashes indicate missing or disabled data or a counter waiting for a second reading. Changing the interval or selection resets rate counters without erasing earlier points. Disk numbers reflect the Windows disk IDs at capture time.

These switches control history only. An open live view still reads the metrics it displays. While minimized, live updates stop altogether. Disable both GPU and VRAM to avoid background graphics driver calls, and disable Cores to skip per-core polling. For the lowest overhead, stop recording before minimizing.

### Execution modes and CPU readings

The footer shows the active mode, physical core and logical thread, Total CPU, Main thread and resident memory. Core and Thread use the numbering from CPU details. They show where Pulse was running when the footer was drawn. Windows can move the thread between refreshes. Total CPU is Pulse process time divided by elapsed time and logical processor count. Main thread is measured separately with GetThreadTimes and divided by elapsed time alone. Both are percentages. One busy monitoring thread can approach 100% on the thread scale while using about 6.25% of total processor time on a 16-thread machine. The thread may move between logical processors. No tick means the corresponding time counter did not advance.

Open **Settings → Execution**. Changes apply immediately to the main monitoring thread. They do not change another application's priority or a system power plan.

| Mode | Scheduling request |
|---|---|
| Standard | Normal scheduling by Windows, the default |
| Below normal | Lower thread priority |
| Eco | Lower priority plus an EcoQoS request |
| Prefer low | Windows CPU Sets preference for the lowest available scheduling class |
| Pinned | Hard thread affinity to the lowest class. A busy target can delay work |
| Gaming | Lower priority and the same CPU Sets preference as Prefer low |

Pulse reads CPU topology at startup. It uses Windows scheduling classes within the allowed processor mask and skips placement options when ranks are indistinguishable or multiple processor groups are active. A lower rank does not mean a processor is idle. Both logical processors of an SMT core can share the same rank.

### Compare execution modes

Press **Ctrl+B** or open **Settings → Execution → Benchmark**, then choose **Run comparison**. Choose 1, 3 or 5 minutes per mode. Each mode gets two timed runs of half that duration, first in forward order and then in reverse. Each run gets a fresh tray process and a short warmup. The benchmark requests all six history groups every second, independent of live display settings. Each row accumulates across both passes.

- **Low hits** counts samples that started on one of the displayed logical processors. It measures placement at the sampling instant. A full thread residency trace would require tracing context switches.
- **Poll ms** is the average wall-clock duration of collecting a history sample, including waits. **CPU ms** measures CPU time for the whole test process. **M cycles** is the process cycle count in millions.
- **Text results** opens the results as a native Windows dialog. Use Ctrl+C there to copy the summary. Switching test types clears the table. The in-app benchmark keeps its results in memory.
- For a local CSV run `.\verify-benchmark.ps1 -Modes` from PowerShell. Passes = 1 is the first run. Passes = 2 contains both runs combined. Subtract the first row's raw counters to obtain the second run. The controller disables its own history for this script. The benchmark does not measure game frame times or package power savings.

### Check tray CPU use inside Pulse

Open Settings → Benchmark and choose 1, 3 or 5 minutes per run. In History benchmark, Run comparison tests three cases in order, all in Standard mode. The first turns history off, the second records CPU and RAM, and the third records the groups chosen in Settings. Both recording runs use the configured tray interval even if the main window has stopped recording. Choose a longer run or repeat the test to check whether small differences persist.

Pulse creates a temporary copy of its own executable in the tray for each case. The visible controller keeps its own history and preferences. Only the test process counts toward the table. Leave its tray icon alone. Cancel or close the controller to end the test. No files are created by the in-app test.

- The controller waits for the hidden tray state and a warmup. During measurement it reads Windows process counters from outside the target, with no polling messages sent to its window. At the end it checks tray state, live update count and timestamps of recorded points.
- CPU share equals 100 × change in process user and kernel CPU time / elapsed time / logical processor count. The elapsed clock uses QueryPerformanceCounter. Average MiB is the working set sampled roughly four times a second.
- **No tick** means GetProcessTimes did not advance. A positive QueryProcessCycleTime delta still shows execution. Cycles can vary with CPU frequency and workload. Pulse never converts them to time or a CPU percentage. The [Windows cycle counter documentation](https://learn.microsoft.com/en-us/windows/win32/api/realtimeapiset/nf-realtimeapiset-queryprocesscycletime) describes which work is included.
- The table measures the whole tray process. Background events can wake a process with history off. The difference between rows is only an estimate of recording overhead. Drivers, the controller and game frame times are outside this measurement.
- Run `.\verify-benchmark.ps1` in a fresh PowerShell session to cross-check the one-minute test at one-second intervals. It uses a temporary controller with its own recording disabled. The observer reads .NET TotalProcessorTime and the Windows cycle counter for the same PID over a slightly shorter interval. Both readers use the same OS accounting. A separate one-second single-thread workload in test.cmd checks the expected scale of the CPU percentage.

### Compare the old and new recorders

Run `.\benchmark-batches.ps1 -Seconds 20` with the original build from commit cf4dc57 saved as `previous/Pulse-before-batched-history.exe`. The two passes run in opposite order. The overview uses a 500 ms refresh in both versions. The old recorder collects once every five seconds, while the new recorder collects on each display tick. The tray cases include one and five seconds for comparison. The script checks window state, records the sample count including pending reads, and writes a local CSV with CPU time, cycles, mean working set and executable hashes.

Short runs measure collection before any adaptive merging. Run `.\test.cmd --replay` to separately simulate two hours of timestamps at 500 and 100 ms through the history buffer with known test values. Replay tests check the age tiers, memory limit, ordering, means, extrema and cleanup. The replay memory figure counts buffer storage, separate from the process working set measured in live runs.

### Compare live refresh and recording overhead

    .\benchmark-history.ps1 -Seconds 20

The script runs separate instances with temporary options. It measures the overview at different refresh rates and the tray at different recording intervals. It checks the window state and counts actual live updates and history samples. Four seconds of warmup precede each run. Each row records the executable hash, duration, total process CPU time and average working set. Results go to a local, ignored benchmark-history CSV. No history samples are exported.

Machine CPU (%) = 100 × process CPU milliseconds ÷ elapsed milliseconds ÷ logical processor count. The working set includes shared resident pages. Short runs have limited CPU timer resolution. A displayed zero can mean too little work to register. Use a longer run for small differences. The script measures Pulse itself, excluding unrelated driver work and game frame time.

### Reproduce the refresh benchmark

    .\benchmark.ps1 -Seconds 12 -Modes 'Performance','100 ms','10 ms','Disks','Minimized','Minimized recording' -OutputName 'benchmark-refresh.csv'

These are short desktop measurements with separate launches and six seconds of warmup. Minimized recording uses the same sampling timer as tray recording. The timed benchmark writes its own aggregate results, independent of Pulse history.

## Native build

The earlier .NET source is in previous/. Run previous\build.cmd to create previous\Pulse.exe. Its build scripts reference the same signed module under vendor/. The new executable uses a reusable chart buffer and two process snapshots. With recording off, only the active view polls its sensors. Switching Performance sections preserves the selected timestamp while recording. With recording off, leaving Performance closes the graphics sensor session and releases the application reference to the library. NVIDIA components may remain resident until exit. Minimizing releases the chart drawing surface and suspends live work. No working-set trimming is used.

## Monitoring

- Performance shows the last minute of CPU and GPU load, RAM and VRAM. Utilization graphs use a fixed 0–100% scale. Power needs two samples. Click the seconds button to select 1, 2 or 5 seconds. Pause suspends sampling. Minimize stops live updates but allows optional history. Resuming starts fresh graphs.
- CPU details reads logical processor times and physical core energy while visible. The optional Cores group also records these metrics at the history interval. Each core shows mean thread utilization and watts averaged over the sampling interval. The two logical processors on each 3800X core share hardware. Each has a separate load graph. The temperature displayed above them is the shared CPU Tctl/Tdie reading. The package power includes components outside the cores. No per-thread temperature or power estimates are generated.
- Tasks shows searchable, sortable process data. RAM % divides working set bytes by total usable physical memory. Shared pages can count toward several processes. I/O includes file, device and network reads and writes. CPU is normalized across logical processors. End task checks the selected process creation time and asks before forcing it to exit. Unsaved work can be lost.
- Sensor guide explains counters. The footer updates Pulse process and main thread usage over about five seconds and shows current resident memory.

## Hardware

- **CPU** — Utilization works through Windows. Thread charts cover one processor group (up to 64 logical processors). Pulse checks AMD processor families 17h, 19h and 1Ah for temperature and energy sensors via [PawnIO](https://github.com/namazso/PawnIO.Modules/blob/0.2.11/AMDFamily17.p). Older Ryzen models use [model-specific temperature offsets](https://github.com/torvalds/linux/blob/master/drivers/hwmon/k10temp.c). Readings depend on the hardware and driver.
- **GPU** — Pulse monitors one adapter. It tries the first accessible NVIDIA device via [NVML](https://docs.nvidia.com/deploy/nvml-api/latest/nvml-api-reference.html), then the present Radeon adapter with the most dedicated memory reported by [AMD ADL](https://gpuopen-librariesandsdks.github.io/adl/group__ADAPTERMAINAPI.html). Radeon watts use board power when available, otherwise chip power. Neither CPU nor GPU watts measure wall power.
- **Windows fallback** — Missing GPU load and dedicated memory readings use Windows performance counters about once per second when available. Load shows the busiest engine. Without a vendor API, Pulse chooses the AMD or NVIDIA adapter with the most dedicated memory. Shared system memory is excluded. Unavailable readings show a dash.
- **Test coverage** — Ryzen 7 3800X and GeForce RTX 2070 on real hardware, including the Windows fallback. Radeon decoding and additional AMD family IDs have simulated tests. Other models remain unverified.

### Enable advanced sensors

On supported AMD CPUs, choose **Enable advanced sensors** in Live Summary, Live Cores or Settings. The button appears when PawnIO is missing or access requires elevation. Ordinary launches still work without administrator permissions.

1. Confirm the restart and approve the Windows administrator prompt. The entire new Pulse process runs elevated for that session.
2. If PawnIO is missing, Pulse downloads the official 2.2.0 installer from GitHub and verifies its SHA-256 and Windows signature before opening setup. Choose the signed driver. Existing installations skip this download.
3. Keep the original window open until the replacement appears. A successful restart clears in-memory history. Canceling the prompt or failing setup leaves the original session running. If setup requests a Windows restart, reboot and try again.

PawnIO stays installed after Pulse exits. To remove it, close Pulse and uninstall PawnIO in Windows Installed apps. Other applications may also use that driver.

## Build and verification

The source is in native/. Close Pulse before rebuilding. The build scripts use Zig 0.14.1 as a C compiler. Set the ZIG environment variable to the location of zig.exe or put it on PATH. Nothing is added to the system PATH. Run in PowerShell from this folder.

    .\build.cmd
    .\test.cmd
    .\PulseTest.exe --windows-gpu
    .\benchmark.ps1 -Seconds 15

Tests verify live counters, CPU grouping, memory accounting, sorting, filtering, process selection, refresh controls, sensor button visibility and minimization. The end-task action is deliberately excluded. An optional `.\PulseTest.exe --check-setup` downloads and verifies the installer, checks rejection of a modified copy and deletes the test file without launching setup. Inspect the printed live readings for hardware availability. The benchmark opens five instances sequentially, with six seconds of warmup each. Leave them in the initial view. benchmark.csv records elapsed time, SHA-256, process CPU time and memory sampled once per second.

Machine CPU is process CPU time divided by wall time and logical processor count. CorePercent uses one logical processor as its denominator. Resident memory includes shared pages. Private committed bytes can include nonresident pages. These short desktop measurements exclude startup, independent driver activity, game frame times and GPU rendering costs.

## Third-party components

- [PawnIO Setup 2.2.0](https://github.com/namazso/PawnIO.Setup/releases/tag/2.2.0), unmodified signed installer. SHA-256 1F519A22E47187F70A1379A48CA604981C4FCF694F4E65B734AAA74A9FBA3032.
- [PawnIO.Modules 0.2.11](https://github.com/namazso/PawnIO.Modules/tree/0.2.11), signed AMDFamily17.bin from the [LibreHardwareMonitor resource directory](https://github.com/LibreHardwareMonitor/LibreHardwareMonitor/tree/master/LibreHardwareMonitorLib/Resources/PawnIo). Copyright © 2025 namazso, LGPL 2.1 or later. See vendor/COPYING and vendor/README. The module can be replaced and re-embedded with build.cmd. Module SHA-256 DAE74615761B78BDF064DFB3E136252DDCC6FC727D88F14738D0E5800D427A91.

## RAM details

Open Performance and select Memory, or launch Pulse.exe --ram. This view keeps a minute of live data. With the RAM group enabled, History also stores the detailed memory breakdown while minimized. Select a timestamp to inspect the recorded memory breakdown.

In use is the remainder after subtracting modified, standby, and free or zeroed pages. Modified pages hold changes awaiting writeback. Standby holds cached data that Windows can reuse. Free includes zeroed pages. The overview includes modified pages in its usage figure.

Available equals standby plus free and zeroed memory. Cached equals standby plus modified memory. The two graphs share standby pages, so adding them double-counts memory. Both graphs use total usable RAM as their vertical scale. Low is the lowest available amount sampled in the displayed range.

Committed shows system memory commitments against the Windows commit limit. Pages read from storage counts pages brought in to resolve hard faults, including mapped files. Look for low available memory together with sustained reads during stutters. A high standby count by itself does not establish a memory problem. No cache is cleared.

The readings use GetPerformanceInfo, SystemMemoryListInformation and SystemPerformanceInformation. Missing counters appear as dashes. The native memory list layout targets x64 Windows. To repeat the RAM comparison, close Pulse and run the following in PowerShell.

    .\benchmark.ps1 -Seconds 20 -Modes 'Performance','RAM details','Minimized' -OutputName 'benchmark-ram.csv'
