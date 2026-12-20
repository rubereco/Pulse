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
int main(int argc,char **argv){
    BOOL preview=argc==2&&!strcmp(argv[1],"--preview");
    INITCOMMONCONTROLSEX init={sizeof(init),ICC_LISTVIEW_CLASSES};InitCommonControlsEx(&init);
    topology();
    CHECK(fabs(percentCpu(1000,1,16)-6.25)<1e-8);
    CHECK(!wcscmp(cpuText(0),L"No tick")&&!wcscmp(cpuText(.00001),L"<0.0001%"));
    // Positive control before loading the sensor libraries or creating the UI.
    ProcessReading a,b;
    CHECK(readProcess(GetCurrentProcess(),&a));
    while(seconds()-a.at<1.0)YieldProcessor();
    CHECK(readProcess(GetCurrentProcess(),&b));
    double measured=(b.time-a.time)/10000.;
    printf("Single busy thread: %.3f ms CPU over %.3f s, %llu cycles, %.4f%% machine (nominal %.4f%%)\n",
        measured,b.at-a.at,b.cycles-a.cycles,percentCpu(measured,b.at-a.at,threadCount),100./threadCount);
    CHECK(measured>0&&measured<1100*(b.at-a.at)&&b.cycles>a.cycles);
    openSensor();
    CHECK(recording&&hideToTray&&period==5&&mask==ALL_LOG);
    // Exercise persistence without reading or overwriting the user's settings.
    WCHAR key[100];swprintf(key,COUNT(key),L"Software\\PulseTest-%lu-%llu",GetCurrentProcessId(),GetTickCount64());
    settingsKey=key;
    interval=175;period=10;mask=GPU_LOG|DISK_LOG;recording=hideToTray=FALSE;
    savePreferences();CHECK(!saveFailed);
    interval=2000;mask=ALL_LOG;period=5;recording=hideToTray=TRUE;loadPreferences();
    CHECK(interval==175&&mask==(GPU_LOG|DISK_LOG)&&period==10&&!recording&&!hideToTray);
    CHECK(RegDeleteKeyW(HKEY_CURRENT_USER,key)==ERROR_SUCCESS);
    temporary=TRUE;interval=2000;mask=ALL_LOG;period=5;recording=hideToTray=TRUE;
    WNDCLASSW cls={.lpfnWndProc=proc,.hInstance=GetModuleHandle(NULL),.lpszClassName=L"PulseTest"};
    CHECK(RegisterClassW(&cls));
    window=CreateWindowW(cls.lpszClassName,L"Pulse tests",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        20,20,1056,751,NULL,NULL,cls.hInstance,NULL);
    CHECK(window&&grid&&searchBox);ShowWindow(window,SW_SHOWNOACTIVATE);started=TRUE;
    updateOptions();showInterval();
    command(SETTINGS);command(BENCH);pump();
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
    if(preview)capture(L"test-ram.bmp");
    SendMessageW(buttons[CORES],BM_CLICK,0,0);pump();Sleep(450);sample();
    CHECK(view==CORES&&coreCount&&length==2);
    printf("%d cores, %d threads, package %.2f C %.2f W\n",coreCount,threadCount,temp,watts);
    for(int i=0;i<threadCount;i++)CHECK(frame(1)->load[i]>=0&&frame(1)->load[i]<=100);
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
    command(FREQ2);command(HISTORY);command(RECORD);CHECK(recording&&samples==1);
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
    command(LIVE);CHECK(selectedPoint()==samples-1);
    ShowWindow(window,SW_MINIMIZE);pump();CHECK(inTray&&!IsWindowVisible(window));
    n=samples;Sleep(2100);pump();CHECK(samples>n);
    restoreTray();pump();CHECK(!inTray&&!IsIconic(window)&&IsWindowVisible(window));
    command(TRAY);command(RECORD);CHECK(!recording);
    command(LOG_GPU);command(LOG_VRAM);command(LOG_CORE);command(LOG_DISK);command(RECORD);
    PointSample *last=point(samples-1);
    CHECK(mask==(CPU_LOG|RAM_LOG)&&!isfinite(last->gpu)&&!last->cores&&!last->drives&&last->ram>0&&!nv.tried);
    command(RECORD);
    command(CLEAR);CHECK(!samples);
    for(int i=0;i<7400;i++)pushPoint(1.+i);
    CHECK(samples==SLOTS&&point(samples-1)->at-point(0)->at==SPAN);
    selectX(52);CHECK(selectedPoint()==0);
    command(CLEAR);command(OVERVIEW);
    ShowWindow(window,SW_MINIMIZE);pump();n=length;sample();CHECK(n==length&&!offscreen);
    ShowWindow(window,SW_RESTORE);pump();CHECK(length==1);
    CHECK(nv.gpu==NULL||isfinite(nv.power));
    releaseGpu();
    if(sensor!=INVALID_HANDLE_VALUE)CloseHandle(sensor);
    DestroyWindow(window);
    puts("Passed");
    return 0;
}
