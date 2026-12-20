#pragma once
// Only the controller polls Windows. No messages to the test process in the timed interval.
typedef struct {double at; uint64_t time,cycles;} ProcessReading;
typedef struct {double elapsed,ms,ram; uint64_t cycles; int points; BOOL valid;} Result;
static struct {
    HANDLE process,job;
    DWORD pid;
    HWND target;
    int row,duration,groups,cadence,initial,live,ramCount;
    double start,ready,ram;
    BOOL running,measuring;
    ProcessReading base;
    Result results[3];
    const WCHAR *status;
} bench={.duration=60};
static const int durations[]={60,180,300};
static const WCHAR *rowNames[]={L"History off",L"CPU + RAM",L"Selected"};
static double percentCpu(double ms,double elapsed,int cpus){return ms/(10.*elapsed*cpus);}
static const WCHAR *cpuText(double percent){
    if(!isfinite(percent))return L"—";
    if(percent==0)return L"No tick";
    return percent<.00005?L"<0.0001%":number(percent,4,L"%");
}
static BOOL readProcess(HANDLE p,ProcessReading *r){
    FILETIME creation,exit,k,u;
    if(!GetProcessTimes(p,&creation,&exit,&k,&u)||!QueryProcessCycleTime(p,&r->cycles))return FALSE;
    r->time=ticks(k)+ticks(u);r->at=seconds();return TRUE;
}
static BOOL CALLBACK findTarget(HWND hwnd,LPARAM data){
    (void)data;
    DWORD pid=0;GetWindowThreadProcessId(hwnd,&pid);
    WCHAR name[64];
    if(pid==bench.pid&&GetClassNameW(hwnd,name,COUNT(name))&&!wcscmp(name,L"PulseMonitor")){
        bench.target=hwnd;return FALSE;
    }
    return TRUE;
}
static int probeCounter(int id){
    DWORD_PTR n;
    return SendMessageTimeoutW(bench.target,WM_APP+id,0,0,SMTO_ABORTIFHUNG|SMTO_BLOCK,500,&n)?(int)n:-1;
}
static void closeTarget(void){
    if(bench.process){
        DWORD id=0;
        if(bench.target&&GetWindowThreadProcessId(bench.target,&id)&&id==bench.pid){
            PostMessageW(bench.target,WM_CLOSE,0,0);
            WaitForSingleObject(bench.process,400);
        }
        CloseHandle(bench.process);bench.process=NULL;
    }
    if(bench.job){CloseHandle(bench.job);bench.job=NULL;}
    bench.target=NULL;bench.pid=0;bench.measuring=FALSE;
}
static void stopBench(const WCHAR *message){
    KillTimer(window,3);closeTarget();bench.running=FALSE;bench.status=message;
    SetWindowTextW(buttons[RUN_TEST],L"Run comparison");
    InvalidateRect(window,NULL,FALSE);
}
static BOOL launchTarget(void){
    WCHAR path[1024],cmd[1300];
    DWORD size=GetModuleFileNameW(NULL,path,COUNT(path));
    if(!size||size>=COUNT(path))return FALSE;
    swprintf(cmd,COUNT(cmd),L"\"%ls\" --benchmark --tray --probe --history-seconds=%d --groups=%d %ls",
        path,bench.cadence,bench.row==1?CPU_LOG|RAM_LOG:bench.groups,bench.row?L"--record":L"--no-history");
    // A closed controller must never leave a hidden copy running.
    bench.job=CreateJobObjectW(NULL,NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits={0};
    limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if(!bench.job||!SetInformationJobObject(bench.job,JobObjectExtendedLimitInformation,&limits,sizeof(limits)))return FALSE;
    STARTUPINFOW si={.cb=sizeof(si),.dwFlags=STARTF_USESHOWWINDOW,.wShowWindow=SW_SHOWNOACTIVATE};
    PROCESS_INFORMATION pi;
    if(!CreateProcessW(path,cmd,NULL,NULL,FALSE,CREATE_SUSPENDED,NULL,NULL,&si,&pi))return FALSE;
    bench.process=pi.hProcess;bench.pid=pi.dwProcessId;
    BOOL ok=AssignProcessToJobObject(bench.job,pi.hProcess)&&ResumeThread(pi.hThread)!=(DWORD)-1;
    if(!ok)TerminateProcess(pi.hProcess,1);
    CloseHandle(pi.hThread);
    bench.start=seconds();bench.ready=0;bench.ram=0;bench.ramCount=0;
    return ok;
}
static void runBench(void){
    if(bench.running){stopBench(L"Cancelled. Completed rows are shown below.");return;}
    memset(bench.results,0,sizeof(bench.results));
    bench.row=0;bench.groups=mask;bench.cadence=period;bench.running=TRUE;
    SetWindowTextW(buttons[RUN_TEST],L"Cancel");
    if(!launchTarget()||!SetTimer(window,3,250,NULL))stopBench(L"Could not start the test copy of Pulse.");
}
static void benchTick(void){
    if(!bench.running)return;
    if(WaitForSingleObject(bench.process,0)!=WAIT_TIMEOUT){stopBench(L"Test copy exited. Run again.");return;}
    double now=seconds();
    if(!bench.ready){
        if(now-bench.start>12){stopBench(L"Test copy could not enter the tray.");return;}
        EnumWindows(findTarget,0);
        if(!bench.target||IsWindowVisible(bench.target)||probeCounter(12)!=1)return;
        bench.initial=probeCounter(10);bench.live=probeCounter(11);
        if(bench.live<0||bench.initial<0||(bench.row?bench.initial<1:bench.initial!=0)){stopBench(L"Unexpected startup counters. Run again.");return;}
        bench.ready=now;
    }
    if(!bench.measuring){
        // Begin between timer firings. No window messages until after the last reading.
        if(now-bench.ready<3.25)return;
        if(!readProcess(bench.process,&bench.base)){stopBench(L"Windows CPU counters unavailable.");return;}
        bench.measuring=TRUE;
    }
    PROCESS_MEMORY_COUNTERS mem;
    if(!GetProcessMemoryInfo(bench.process,&mem,sizeof(mem))){stopBench(L"Memory counter unavailable.");return;}
    bench.ram+=mem.WorkingSetSize/MIB;bench.ramCount++;
    if(now-bench.base.at<bench.duration)return;
    ProcessReading end;
    if(!readProcess(bench.process,&end)||end.time<bench.base.time||end.cycles<bench.base.cycles){
        stopBench(L"Invalid CPU counters. Run again.");return;
    }
    double elapsed=end.at-bench.base.at;
    DWORD_PTR count;
    if(!SendMessageTimeoutW(bench.target,WM_APP+13,(WPARAM)(bench.base.at*1000),(LPARAM)(end.at*1000),
            SMTO_BLOCK|SMTO_ABORTIFHUNG,500,&count)){stopBench(L"Sample count unavailable.");return;}
    int points=(int)count;
    if(probeCounter(12)!=1||IsWindowVisible(bench.target)||probeCounter(11)!=bench.live||
       elapsed>bench.duration+2||points<0||(bench.row?points<1||fabs(points-elapsed/bench.cadence)>1.1:points!=0)){
        stopBench(L"Tray state, timing or sample count changed unexpectedly. Run again.");return;
    }
    bench.results[bench.row]=(Result){elapsed,(end.time-bench.base.time)/10000.,bench.ram/bench.ramCount,
        end.cycles-bench.base.cycles,points,TRUE};
    closeTarget();
    if(++bench.row==3){stopBench(L"Complete. All three tests stayed in the tray with no live updates.");return;}
    if(!launchTarget())stopBench(L"Could not start the next test copy.");
}
static void benchmarkView(HDC dc){
    label(dc,134,85,380,22,white,0,L"Tray benchmark");
    label(dc,w-340,89,315,14,dim,1,L"%d logical processors   •   Process CPU",threadCount);
    card(dc,24,128,w-48,132);
    label(dc,44,142,150,16,mint,0,L"Time per test");
    label(dc,44,188,w-88,15,white,0,L"Three separate tray runs with a short warmup each. Your current session keeps its own history.");
    int groups=bench.cadence?bench.groups:mask;
    WCHAR list[90]=L"";
    const WCHAR *names[]={L"CPU",L"GPU",L"RAM",L"VRAM",L"Disks",L"Cores"};
    for(int i=0;i<6;i++)if(groups&(1<<i)){if(list[0])wcscat(list,L", ");wcscat(list,names[i]);}
    label(dc,44,217,w-88,14,dim,0,L"%ls every %d s   •   Selected groups include %ls",
        bench.cadence?L"Recording":L"Record",bench.cadence?bench.cadence:period,list);
    if(bench.running){
        label(dc,30,274,w-60,16,mint,0,L"%d / 3     %ls    •    %ls     %d s remaining     •     PID %lu",
            bench.row+1,rowNames[bench.row],bench.measuring?L"Measuring":L"Warming up",
            bench.measuring?max(0,(int)ceil(bench.duration-seconds()+bench.base.at)):bench.duration,bench.pid);
    }else label(dc,30,274,w-60,15,bench.row==3?mint:dim,0,L"%ls",bench.status?bench.status:
        L"Choose groups and recording interval in Settings. Each run uses a temporary copy of Pulse.");
    card(dc,24,309,w-48,152);
    int step=(w-196)/6;
    const WCHAR *cols[]={L"Seconds",L"Samples",L"CPU ms",L"CPU share",L"Cycles",L"Avg MiB"};
    for(int j=0;j<6;j++)label(dc,151+j*step,320,step,14,dim,1,L"%ls",cols[j]);
    for(int i=0;i<3;i++){
        Result r=bench.results[i];int y=350+i*34;
        label(dc,44,y,110,15,white,0,L"%ls",rowNames[i]);
        if(!r.valid)continue;
        label(dc,151,y,step,15,white,1,L"%.2f",r.elapsed);
        label(dc,151+step,y,step,15,white,1,L"%d",r.points);
        label(dc,151+2*step,y,step,15,white,1,L"%.3f",r.ms);
        label(dc,151+3*step,y,step,15,r.ms?mint:gold,1,L"%ls",cpuText(percentCpu(r.ms,r.elapsed,threadCount)));
        label(dc,151+4*step,y,step,15,blue,1,L"%llu",r.cycles);
        label(dc,151+5*step,y,step,15,white,1,L"%.2f",r.ram);
    }
    label(dc,30,474,w-60,15,gold,0,L"No tick means Windows credited no CPU time. Check cycles for work too small to show in CPU time.");
    label(dc,30,502,w-60,14,dim,0,L"CPU share = CPU milliseconds / elapsed milliseconds / %d processors × 100. Cycles are counted separately.",threadCount);
    label(dc,30,528,w-60,14,dim,0,L"Repeat longer runs to check small differences. Results stay in memory until you exit or run again.");
}
