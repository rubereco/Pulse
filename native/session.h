#pragma once
#include <shellapi.h>
static BOOL recording=TRUE,hideToTray=TRUE,inTray;
#include "preferences.h"
#include "history.h"
static HWND intervalEdit;
static UINT trayRestart;
static NOTIFYICONDATAW tray;
static Times recordedTimes[65];
static Energy recordedEnergy[65];
static double lastHardware,storedCorePower[64],storedPower,storedTemp;
static GpuData storedGpu;
static DWORD recordedPages;
static double recordedPageTime;
#define TRAY_EVENT (WM_APP+2)
static void resetHistoryCounters(void){
    sessionAt=lastHardware=recordedPageTime=0;
    memset(recordedTimes,0,sizeof(recordedTimes));
    memset(recordedEnergy,0,sizeof(recordedEnergy));
}
static int captureInterval(void){
    return inTray||IsIconic(window)?period*1000:interval;
}
// The interval spanning a timer switch began on the old cadence. Compare
// against both ends so a normal tray interval is not treated as a suspension.
static BOOL historyInterrupted(double now,int ms){
    if(!sessionAt||!(samples+pending))return FALSE;
    int previous=point(samples+pending-1)->cadence;
    return now-sessionAt>2.5*max(previous,ms)/1000.;
}
static int driveKey(Drive *d){
    for(int i=0;i<labelCount;i++){
        DriveLabel *l=&driveLabels[i];
        if(l->number==d->id&&!wcscmp(l->name,d->name)&&!wcscmp(l->letters,d->letters)&&
           (l->size==d->size||(isnan(l->size)&&isnan(d->size))))return i;
    }
    if(labelCount==COUNT(driveLabels))return -1-d->id;
    DriveLabel *l=&driveLabels[labelCount];
    l->number=d->id;l->size=d->size;
    wcscpy(l->name,d->name);wcscpy(l->letters,d->letters);
    return labelCount++;
}
static void setMemory(PointSample *s,MemoryData m){
    s->physical=m.total;s->active=m.active;s->cached=m.standby+m.modified;
    s->committedPct=m.limit>0?100*m.commit/m.limit:NAN;
    s->ram=m.total-m.available;s->available=m.available;s->standby=m.standby;
    s->modified=m.modified;s->free=m.free;s->commit=m.commit;s->limit=m.limit;s->rate=m.rate;
}
static void recordDrives(PointSample *s,double now){
    readDrives(now); // readDrives caches the live poll for this timestamp.
    for(int i=0;i<s->count;i++){
        Drive *d=drives+i;
        s->drives[i]=(DiskReading){d->busy,d->read,d->write,d->valid?d->queue:NAN,driveKey(d)};
    }
    s->busy=maxBusy;s->read=totalRead;s->write=totalWrite;
}
// Called exactly once per display tick, or by the recording timer when no live view runs.
static void capturePoint(double now,int live,const double *loads){
    if(!recording||paused)return;
    int ms=captureInterval();
    if(historyInterrupted(now,ms))resetHistoryCounters();
    if((mask&DISK_LOG)&&!scanned)scanDrives();
    PointSample *s=pushPoint(now);
    if(!s){budgetReached=TRUE;return;}
    s->gap=!sessionAt;s->cadence=ms;
    if(temporary){
        DWORD n=GetCurrentProcessorNumber();
        s->onLow=n<sizeof(lowMask)*8&&(lowMask&((DWORD_PTR)1<<n))!=0;
    }
    BOOL hardware=!lastHardware||now-lastHardware>=.25;
    if(hardware)lastHardware=now;
    if(mask&CPU_LOG){
        if(live==OVERVIEW||live==CORES){
            s->cpu=cpu;s->temp=temp;s->power=watts;
            recordedTimes[64]=prior[64];recordedEnergy[64]=counters[64];
        }else{
            s->cpu=cpuUsage(recordedTimes);
            if(hardware){storedTemp=temperature();storedPower=power(64,now,recordedEnergy);}
            s->temp=storedTemp;s->power=storedPower;
        }
    }
    if(s->cores){
        double scratch[64];
        if(live!=CORES){
            sampleCores(scratch,now,hardware,recordedTimes,recordedEnergy,storedCorePower);
            loads=scratch;
        }else{
            memcpy(recordedTimes,prior,threadCount*sizeof(Times));
            memcpy(recordedEnergy,counters,coreCount*sizeof(Energy));
        }
        for(int j=0;j<threadCount;j++)s->cores[j]=loads[j];
        for(int i=0;i<coreCount;i++)s->cores[threadCount+i]=live==CORES?coreWatts[i]:storedCorePower[i];
    }
    if(mask&RAM_LOG){
        MemoryData m;
        if(live==RAM||live==OVERVIEW){
            m=ram;recordedPages=previousPages;recordedPageTime=pageTime;
        }
        else queryMemory(now,&m,&recordedPages,&recordedPageTime);
        setMemory(s,m);
    }
    if(mask&(GPU_LOG|VRAM_LOG)){
        if(live!=OVERVIEW&&live!=H_GPU&&hardware)queryGpu(mask&GPU_LOG,mask&VRAM_LOG,&storedGpu);
        GpuData *g=(live==OVERVIEW||live==H_GPU)?&nv:&storedGpu;
        if(mask&GPU_LOG){s->gpu=g->load;s->gtemp=g->tempC;s->gpower=g->power;s->clock=g->mhz;s->fan=g->rpmPct;}
        if(mask&VRAM_LOG){s->vram=g->used;s->videoTotal=g->total;}
    }
    if(mask&DISK_LOG)recordDrives(s,now);
    if(temporary)s->sampleMs=(float)((seconds()-now)*1000);
    sessionAt=now;
    if(!batchAt||now-batchAt>=batchSeconds||ms>=batchSeconds*1000)publishBatch(now);
}
static void recordPoint(void){capturePoint(seconds(),0,NULL);}
static void clearHistory(void){
    emptyQueues();resetHistoryCounters();
}
static BOOL addTray(void){
    tray=(NOTIFYICONDATAW){.cbSize=sizeof(tray),.hWnd=window,.uID=1,
        .uFlags=NIF_ICON|NIF_TIP|NIF_MESSAGE,.uCallbackMessage=TRAY_EVENT,
        .hIcon=LoadIconW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(102))};
    wcscpy(tray.szTip,recording&&!paused?L"Pulse • Recording history":L"Pulse • Monitoring suspended");
    return Shell_NotifyIconW(NIM_ADD,&tray);
}
static void removeTray(void){
    if(inTray)Shell_NotifyIconW(NIM_DELETE,&tray);
    inTray=FALSE;
}
static void restoreTray(void){
    removeTray();ShowWindow(window,SW_RESTORE);SetForegroundWindow(window);
}
static void trayEvent(LPARAM event){
    if(event==WM_LBUTTONUP||event==WM_LBUTTONDBLCLK){restoreTray();return;}
    if(event!=WM_RBUTTONUP&&event!=WM_CONTEXTMENU)return;
    HMENU menu=CreatePopupMenu();
    AppendMenuW(menu,MF_STRING,1,L"Open Pulse");AppendMenuW(menu,MF_STRING,2,L"Exit Pulse");
    POINT p;GetCursorPos(&p);SetForegroundWindow(window);
    int action=TrackPopupMenu(menu,TPM_RIGHTBUTTON|TPM_RETURNCMD,p.x,p.y,0,window,NULL);
    DestroyMenu(menu);
    if(action==1)restoreTray();
    if(action==2)PostMessageW(window,WM_CLOSE,0,0);
}
static BOOL parseInterval(const WCHAR *s,int *out){
    int whole=0,frac=0,scale=100;
    if(*s!='.'&&*s!=','&&(*s<'0'||*s>'9'))return FALSE;
    while(*s>='0'&&*s<='9'){
        whole=whole*10+(*s++-'0');
        if(whole>60)return FALSE;
    }
    if(*s=='.'||*s==','){
        s++;
        while(*s>='0'&&*s<='9'&&scale){frac+=(*s++-'0')*scale;scale/=10;}
    }
    int ms=whole*1000+frac;
    if(*s||ms<10||ms>60000)return FALSE;
    *out=ms;return TRUE;
}
static const WCHAR *intervalTitle(int ms){
    static WCHAR title[32];
    swprintf(title,32,L"%.5g s",ms/1000.);
    return title;
}
