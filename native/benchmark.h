#pragma once
// Only the controller polls Windows. No messages to the test process in the timed interval.
typedef struct {double at; uint64_t time,cycles,thread;} ProcessReading;
typedef struct {double elapsed,ms,ram; uint64_t cycles; int points; BOOL valid; double threadMs,workMs;int hits,runs;} Result;
static struct {
    HANDLE process,job,thread;
    DWORD pid;
    HWND target;
    int row,duration,groups,cadence,initial,live,ramCount;
    double start,ready,ram;
    BOOL running,measuring,modes;
    int pass;
    ProcessReading base;
    Result results[MODE_COUNT];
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
static BOOL readTarget(ProcessReading *r){
    FILETIME a,b,k,u;
    if(!readProcess(bench.process,r)||!GetThreadTimes(bench.thread,&a,&b,&k,&u))return FALSE;
    r->thread=ticks(k)+ticks(u);
    return TRUE;
}
static int testCount(void){return bench.modes?(lowCount?MODE_COUNT:3):3;}
static int testMode(void){return bench.modes?bench.row:STANDARD;}
static BOOL testRecording(void){return bench.modes||bench.row!=0;}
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
    if(bench.thread){CloseHandle(bench.thread);bench.thread=NULL;}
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
    swprintf(cmd,COUNT(cmd),L"\"%ls\" --benchmark --tray --probe --history-seconds=%d --groups=%d --mode=%d %ls",
        path,bench.cadence,!bench.modes&&bench.row==1?CPU_LOG|RAM_LOG:bench.groups,testMode(),testRecording()?L"--record":L"--no-history");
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
    bench.thread=pi.hThread;
    bench.start=seconds();bench.ready=0;bench.ram=0;bench.ramCount=0;
    return ok;
}
static void runBench(void){
    if(bench.running){stopBench(L"Cancelled. Completed rows are shown below.");return;}
    memset(bench.results,0,sizeof(bench.results));
    bench.row=bench.pass=0;bench.groups=bench.modes?ALL_LOG:mask;bench.cadence=bench.modes?1:period;bench.running=TRUE;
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
        if(probeCounter(16)!=testMode()){stopBench(L"Windows declined the requested execution mode.");return;}
        bench.initial=probeCounter(10);bench.live=probeCounter(11);
        if(bench.live<0||bench.initial<0||(testRecording()?bench.initial<1:bench.initial!=0)){stopBench(L"Unexpected startup counters. Run again.");return;}
        bench.ready=now;
    }
    if(!bench.measuring){
        // Begin between timer firings. No window messages until after the last reading.
        if(now-bench.ready<3.25)return;
        if(!readTarget(&bench.base)){stopBench(L"Windows CPU counters unavailable.");return;}
        bench.measuring=TRUE;
    }
    PROCESS_MEMORY_COUNTERS mem;
    if(!GetProcessMemoryInfo(bench.process,&mem,sizeof(mem))){stopBench(L"Memory counter unavailable.");return;}
    bench.ram+=mem.WorkingSetSize/MIB;bench.ramCount++;
    double target=bench.duration/(bench.modes?2.:1.);
    if(now-bench.base.at<target)return;
    ProcessReading end;
    if(!readTarget(&end)||end.thread<bench.base.thread||end.time<bench.base.time||end.cycles<bench.base.cycles){
        stopBench(L"Invalid CPU counters. Run again.");return;
    }
    double elapsed=end.at-bench.base.at;
    DWORD_PTR count;
    if(!SendMessageTimeoutW(bench.target,WM_APP+13,(WPARAM)(bench.base.at*1000),(LPARAM)(end.at*1000),
            SMTO_BLOCK|SMTO_ABORTIFHUNG,500,&count)){stopBench(L"Sample count unavailable.");return;}
    int points=(int)count;
    DWORD_PTR hits=0,micros=0;
    for(int id=17;id<=18;id++)if(!SendMessageTimeoutW(bench.target,WM_APP+id,(WPARAM)(bench.base.at*1000),
        (LPARAM)(end.at*1000),SMTO_BLOCK|SMTO_ABORTIFHUNG,500,id==17?&hits:&micros)){
        stopBench(L"Placement counters unavailable.");return;
    }
    if(probeCounter(16)!=testMode()||probeCounter(12)!=1||IsWindowVisible(bench.target)||probeCounter(11)!=bench.live||
       elapsed>target+2||points<0||hits>count||(testRecording()?points<1||fabs(points-elapsed/bench.cadence)>1.1:points!=0)){
        stopBench(L"Tray state, timing or sample count changed unexpectedly. Run again.");return;
    }
    Result *r=bench.results+bench.row;
    r->elapsed+=elapsed;r->ms+=(end.time-bench.base.time)/10000.;
    r->threadMs+=(end.thread-bench.base.thread)/10000.;
    r->ram+=bench.ram/bench.ramCount;r->cycles+=end.cycles-bench.base.cycles;
    r->points+=points;r->hits+=(int)hits;r->workMs+=micros/1000.;r->valid=TRUE;r->runs++;
    closeTarget();
    bench.row+=bench.pass?-1:1;
    if(bench.modes&&!bench.pass&&bench.row==testCount()){bench.pass=1;bench.row--;}
    if(bench.row<0||bench.row==testCount()){stopBench(L"Complete. All runs stayed in the tray with live updates stopped.");return;}
    if(!launchTarget())stopBench(L"Could not start the next test copy.");
}
// A native dialog makes the owner-drawn table available as plain, copyable text.
static void showResults(void){
    WCHAR text[4096];
    swprintf(text,COUNT(text),L"%ls   •   %d logical processors\n%ls\n\n",
        bench.modes?L"Execution modes":L"History",threadCount,
        bench.running?L"In progress. Completed measurements so far.":bench.status?bench.status:L"Choose Run comparison to begin.");
    if(bench.modes&&lowCount){
        wcscat(text,L"Low-ranked logical processors   ");wcscat(text,lowList);wcscat(text,L"\n\n");
    }
    for(int i=0;i<testCount();i++){
        Result r=bench.results[i];
        if(!r.valid)continue;
        WCHAR lineText[480],placement[90]=L"";
        if(bench.modes&&lowCount)swprintf(placement,COUNT(placement),L"   •   %d low hits",r.hits);
        swprintf(lineText,COUNT(lineText),L"%ls   •   %.2f seconds   •   %d samples%ls\n"
            L"Total CPU %ls   •   Main thread %ls   •   %.3f CPU ms   •   %.3f thread ms\n"
            L"%llu cycles   •   %.2f MiB   •   %ls per sample\n\n",
            bench.modes?modeNames[i]:rowNames[i],r.elapsed,r.points,placement,
            cpuText(percentCpu(r.ms,r.elapsed,threadCount)),cpuText(percentCpu(r.threadMs,r.elapsed,1)),
            r.ms,r.threadMs,r.cycles,r.ram/r.runs,r.points?number(r.workMs/r.points,3,L" ms"):L"—");
        wcscat(text,lineText);
    }
    wcscat(text,L"No tick means no credited CPU time. Press Ctrl+C to copy this summary.");
    MessageBoxW(window,text,L"Pulse benchmark results",MB_OK);
}
static void benchmarkView(HDC dc){
    label(dc,134,85,365,22,white,0,bench.modes?L"Execution benchmark":L"History benchmark");
    label(dc,w-355,89,195,14,dim,1,L"%d logical CPUs   •   Tray",threadCount);
    card(dc,24,128,w-48,115);
    label(dc,44,142,145,16,mint,0,L"Time per row");
    if(bench.modes){
        label(dc,44,184,w-88,15,white,0,L"All sensors every second   •   Two passes in opposite order   •   About %d min total with warmup",
            (bench.duration+8)*testCount()/60+1);
        label(dc,44,211,w-88,14,dim,0,lowCount?L"Low CPU hits count samples started on logical processors %ls. Poll time is elapsed time per sample.":L"No distinct CPU ranks available. Placement modes skipped.",lowList);
    }else{
        int groups=bench.cadence?bench.groups:mask;
        WCHAR list[90]=L"";
        const WCHAR *names[]={L"CPU",L"GPU",L"RAM",L"VRAM",L"Disks",L"Cores"};
        for(int i=0;i<6;i++)if(groups&(1<<i)){if(list[0])wcscat(list,L", ");wcscat(list,names[i]);}
        label(dc,44,184,w-88,15,white,0,L"Three runs in Standard mode. Use Test modes to compare CPU scheduling.");
        label(dc,44,211,w-88,14,dim,0,L"Interval   %d s     •     Selected groups   %ls",bench.cadence?bench.cadence:period,list);
    }
    const WCHAR **rows=bench.modes?modeNames:rowNames;
    if(bench.running){
        int total=testCount()*(bench.modes?2:1),duration=bench.duration/(bench.modes?2:1);
        int remain=bench.measuring?(int)ceil(duration-seconds()+bench.base.at):duration;
        label(dc,30,253,w-60,16,mint,0,L"%d / %d     %ls    •    %ls     %d s left in run     •     PID %lu",
            bench.pass?total-bench.row:bench.row+1,total,rows[bench.row],bench.measuring?L"Measuring":L"Warming up",max(0,remain),bench.pid);
    }else label(dc,30,253,w-60,15,dim,0,L"%ls",bench.status?bench.status:
        L"Run comparison starts temporary copies of Pulse. Your current session continues.");
    card(dc,24,288,w-48,207);
    int step=(w-167)/8;
    const WCHAR *cols[]={L"Seconds",L"Samples",L"CPU ms",L"Total CPU",L"Thread",L"M cycles",bench.modes?L"Low hits":L"Poll ms",bench.modes?L"Poll ms":L"Avg MiB"};
    for(int j=0;j<8;j++)label(dc,126+j*step,299,step,14,dim,1,L"%ls",cols[j]);
    for(int i=0;i<testCount();i++){
        Result r=bench.results[i];int y=327+i*(bench.modes?26:44);
        label(dc,38,y,95,14,white,0,L"%ls",rows[i]);
        if(!r.valid)continue;
        label(dc,126,y,step,14,white,1,L"%.2f",r.elapsed);
        label(dc,126+step,y,step,14,white,1,L"%d",r.points);
        label(dc,126+2*step,y,step,14,white,1,L"%.3f",r.ms);
        label(dc,126+3*step,y,step,14,r.ms?mint:gold,1,L"%ls",cpuText(percentCpu(r.ms,r.elapsed,threadCount)));
        label(dc,126+4*step,y,step,14,r.threadMs?mint:gold,1,L"%ls",cpuText(percentCpu(r.threadMs,r.elapsed,1)));
        label(dc,126+5*step,y,step,14,blue,1,L"%.4f",r.cycles/1e6);
        if(bench.modes)label(dc,126+6*step,y,step,14,white,1,L"%ls",lowCount?number(r.hits,0,L""):L"—");
        else label(dc,126+7*step,y,step,14,white,1,L"%.2f",r.ram/r.runs);
        label(dc,126+(bench.modes?7:6)*step,y,step,14,white,1,L"%ls",r.points?number(r.workMs/r.points,3,L""):L"—");
    }
    label(dc,30,506,w-60,14,gold,0,L"No tick means Windows credited no CPU time. M cycles shows millions of process cycles.");
    label(dc,30,532,w-60,14,dim,0,L"Total CPU shows Pulse’s share of the PC. Thread compares its main thread with one logical processor.");
}
