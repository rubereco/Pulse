#include "pulse.c"
#define CHECK(expr) do{if(!(expr)){fprintf(stderr,"FAILED line %d: %s\n",__LINE__,#expr);return 1;}}while(0)
static void pump(void){
    MSG m;
    while(PeekMessageW(&m,NULL,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}
    UpdateWindow(window);
}
static void capture(const WCHAR *name){
    pump();
    HDC dc=GetDC(window),mem=CreateCompatibleDC(dc);
    BITMAPINFO b={.bmiHeader={.biSize=sizeof(BITMAPINFOHEADER),.biWidth=w,.biHeight=h,.biPlanes=1,.biBitCount=32}};
    void *bits=NULL;
    HBITMAP image=CreateDIBSection(dc,&b,DIB_RGB_COLORS,&bits,NULL,0);
    HGDIOBJ old=SelectObject(mem,image);
    draw(mem,(RECT){0,0,w,h});
    for(HWND c=GetWindow(window,GW_CHILD);c;c=GetWindow(c,GW_HWNDNEXT)){
        if(!IsWindowVisible(c))continue;
        RECT rect;GetWindowRect(c,&rect);MapWindowPoints(HWND_DESKTOP,window,(POINT*)&rect,2);
        int saved=SaveDC(mem);
        SetViewportOrgEx(mem,rect.left,rect.top,NULL);
        SendMessageW(c,WM_PRINT,(WPARAM)mem,PRF_CLIENT|PRF_NONCLIENT|PRF_CHILDREN|PRF_ERASEBKGND);
        RestoreDC(mem,saved);
    }
    GdiFlush();
    DWORD offset=sizeof(BITMAPFILEHEADER)+sizeof(BITMAPINFOHEADER);
    BITMAPFILEHEADER head={.bfType=0x4d42,.bfSize=offset+4*w*h,.bfOffBits=offset};
    FILE *f=_wfopen(name,L"wb");
    if(f){fwrite(&head,sizeof(head),1,f);fwrite(&b.bmiHeader,sizeof(b.bmiHeader),1,f);fwrite(bits,4,w*h,f);fclose(f);}
    SelectObject(mem,old);DeleteObject(image);DeleteDC(mem);ReleaseDC(window,dc);
}
// Feed known timestamps through the production buffer without polling hardware.
// This exercises the age thresholds and budget independently of GUI timer jitter.
static int replayHistory(void){
    int savedDisks=diskCount;diskCount=3;mask=ALL_LOG;
    for(int ms=500;ms>=100;ms-=400){
        for(int mode=0;mode<2;mode++){
            clearHistory();adaptive=mode;
            double begin=seconds();
            int rows=7200000/ms;
            for(int i=0;i<rows;i++){
                double t=1000.+i*ms/1000.;
                PointSample *s=pushPoint(t);CHECK(s);
                s->cadence=ms;s->temp=i%10;s->power=i%10;s->gtemp=90-s->temp;
                for(int j=0;j<threadCount+coreCount;j++)s->cores[j]=s->temp;
                for(int j=0;j<3;j++)s->drives[j]=(DiskReading){s->temp,1,2,3,j};
                if((i+1)%(5000/ms)==0)publishBatch(t+.001);
                CHECK(historyBytes+INDEX_BYTES<=HISTORY_BUDGET);
            }
            publishBatch(8200.);
            printf("Replay %d ms adaptive %d | %d input, %d points, %.3f MiB, %.1f s retained, %.1f ms replay\n",
                ms,mode,rows,samples,(historyBytes+INDEX_BYTES)/MIB,8200-point(0)->at,1000*(seconds()-begin));
            CHECK(!pending&&samples>0);
            for(int i=1;i<samples;i++)CHECK(point(i)->at>point(i-1)->at);
            if(!mode){
                CHECK(ms==100?budgetReached&&samples<rows:samples==rows);
                CHECK(point(0)->weight==1);
            }else{
                int factor=1000/ms;
                CHECK(samples==5400+1500*2+300*factor);
                CHECK(point(0)->weight==factor&&point(5400)->weight==factor/2);
                HistoryGraph columnTest={0};
                visibleRange();prepareChart(&columnTest,THREAD_LOAD,0,200);
                CHECK(columnTest.bins&&columnTest.peak==9);
                rangeView=1;CHECK(traceValue(point(0),THREAD_LOAD,0)==0);
                rangeView=2;CHECK(traceValue(point(0),DISK_ACTIVE,0)==factor-1);
                rangeView=0;free(columnTest.bins);
                CHECK(point(samples-1)->weight==1&&displayPoint(point(0))->temp==(factor-1)*.5);
                rangeView=1;CHECK(displayPoint(point(0))->temp==0&&displayPoint(point(0))->drives[2].busy==0);
                rangeView=2;CHECK(displayPoint(point(0))->temp==factor-1&&displayPoint(point(0))->cores[0]==factor-1);
                CHECK(displayPoint(point(0))->gtemp==90);rangeView=0;
                int seen=0;for(int i=0;i<samples;i++)seen+=point(i)->weight;
                CHECK(seen==rows);
            }
        }
    }
    clearHistory();CHECK(!historyBytes&&!pending&&!samples);
    diskCount=savedDisks;adaptive=TRUE;return 0;
}
int main(int argc,char **argv){
    // Explicit, network-only check. Never launch the downloaded file or request UAC.
    if(argc==2&&!strcmp(argv[1],"--check-setup")){
        WCHAR dir[MAX_PATH],path[MAX_PATH];
        DWORD len=GetTempPathW(COUNT(dir),dir);
        CHECK(len&&len<MAX_PATH-50);
        swprintf(path,COUNT(path),L"%lsPulseSetupTest-%lu.exe",dir,GetCurrentProcessId());
        HANDLE file=CreateFileW(path,GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
            NULL,CREATE_NEW,FILE_ATTRIBUTE_TEMPORARY,NULL);
        CHECK(file!=INVALID_HANDLE_VALUE);
        BOOL downloaded=downloadSetup(file);
        CloseHandle(file);
        file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
        BOOL verified=downloaded&&file!=INVALID_HANDLE_VALUE&&verifySetup(file,path);
        if(file!=INVALID_HANDLE_VALUE)CloseHandle(file);
        file=CreateFileW(path,GENERIC_READ|GENERIC_WRITE,0,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
        DWORD n=0;
        BOOL rejected=file!=INVALID_HANDLE_VALUE&&WriteFile(file,"!",1,&n,NULL)&&n==1&&!verifySetup(file,path);
        if(file!=INVALID_HANDLE_VALUE)CloseHandle(file);
        CHECK(DeleteFileW(path));
        CHECK(downloaded);CHECK(verified);CHECK(rejected);
        puts("Verified official PawnIO installer and rejected modified copy. No installation.");
        return 0;
    }
    unsigned vendorB=0x68747541,vendorD=0x69746e65,vendorC=0x444d4163;
    CHECK(amdFamily(vendorB,vendorD,vendorC,0x00800f00)==0x17);
    CHECK(amdFamily(vendorB,vendorD,vendorC,0x00a00f00)==0x19);
    CHECK(amdFamily(vendorB,vendorD,vendorC,0x00b00f00)==0x1a);
    CHECK(!amdFamily(0,vendorD,vendorC,0x00b00f00));
    CHECK(thermalOffset(0x17,L"AMD Ryzen 7 2700X")==10);
    CHECK(thermalOffset(0x19,L"AMD Ryzen 7 5800X")==0);
    AdlLog adlFixture={.sensor={[1]={1,2300},[8]={1,52},[15]={1,0},[19]={1,42},[23]={1,76},[73]={1,92}}};
    GpuData gpuFixture={0};
    decodeRadeon(&adlFixture,&gpuFixture);
    CHECK(gpuFixture.mhz==2300&&gpuFixture.tempC==52&&gpuFixture.rpmPct==0&&gpuFixture.load==42&&gpuFixture.power==92);
    adlFixture.sensor[73].supported=0;adlFixture.sensor[19].value=101;adlFixture.sensor[8].supported=0;
    decodeRadeon(&adlFixture,&gpuFixture);
    CHECK(gpuFixture.power==76&&!isfinite(gpuFixture.load)&&!isfinite(gpuFixture.tempC));
    if(argc==2&&!strcmp(argv[1],"--windows-gpu")){
        windowsGpu(TRUE,TRUE,&gpuFixture);Sleep(1200);windowsGpu(TRUE,TRUE,&gpuFixture);
        printf("Windows GPU %ls %.2f%% %.2f of %.2f GiB\n",nv.name,gpuFixture.load,gpuFixture.used,gpuFixture.total);
        releaseGpu();
        CHECK(isfinite(gpuFixture.load)&&gpuFixture.used>=0&&gpuFixture.total>0);
        return 0;
    }
    BOOL preview=argc==2&&!strcmp(argv[1],"--preview");
    BOOL timelinePreview=argc==2&&!strcmp(argv[1],"--timeline-preview");
    BOOL modePreview=argc==2&&!strcmp(argv[1],"--modes-preview");
    INITCOMMONCONTROLSEX init={sizeof(init),ICC_LISTVIEW_CLASSES};InitCommonControlsEx(&init);
    topology();findLowCpus();
    for(int i=0;i<coreCount;i++)for(int j=0;j<cores[i].count;j++)
        CHECK(physicalCore[logical[cores[i].first+j]]==i);
    CHECK(wcsstr(currentPlacement(),L"Thread "));
    printf("History payload: %zu fixed bytes, %zu bytes per disk, %zu bytes for core data\n",
        sizeof(PointSample),sizeof(DiskReading),sizeof(float)*(threadCount+coreCount));
    if(argc==2&&!strcmp(argv[1],"--replay"))return replayHistory();
    printf("Eligible low-ranked processors: %ls\n",lowList);
    DWORD_PTR original,system;
    CHECK(GetProcessAffinityMask(GetCurrentProcess(),&original,&system));
    if(lowCount)CHECK(lowMask&&!(lowMask&~original)&&lowMask!=original);
    CHECK(!applyMode(MODE_COUNT));CHECK(applyMode(STANDARD));
    CHECK(applyMode(LOW_PRIORITY)&&GetThreadPriority(GetCurrentThread())==THREAD_PRIORITY_BELOW_NORMAL);
    CHECK(applyMode(ECO)&&GetThreadPriority(GetCurrentThread())==THREAD_PRIORITY_BELOW_NORMAL);
    if(lowCount){
        CHECK(applyMode(PREFER));
        ULONG ids[64],count=0;
        CHECK(GetThreadSelectedCpuSets(GetCurrentThread(),ids,64,&count)&&count==lowCount);
        CHECK(applyMode(PINNED));
        printf("Pinned footer: %ls\n",currentPlacement());
        CHECK(lowMask & ((DWORD_PTR)1<<GetCurrentProcessorNumber()));
        GROUP_AFFINITY actual;
        CHECK(GetThreadGroupAffinity(GetCurrentThread(),&actual)&&actual.Mask==lowMask);
        CHECK(applyMode(GAMING)&&GetThreadPriority(GetCurrentThread())==THREAD_PRIORITY_BELOW_NORMAL);
        CHECK(GetThreadGroupAffinity(GetCurrentThread(),&actual)&&actual.Mask==original);
        CHECK(GetThreadSelectedCpuSets(GetCurrentThread(),ids,64,&count)&&count==lowCount);
        CHECK(applyMode(STANDARD));
        CHECK(GetThreadSelectedCpuSets(GetCurrentThread(),ids,64,&count)&&count==0);
    }
    CHECK(applyMode(STANDARD)&&GetThreadPriority(GetCurrentThread())==THREAD_PRIORITY_NORMAL);
    CHECK(fabs(percentCpu(1000,1,16)-6.25)<1e-8);
    CHECK(!wcscmp(cpuText(0),L"No tick")&&!wcscmp(cpuText(.00001),L"<0.0001%"));
    // Positive control before loading the sensor libraries or creating the UI.
    ProcessReading a,b;
    bench.process=GetCurrentProcess();bench.thread=GetCurrentThread();
    CHECK(readTarget(&a));
    while(seconds()-a.at<1.0)YieldProcessor();
    CHECK(readTarget(&b));
    CHECK(b.thread>a.thread&&b.thread-a.thread<=b.time-a.time+312500);
    printf("Busy main thread: %.4f%%\n",percentCpu((b.thread-a.thread)/10000.,b.at-a.at,1));
    bench.process=bench.thread=NULL;
    double measured=(b.time-a.time)/10000.;
    printf("Single busy thread: %.3f ms CPU over %.3f s, %llu cycles, %.4f%% machine (nominal %.4f%%)\n",
        measured,b.at-a.at,b.cycles-a.cycles,percentCpu(measured,b.at-a.at,threadCount),100./threadCount);
    CHECK(measured>0&&measured<1100*(b.at-a.at)&&b.cycles>a.cycles);
    openSensor();
    CHECK(recording&&hideToTray&&period==1&&batchSeconds==5&&adaptive&&mask==ALL_LOG);
    // Exercise persistence without reading or overwriting the user's settings.
    WCHAR key[100];swprintf(key,COUNT(key),L"Software\\PulseTest-%lu-%llu",GetCurrentProcessId(),GetTickCount64());
    settingsKey=key;
    interval=175;period=10;batchSeconds=30;adaptive=FALSE;mask=GPU_LOG|DISK_LOG;recording=hideToTray=FALSE;
    CHECK(applyMode(LOW_PRIORITY));savePreferences();CHECK(!saveFailed);
    CHECK(applyMode(STANDARD));
    interval=2000;mask=ALL_LOG;period=5;adaptive=TRUE;batchSeconds=5;recording=hideToTray=TRUE;loadPreferences();
    CHECK(interval==175&&mask==(GPU_LOG|DISK_LOG)&&period==10&&batchSeconds==30&&!adaptive&&!recording&&!hideToTray);
    CHECK(execution==LOW_PRIORITY&&applyMode(STANDARD));
    CHECK(RegDeleteKeyW(HKEY_CURRENT_USER,key)==ERROR_SUCCESS);
    temporary=TRUE;adaptive=TRUE;batchSeconds=5;interval=2000;mask=ALL_LOG;period=5;recording=hideToTray=TRUE;
    WNDCLASSW cls={.lpfnWndProc=proc,.hInstance=GetModuleHandle(NULL),.lpszClassName=L"PulseTest"};
    CHECK(RegisterClassW(&cls));
    window=CreateWindowW(cls.lpszClassName,L"Pulse tests",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        20,20,1056,751,NULL,NULL,cls.hInstance,NULL);
    CHECK(window&&grid&&searchBox);ShowWindow(window,SW_SHOWNOACTIVATE);started=TRUE;
    SensorState actual=sensorState;
    sensorState=SENSOR_MISSING;layout();CHECK(!IsWindowVisible(buttons[SENSORS]));
    temporary=FALSE;
    for(int state=SENSOR_UNSUPPORTED;state<=SENSOR_READY;state++){
        sensorState=(SensorState)state;
        BOOL available=state==SENSOR_MISSING||state==SENSOR_DENIED;
        int pages[]={OVERVIEW,SETTINGS,CORES,TASKS};
        for(int i=0;i<COUNT(pages);i++){
            view=pages[i];layout();
            CHECK(!!IsWindowVisible(buttons[SENSORS])==(available&&view!=TASKS));
        }
    }
    temporary=TRUE;view=OVERVIEW;sensorState=actual;layout();
    updateOptions();showInterval();
    command(SETTINGS);command(EXEC_PAGE);pump();
    CHECK(view==EXEC_PAGE&&IsWindowVisible(buttons[MODE0]));
    command(MODE1);CHECK(execution==LOW_PRIORITY);
    command(MODE0);CHECK(execution==STANDARD);
    if(modePreview)capture(L"local-reports/test-execution.bmp");
    command(BENCH);pump();
    CHECK(view==BENCH&&bench.modes&&testCount()==(lowCount?6:3));
    if(modePreview)capture(L"local-reports/test-modes.bmp");
    command(MODE_TEST);CHECK(!bench.modes&&testCount()==3);
    CHECK(view==BENCH&&IsWindowVisible(buttons[RUN_TEST]));
    command(MID_TEST);CHECK(bench.duration==180);
    command(LONG_TEST);CHECK(bench.duration==300);
    command(SHORT_TEST);CHECK(bench.duration==60);
    command(RETURN_VIEW);CHECK(view==SETTINGS);
    command(RETURN_VIEW);CHECK(view==OVERVIEW);
    armHistory();CHECK(samples==1&&point(0)->cores&&point(0)->count>0);
    command(RECORD);CHECK(!recording);clearHistory();CHECK(!samples);
    changeView(RAM);pump();Sleep(330);sample();
    CHECK(ram.total>0&&ram.available>0&&ram.free+ram.standby==ram.available&&ram.rate>=0);
    CHECK(fabs(ram.active+ram.modified+ram.available-ram.total)<.00001);
    printf("RAM %.2f GiB, standby %.2f GiB\n",ram.total,ram.standby);
    CHECK(!nv.tried);
    pump();CHECK(!IsWindowVisible(buttons[ZOOM30])&&!IsWindowVisible(buttons[LATEST])&&!IsWindowVisible(buttons[CLEAR]));
    if(timelinePreview)capture(L"local-reports/unrecorded.bmp");
    CHECK(chartCount==14&&!startScrub(charts[0].rect.left,charts[0].rect.top));
    if(preview)capture(L"test-ram.bmp");
    SendMessageW(buttons[H_CPU],BM_CLICK,0,0);pump();Sleep(450);sample();
    CHECK(view==CORES&&coreCount&&length==2);
    printf("%d cores, %d threads, package %.2f C %.2f W\n",coreCount,threadCount,temp,watts);
    for(int i=0;i<threadCount;i++)CHECK(frame(1)->cores[i]>=0&&frame(1)->cores[i]<=100);
    if(energyUnit){
        CHECK(temp>0&&watts>0);
        for(int i=0;i<coreCount;i++)CHECK(coreWatts[i]>=0);
    }
    if(preview)capture(L"test-cores.bmp");
    SendMessageW(buttons[TASKS],BM_CLICK,0,0);pump();Sleep(320);sample();pump();
    printf("Tasks %d\n",shownCount);
    CHECK(view==TASKS&&shownCount>0);
    if(preview)capture(L"test-tasks.bmp");
    WCHAR num[20];swprintf(num,20,L"%lu",GetCurrentProcessId());
    SetWindowTextW(searchBox,num);pump();
    int idx=0;while(idx<shownCount&&shown[idx]->pid!=GetCurrentProcessId())idx++;
    CHECK(idx<shownCount&&shown[idx]->load>=0&&shown[idx]->bytes>0);
    ListView_SetItemState(grid,idx,LVIS_SELECTED,LVIS_SELECTED);
    CHECK(selection()&&selection()->pid==GetCurrentProcessId());
    SetWindowTextW(searchBox,L"");sample();pump();
    CHECK(selection()&&selection()->pid==GetCurrentProcessId());
    for(int c=0;c<7;c++){
        NMLISTVIEW sort={.hdr={grid,12,LVN_COLUMNCLICK},.iSubItem=c};
        SendMessageW(window,WM_NOTIFY,12,(LPARAM)&sort);
        CHECK(selection()&&selection()->pid==GetCurrentProcessId());
        for(int i=1;i<shownCount;i++)CHECK(displayOrder(shown+i-1,shown+i)<=0);
    }
    SetWindowTextW(searchBox,L"none__none__none");CHECK(!selection()&&!shownCount);
    SetWindowTextW(searchBox,L"");
    changeView(OVERVIEW);pump();Sleep(450);sample();
    printf("CPU %.2f%% GPU %.1f C %.1f W %.1f%%\n",cpu,nv.tempC,nv.power,nv.load);
    CHECK(cpu>=0&&cpu<=100&&nv.tried&&snapshotData==NULL);
    if(nv.gpu)CHECK(nv.total>0&&nv.load>=0);
    if(preview)capture(L"test-overview.bmp");
    int n=length;command(PAUSE);sample();CHECK(n==length&&paused);
    command(PAUSE);CHECK(length==1&&!paused);
    command(INTERVAL);CHECK(view==SETTINGS);
    if(preview)capture(L"test-settings.bmp");
    SetWindowTextW(intervalEdit,L"0.001");command(APPLY);CHECK(invalidInterval&&interval==2000);
    SetWindowTextW(intervalEdit,L"0,1");command(APPLY);CHECK(interval==100&&view==OVERVIEW);
    for(int j=0;j<7;j++){Sleep(110);pump();}
    CHECK(length>=6&&isfinite(watts)&&isfinite(cpu));
    int value=0;CHECK(parseInterval(L".01",&value)&&value==10);
    CHECK(!parseInterval(L"61",&value)&&!parseInterval(L"3.12a",&value));
    command(INTERVAL);command(PRESET5);CHECK(interval==5000);
    command(INTERVAL);command(PRESET2);CHECK(interval==2000);
    command(DISKS);pump();Sleep(360);sample();pump();
    printf("Drives %d busy %.2f read %.3f MiB/s write %.3f MiB/s\n",diskCount,maxBusy,totalRead,totalWrite);
    CHECK(view==DISKS&&diskCount>0&&isfinite(maxBusy)&&totalRead>=0);
    if(preview)capture(L"test-disks.bmp");
    command(FREQ2);batchSeconds=1;command(RECORD);CHECK(recording&&samples==1);
    Sleep(2100);pump();CHECK(samples==2);
    CHECK(isfinite(point(1)->cpu)&&isfinite(point(1)->cores[0])&&point(1)->available>0&&point(1)->read>=0);
    command(PAUSE);recordPoint();CHECK(samples==2);
    command(PAUSE);Sleep(2100);pump();CHECK(samples>=4);
    scrollSamples(-2);CHECK(selectedPoint()==samples-3);
    if(preview){
        capture(L"test-history.bmp");
        command(H_CPU);capture(L"test-log-cores.bmp");
        command(H_RAM);capture(L"test-log-memory.bmp");
        command(H_DISK);capture(L"test-log-disks.bmp");
        command(H_SUM);
    }
    command(LATEST);CHECK(view==sections[detailMode]&&selectedPoint()==samples-1);
    command(H_SUM);command(LATEST);
    ShowWindow(window,SW_MINIMIZE);pump();CHECK(inTray&&!IsWindowVisible(window));
    n=samples;Sleep(2100);pump();CHECK(samples>n);
    restoreTray();pump();CHECK(!inTray&&!IsIconic(window)&&IsWindowVisible(window));
    // Restore late in a tray interval, just as a 400 ms History view would.
    interval=400;period=1;batchSeconds=5;showInterval();armHistory();
    for(int pass=0;pass<2;pass++){
        ShowWindow(window,SW_MINIMIZE);pump();CHECK(inTray);
        Sleep(1050);pump();
        int last=samples+pending-1;
        CHECK(point(last)->cadence==1000);
        Sleep(770);restoreTray();pump();
        Sleep(440);pump();
        CHECK(samples+pending>last+1);
        PointSample *next=point(last+1);
        printf("Restore %d: %.3f s to first reading, gap %d, CPU %.2f%%, W %.2f\n",
            pass+1,next->at-point(last)->at,next->gap,next->cpu,next->power);
        CHECK(!next->gap&&isfinite(next->cpu)&&isfinite(next->cores[0]));
        CHECK(next->at-point(last)->at<1.1);
        CHECK(!energyUnit||isfinite(next->power));
    }
    // An early return keeps the pending reading and the original deadline.
    ShowWindow(window,SW_MINIMIZE);pump();Sleep(1050);pump();
    int trayEnd=samples+pending;
    double trayTime=sessionAt;
    Sleep(180);restoreTray();pump();
    CHECK(samples==trayEnd&&!pending&&firstTick==1);
    double until=seconds()+.7;
    while(sessionAt==trayTime&&seconds()<until){Sleep(5);pump();}
    printf("Early restore interval %.3f s, first timer %llu\n",sessionAt-trayTime,(unsigned long long)firstTick);
    CHECK(sessionAt>trayTime&&sessionAt-trayTime<.55&&!firstTick);
    CHECK(!point(trayEnd)->gap);
    // A valid 2 s tray interval can exceed the entire 400 ms view's gap threshold.
    period=2;
    ShowWindow(window,SW_MINIMIZE);pump();Sleep(2100);pump();
    trayTime=sessionAt;CHECK(point(samples+pending-1)->cadence==2000);
    Sleep(1300);restoreTray();pump();
    PointSample *returned=point(samples-1);
    printf("Slow tray to 400 ms: %.3f s, gap %d\n",returned->at-trayTime,returned->gap);
    CHECK(returned->at-trayTime>1.0&&!returned->gap&&isfinite(returned->cpu));
    CHECK(!energyUnit||(chartCount>=2&&charts[0].bins[charts[0].width].state==2));
    CHECK(!nv.gpu||charts[1].bins[charts[1].width].state==2);
    period=1;
    // Pause and a genuinely late timer must still break the trace.
    CHECK(historyInterrupted(sessionAt+1.5,interval));
    command(PAUSE);command(PAUSE);
    CHECK(point(samples-1)->gap);
    // Live view uses the same tray counters for its first displayed reading.
    command(OVERVIEW);ShowWindow(window,SW_MINIMIZE);pump();
    Sleep(1050);pump();Sleep(650);restoreTray();pump();
    CHECK(!point(samples-1)->gap&&isfinite(point(samples-1)->cpu));
    CHECK(!energyUnit||isfinite(point(samples-1)->power));
    command(H_RAM);
    interval=2000;period=2;batchSeconds=1;
    command(TRAY);command(RECORD);CHECK(!recording);
    command(LOG_GPU);command(LOG_VRAM);command(LOG_CORE);command(LOG_DISK);command(RECORD);
    PointSample *last=point(samples-1);
    CHECK(mask==(CPU_LOG|RAM_LOG)&&!isfinite(last->gpu)&&!last->cores&&!last->drives&&last->ram>0&&!nv.tried);
    command(RECORD);
    command(CLEAR);CHECK(!samples);
    for(int i=0;i<7400;i++){pushPoint(1.+i);publishBatch(1.+i);}
    CHECK(samples==SPAN+1&&point(samples-1)->at-point(0)->at==SPAN);
    for(int z=0;z<COUNT(spans);z++){
        command(ZOOM30+z);visibleRange();
        CHECK(lastVisible==samples-1);
        CHECK(lastVisible-firstVisible==(spans[z]?spans[z]:SPAN));
    }
    command(ZOOM30);cursor=point(300)->at;visibleRange();
    CHECK(firstVisible==285&&lastVisible==315);
    scrollSamples(-1);visibleRange();CHECK(firstVisible==285&&lastVisible==315);
    command(LATEST);visibleRange();CHECK(!cursor&&lastVisible==samples-1);
    command(ZOOM_ALL);visibleRange();
    selectX(52);CHECK(selectedPoint()==0);
    command(CLEAR);command(OVERVIEW);
    CHECK(!replayHistory());
    command(SETTINGS);command(ADAPT);CHECK(!adaptive);
    command(ADAPT);CHECK(adaptive);
    batchSeconds=5;period=1;interval=500;showInterval();
    command(OVERVIEW);command(ZOOM60);command(RECORD);CHECK(recording&&samples==1);
    CHECK(IsWindowVisible(buttons[ZOOM30])&&IsWindowVisible(buttons[LATEST]));
    int reads=historyReads;
    double start=seconds();
    BOOL sawTail=FALSE;
    while(historyReads<(unsigned)reads+10&&seconds()-start<7){
        Sleep(10);pump();
        if(pending){
            if(!sawTail){
                int before=pending;
                command(H_GPU);pump();CHECK(pending==before&&chartCount==8);
                command(H_SUM);pump();CHECK(pending==before&&chartCount==7);
            }
            sawTail=TRUE;
            CHECK(lastVisible==samples+pending-1&&selectedPoint()==lastVisible);
            CHECK(charts[0].last==lastVisible);
        }
    }
    CHECK(sawTail);
    CHECK(historyReads==(unsigned)reads+10&&samples==11&&pending==0);
    printf("500 ms batch: %d new readings, %.3f s\n",samples-1,seconds()-start);
    CHECK(fabs(point(10)->cpu-cpu)<.001);
    if(isfinite(nv.load))CHECK(fabs(point(10)->gpu-nv.load)<.001);
    pump();CHECK(chartCount==7&&IsWindowVisible(buttons[LATEST]));
    if(timelinePreview)capture(L"local-reports/live-summary.bmp");
    RECT livePlot=charts[0].rect;
    CHECK(startScrub((livePlot.left+livePlot.right)/2,livePlot.top));
    ReleaseCapture();pump();
    CHECK(view==OVERVIEW&&zoom==1&&selectedPoint()>0&&selectedPoint()<samples-1);
    command(ZOOM_ALL);command(LATEST);pump();CHECK(view==OVERVIEW&&!cursor);
    command(H_GPU);pump();CHECK(view==H_GPU&&chartCount==8);
    if(timelinePreview)capture(L"local-reports/live-gpu.bmp");
    command(LATEST);pump();CHECK(detailMode==2);
    command(H_SUM);pump();
    if(modePreview){
        command(SETTINGS);capture(L"local-reports/test-batch-settings.bmp");
        command(OVERVIEW);capture(L"local-reports/test-batch-history.bmp");
    }
    DriveLabel firstDisk=driveLabels[point(10)->drives[0].id];
    Drive replacement=drives[0];
    wcscpy(replacement.name,L"Test replacement");
    CHECK(driveKey(&replacement)!=point(10)->drives[0].id);
    CHECK(!wcscmp(firstDisk.name,driveLabels[point(10)->drives[0].id].name));
    command(LATEST);pump();
    CHECK(samples>=11&&chartCount==7);
    CHECK(isfinite(point(10)->physical)&&point(10)->physical>0);
    CHECK(fabs(point(10)->cached-point(10)->standby-point(10)->modified)<.001);
    if(nv.gpu)CHECK(point(10)->videoTotal>0);
    if(timelinePreview)capture(L"local-reports/history-summary.bmp");
    command(H_CPU);pump();
    CHECK(chartCount>=2+min(8,coreCount)*2);
    RECT chart=charts[3].rect;
    CHECK(startScrub((chart.left+chart.right)/2,chart.bottom));
    ReleaseCapture();pump();
    CHECK(selectedPoint()>0&&selectedPoint()<samples-1);
    int target=selectedPoint();
    if(timelinePreview)capture(L"local-reports/history-cores.bmp");
    command(H_DISK);pump();CHECK(selectedPoint()==target&&chartCount==1+4*min(diskCount,3));
    CHECK(!isnan(traceValue(point(target),DISK_ACTIVE,point(target)->drives[0].id)));
    CHECK(isnan(traceValue(point(target),DISK_ACTIVE,9999)));
    if(timelinePreview)capture(L"local-reports/history-disks.bmp");
    command(H_RAM);pump();CHECK(selectedPoint()==target&&chartCount==14);
    if(timelinePreview)capture(L"local-reports/history-memory.bmp");
    command(H_GPU);pump();CHECK(selectedPoint()==target&&chartCount==8);
    if(timelinePreview)capture(L"local-reports/history-gpu.bmp");
    command(RANGES);pump();CHECK(rangeView==1&&selectedPoint()==target);
    command(RANGES);pump();CHECK(rangeView==2&&selectedPoint()==target);
    if(timelinePreview){
        SetWindowPos(window,NULL,0,0,880,650,SWP_NOZORDER|SWP_NOMOVE);
        command(H_CPU);capture(L"local-reports/history-small.bmp");
    }
    int retained=chartSamples();
    command(RECORD);pump();CHECK(!recording&&!cursor&&chartSamples()==retained&&!IsWindowVisible(buttons[ZOOM_ALL]));
    command(CLEAR);command(OVERVIEW);
    CHECK(!samples&&!labelCount&&!charts[0].bins);
    ShowWindow(window,SW_MINIMIZE);pump();n=length;sample();CHECK(n==length&&!offscreen);
    ShowWindow(window,SW_RESTORE);pump();CHECK(length==1);
    CHECK(nv.gpu==NULL||isfinite(nv.power));
    releaseGpu();
    if(sensor!=INVALID_HANDLE_VALUE)CloseHandle(sensor);
    DestroyWindow(window);
    puts("Passed");
    return 0;
}
