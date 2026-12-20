#pragma once
#include <shellapi.h>
// Fixed two-hour ring. No file, registry or preferences store.
#define SLOTS 3601
#define SPAN 7200
typedef struct {
    double at;
    SYSTEMTIME time;
    float cpu,gpu,temp,gtemp,power,gpower,ram,vram,read,write,busy;
} PointSample;
static PointSample session[SLOTS];
static int oldest,samples;
static double cursor,sessionAt;
static uint64_t sessionIdle,sessionTicks;
static DWORD sessionEnergy;
static BOOL sessionHasEnergy,recording,hideToTray,inTray;
static HWND intervalEdit;
static UINT trayRestart;
static NOTIFYICONDATAW tray;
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
static PointSample *pushPoint(double now){
    while(samples && (samples==SLOTS||now-point(0)->at>SPAN)){
        oldest=(oldest+1)%SLOTS;samples--;
    }
    PointSample *s=point(samples++);
    s->at=now;GetLocalTime(&s->time);
    return s;
}
static void recordPoint(void){
    if(!recording||paused)return;
    double now=seconds();
    if(sessionAt&&now-sessionAt<1.8)return;
    PointSample *s=pushPoint(now);
    double dt=now-sessionAt;
    s->cpu=s->power=s->ram=NAN;
    FILETIME i,k,u;
    if(GetSystemTimes(&i,&k,&u)){
        uint64_t total=ticks(k)+ticks(u),idle=ticks(i);
        if(sessionAt && sessionTicks && total>sessionTicks && dt<6)
            s->cpu=(float)fmax(0,100.*(1.-(double)(idle-sessionIdle)/(total-sessionTicks)));
        sessionTicks=total;sessionIdle=idle;
    }else sessionTicks=0;
    DWORD energy;
    if(energyUnit&&readSensor(PACKAGE,&energy)){
        if(sessionAt&&dt<6&&sessionHasEnergy){
            double value=(energy-sessionEnergy)*energyUnit/dt;
            if(value<1000)s->power=(float)value;
        }
        sessionEnergy=energy;sessionHasEnergy=TRUE;
    }else sessionHasEnergy=FALSE;
    s->temp=(float)temperature();
    MEMORYSTATUSEX m={.dwLength=sizeof(m)};
    if(GlobalMemoryStatusEx(&m))s->ram=(float)((m.ullTotalPhys-m.ullAvailPhys)/GIB);
    readGpu();readDrives(now);
    s->gpu=(float)nv.load;s->gtemp=(float)nv.tempC;s->gpower=(float)nv.power;
    s->vram=(float)nv.used;s->read=(float)totalRead;s->write=(float)totalWrite;s->busy=(float)maxBusy;
    sessionAt=now;
}
static void clearHistory(void){
    SecureZeroMemory(session,sizeof(session));
    oldest=samples=0;sessionAt=cursor=0;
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
