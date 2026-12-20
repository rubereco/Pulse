#pragma once
#include <shellapi.h>
// One slot per second at the fastest recording rate. Only occupied slots
// allocate optional core and physical drive data.
#define SPAN 7200
#define SLOTS (SPAN+1)
typedef struct {float busy,read,write,queue;int id;} DiskReading;
typedef struct {
    double at;
    SYSTEMTIME time;
    int groups,cadence,count;
    BOOL gap;
    BOOL onLow;
    float sampleMs;
    float cpu,gpu,temp,gtemp,power,gpower,ram,vram,read,write,busy,clock,fan;
    float available,standby,modified,free,commit,limit,rate;
    float *cores;
    DiskReading *drives;
} PointSample;
static PointSample session[SLOTS];
static int oldest,samples,detailPage,detailMode;
static double cursor,sessionAt;
static BOOL recording=TRUE,hideToTray=TRUE,inTray;
#include "preferences.h"
static HWND intervalEdit;
static UINT trayRestart;
static NOTIFYICONDATAW tray;
static Times recordedTimes[65];
static Energy recordedEnergy[65];
static Drive recordedDrives[DISK_LIMIT];
static unsigned recordedVersion;
static DWORD recordedPages;
static double recordedPageTime;
#define TRAY_EVENT (WM_APP+2)
static PointSample *point(int i){return session+(oldest+i)%SLOTS;}
static int selectedPoint(void){
    if(!cursor||samples<2)return samples-1;
    int a=0,b=samples-1;
    while(a<b){
        int mid=(a+b)/2;
        if(point(mid)->at<cursor)a=mid+1;else b=mid;
    }
    return a>0&&cursor-point(a-1)->at<point(a)->at-cursor?a-1:a;
}
static void disposePoint(PointSample *s){
    free(s->cores);free(s->drives);
    *s=(PointSample){0};
}
static PointSample *pushPoint(double now){
    while(samples && (samples==SLOTS||now-point(0)->at>SPAN)){
        disposePoint(point(0));oldest=(oldest+1)%SLOTS;samples--;
    }
    PointSample *s=point(samples++);
    s->at=now;GetLocalTime(&s->time);
    s->groups=mask;s->cadence=period;
    s->cpu=s->gpu=s->temp=s->gtemp=s->power=s->gpower=s->ram=s->vram=NAN;
    s->read=s->write=s->busy=s->clock=s->fan=NAN;
    s->available=s->standby=s->modified=s->free=s->commit=s->limit=s->rate=NAN;
    return s;
}
static void resetHistoryCounters(void){
    sessionAt=0;recordedVersion=0;recordedPageTime=0;
    memset(recordedTimes,0,sizeof(recordedTimes));
    memset(recordedEnergy,0,sizeof(recordedEnergy));
}
static void recordDrives(PointSample *s){
    if(!scanned)scanDrives();
    if(recordedVersion!=scanVersion){
        memcpy(recordedDrives,drives,sizeof(drives));recordedVersion=scanVersion;
        for(int i=0;i<diskCount;i++)recordedDrives[i].ready=FALSE;
    }
    if(!diskCount)return;
    s->drives=calloc(diskCount,sizeof(*s->drives));
    if(!s->drives)return;
    s->count=diskCount;
    for(int i=0;i<diskCount;i++){
        Drive *d=recordedDrives+i;sampleDrive(d);
        s->drives[i]=(DiskReading){d->busy,d->read,d->write,d->valid?d->queue:NAN,d->id};
        if(!isfinite(d->busy))continue;
        if(!isfinite(s->busy))s->read=s->write=s->busy=0;
        s->read+=d->read;s->write+=d->write;s->busy=fmax(s->busy,d->busy);
    }
}
static void recordPoint(void){
    if(!recording||paused)return;
    double now=seconds();
    if(sessionAt&&now-sessionAt<period*.9)return;
    if(sessionAt&&now-sessionAt>period*2.5)resetHistoryCounters();
    PointSample *s=pushPoint(now);s->gap=!sessionAt;
    if(temporary){
        DWORD n=GetCurrentProcessorNumber();
        s->onLow=n<sizeof(lowMask)*8&&(lowMask&((DWORD_PTR)1<<n))!=0;
    }
    if(mask&CPU_LOG){
        s->cpu=cpuUsage(recordedTimes);s->temp=temperature();
        s->power=power(64,now,recordedEnergy);
    }
    if((mask&CORE_LOG)&&coreCount){
        double loads[64],powers[64];
        sampleCores(loads,now,TRUE,recordedTimes,recordedEnergy,powers);
        s->cores=malloc((threadCount+coreCount)*sizeof(float));
        if(s->cores){
            for(int j=0;j<threadCount;j++)s->cores[j]=loads[j];
            for(int i=0;i<coreCount;i++)s->cores[threadCount+i]=powers[i];
        }
    }
    if(mask&RAM_LOG){
        MemoryData m={0};queryMemory(now,&m,&recordedPages,&recordedPageTime);
        s->ram=m.total-m.available;s->available=m.available;s->standby=m.standby;
        s->modified=m.modified;s->free=m.free;s->commit=m.commit;s->limit=m.limit;s->rate=m.rate;
    }
    if(mask&(GPU_LOG|VRAM_LOG)){
        GpuData g={0};queryGpu(mask&GPU_LOG,mask&VRAM_LOG,&g);
        s->gpu=g.load;s->gtemp=g.tempC;s->gpower=g.power;s->vram=g.used;
        s->clock=g.mhz;s->fan=g.rpmPct;
    }
    if(mask&DISK_LOG)recordDrives(s);
    if(temporary)s->sampleMs=(float)((seconds()-now)*1000);
    sessionAt=now;
}
static void clearHistory(void){
    for(int i=0;i<samples;i++)disposePoint(point(i));
    oldest=samples=detailPage=0;cursor=0;resetHistoryCounters();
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
