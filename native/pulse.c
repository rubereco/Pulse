#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#define COBJMACROS
#define UNICODE
#define _UNICODE

#include <windows.h>
#include <commctrl.h>
#include <shlwapi.h>
#include <uxtheme.h>
#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <wchar.h>
#include "metrics.h"
#include "tasks.h"
#include "execution.h"


enum {OVERVIEW=1,TASKS,CORES,RAM,GUIDE,INTERVAL,PAUSE,NEXT,END_TASK,DISKS,HISTORY,SETTINGS,APPLY,RECORD,TRAY,RETURN_VIEW,LIVE,CLEAR,RESCAN,PRESET1,PRESET2,PRESET5,FREQ1,FREQ2,FREQ5,FREQ10,FREQ30,LOG_CPU,LOG_GPU,LOG_RAM,LOG_VRAM,LOG_DISK,LOG_CORE,H_SUM,H_CPU,H_GPU,H_RAM,H_DISK,H_NEXT,BENCH,RUN_TEST,SHORT_TEST,MID_TEST,LONG_TEST,MODE_TEST,EXEC_PAGE,MODE0,MODE1,MODE2,MODE3,MODE4,MODE5,READ_RESULTS,ADAPT,BATCH,RANGES,SENSORS,LAST};
static HWND window,buttons[LAST];
static int view=OVERVIEW,w,h,interval=1000,page,returnView=OVERVIEW;
static BOOL paused,started;
static unsigned liveSamples;
#include "disks.h"
static double cpu,temp,watts,usedRam;
#include "session.h"
static double lastSensors,lastBucket;
static BOOL invalidInterval,dragging,emptySelection;

static COLORREF bg=RGB(12,16,23),panel=RGB(21,28,38),line=RGB(40,50,65),dim=RGB(161,176,196),
    white=RGB(238,244,255),mint=RGB(86,224,186),blue=RGB(119,180,255),purple=RGB(188,154,255),gold=RGB(245,196,117);
static HFONT fonts[32][2];
static HBRUSH panelBrush;
typedef struct {double at,load[64];} Frame;
static Frame history[1024];
static int head,length;
static Frame *frame(int i){return &history[(head+i)&1023];}
static void resetSamples(void){
    head=length=0;lastSensors=lastBucket=0;pageTime=0;
    memset(counters,0,sizeof(counters));memset(prior,0,sizeof(prior));
    cpu=temp=watts=NAN;
}
static BOOL liveView(void){
    return view!=HISTORY&&view!=SETTINGS&&view!=EXEC_PAGE&&view!=BENCH;
}
static void sampleLive(BOOL capture){
    if(!started||paused||inTray||IsIconic(window))return;
    if(!liveView()){measureSelf(seconds());return;}
    double now=seconds();
    liveSamples++;
    measureSelf(now);
    if(view==TASKS){
        if(capture)capturePoint(now,TASKS,NULL);
        queryFailed=!readRows(now);
        if(queryFailed)current.n=0;
        filterRows();
        RECT status={340,80,w-130,120},foot={140,h-44,w,h};
        InvalidateRect(window,&status,FALSE);InvalidateRect(window,&foot,FALSE);
        return;
    }
    // Coalesce graph points only. Numeric CPU load still updates at the requested rate.
    while(length&&(length==1024||now-frame(0)->at>60)){head=(head+1)&1023;length--;}
    if(!length||now-lastBucket>=.063){length++;lastBucket=now;}
    Frame *f=frame(length-1);f->at=now;
    if(view==DISKS){
        readDrives(now);
        for(int i=0;i<diskCount;i++)f->load[i]=drives[i].busy;
    }else if(view==RAM){
        memoryDetails(now);
        f->load[0]=100*ram.available/ram.total;f->load[1]=100*(ram.standby+ram.modified)/ram.total;
        ram.low=ram.available;
        for(int i=0;i<length;i++)ram.low=fmin(ram.low,frame(i)->load[0]*ram.total/100);
    }else{
        double reading=cpuUsage(prior);if(isfinite(reading))cpu=reading;
        BOOL hardware=!lastSensors||now-lastSensors>=.25;
        if(hardware){temp=temperature();watts=power(64,now,counters);lastSensors=now;}
        if(view==CORES){
            sampleCores(f->load,now,hardware,prior,counters,coreWatts);
            if(length>1)for(int j=0;j<threadCount&&j<64;j++)
                if(!isfinite(f->load[j]))f->load[j]=frame(length-2)->load[j];
        }
        else{
            if(recording&&(mask&RAM_LOG)){memoryDetails(now);usedRam=ram.total-ram.available;}
            else{MEMORYSTATUSEX m={.dwLength=sizeof(m)};if(GlobalMemoryStatusEx(&m))usedRam=ram.total-m.ullAvailPhys/GIB;}
            if(hardware){readGpu();readDrives(now);}
            f->load[0]=cpu;f->load[1]=nv.load;
            f->load[2]=100*usedRam/ram.total;f->load[3]=100*nv.used/nv.total;f->load[4]=maxBusy;
        }
    }
    if(capture)capturePoint(now,view,f->load);
    RECT dirty={0,70,w,h};InvalidateRect(window,&dirty,FALSE);
}
static void sample(void){sampleLive(FALSE);}
static HFONT font(int size,int bold){
    HFONT *p=&fonts[size][bold];
    if(!*p)*p=CreateFontW(-size,0,0,0,bold?600:400,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    return *p;
}
static void fill(HDC dc,int x,int y,int width,int height,COLORREF c){
    RECT r={x,y,x+width,y+height};SetDCBrushColor(dc,c);FillRect(dc,&r,GetStockObject(DC_BRUSH));
}
static void card(HDC dc,int x,int y,int width,int height){
    SelectObject(dc,GetStockObject(NULL_PEN));SelectObject(dc,GetStockObject(DC_BRUSH));
    SetDCBrushColor(dc,panel);RoundRect(dc,x,y,x+width,y+height,22,22);
}
static void label(HDC dc,int x,int y,int width,int size,COLORREF color,BOOL right,const WCHAR *fmt,...){
    WCHAR buf[320];va_list args;va_start(args,fmt);vswprintf(buf,COUNT(buf),fmt,args);va_end(args);
    RECT r={x,y,x+width,y+size+10};
    SetTextColor(dc,color);SelectObject(dc,font(size,size>=16));
    DrawTextW(dc,buf,-1,&r,DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS|(right?DT_RIGHT:0));
}
// Separate temporary strings for multiple formatted readings in one label.
static const WCHAR *number(double val,int precision,const WCHAR *suffix){
    static WCHAR slots[16][56];static int slot;
    if(!isfinite(val))return L"—";
    WCHAR *p=slots[slot];slot=(slot+1)%16;
    swprintf(p,56,L"%.*f%ls",precision,val,suffix);return p;
}
static const WCHAR *sizeText(double v){return v>0&&v<1?number(v*1024,0,L" MiB"):number(v,2,L" GiB");}
static void plot(HDC dc,int x,int y,int width,int height,int index,COLORREF color){
    if(height<1||width<1)return;
    for(int i=0;i<=4;i++)fill(dc,x,y+i*height/4,width,1,line);
    for(int i=0;i<=6;i++)fill(dc,x+i*width/6,y,1,height,line);
    if(!length)return;
    POINT pts[1026];int count=0;
    for(int i=0;i<length;i++){
        Frame *f=frame(i);double v=f->load[index];
        if(!isfinite(v)){count=0;continue;}
        pts[count++]=(POINT){x+width-(int)((frame(length-1)->at-f->at)*width/60),y+height-(int)(height*fmin(100,fmax(0,v))/100)};
    }
    if(!count)return;
    POINT p=pts[count-1];
    if(count>1){
        pts[count]=(POINT){p.x,y+height};pts[count+1]=(POINT){pts[0].x,y+height};
        SelectObject(dc,GetStockObject(NULL_PEN));SelectObject(dc,GetStockObject(DC_BRUSH));
        SetDCBrushColor(dc,RGB((GetRValue(color)+105)/6,(GetGValue(color)+140)/6,(GetBValue(color)+190)/6));
        Polygon(dc,pts,count+2);
        SelectObject(dc,GetStockObject(DC_PEN));SetDCPenColor(dc,color);Polyline(dc,pts,count);
        for(int i=0;i<count;i++)pts[i].y--;
        Polyline(dc,pts,count);
    }
    SetDCBrushColor(dc,color);SelectObject(dc,GetStockObject(NULL_PEN));SelectObject(dc,GetStockObject(DC_BRUSH));
    Ellipse(dc,p.x-3,p.y-3,p.x+4,p.y+4);
}
static BOOL offerSensors(void);
static void overview(HDC dc){
    label(dc,24,85,300,23,white,0,L"System overview");
    label(dc,330,95,w-354,14,dim,1,L"Last 60 seconds   /   %ls refresh",intervalTitle(interval));
    int cw=(w-64)/2,small=max(120,(h-200)/4),ch=h-199-small;
    for(int i=0;i<2;i++){
        int x=24+i*(cw+16),y=136,third=(cw-40)/3;COLORREF c=i?blue:mint;
        card(dc,x,y,cw,ch);
        label(dc,x+20,y+14,65,21,c,0,i?L"GPU":L"CPU");
        label(dc,x+76,y+20,cw-(i?95:176),14,dim,1,L"%ls",i?nv.name:model);
        const WCHAR *names[]={L"Load",L"Temperature",L"Power"};
        double values[]={i?nv.load:cpu,i?nv.tempC:temp,i?nv.power:watts};
        for(int j=0;j<3;j++){
            int left=x+20+j*third;
            label(dc,left,y+58,third,14,dim,0,L"%ls",names[j]);
            label(dc,left,y+76,third,cw<450?24:28,j?white:c,0,L"%ls",number(values[j],j==2,j==0?L"%":j==1?L" °C":L" W"));
        }
        plot(dc,x+21,y+132,cw-42,ch-205,i,c);
        label(dc,x+20,y+ch-68,100,12,dim,0,L"60 sec ago");
        label(dc,x+20,y+ch-68,cw-40,12,dim,1,L"Load   •   0–100%%");
        if(i)label(dc,x+20,y+ch-37,cw-40,14,dim,0,L"Clock  %ls       Fan  %ls",number(nv.mhz,0,L" MHz"),number(nv.rpmPct,0,L"%"));
        else if(offerSensors())label(dc,x+20,y+ch-37,cw-230,14,dim,0,L"%d cores   ·   %d threads",coreCount,threadCount);
        else label(dc,x+20,y+ch-37,cw-40,14,dim,0,L"%d cores   ·   %d threads   ·   %ls",coreCount,threadCount,sensorStatus);
    }
    int step=(w-32)/3,y=152+ch;
    for(int i=0;i<3;i++){
        int x=24+i*step,width=step-16;
        COLORREF c=i==0?purple:i==1?gold:blue;
        card(dc,x,y,width,small);
        double used=i?nv.used:usedRam,total=i?nv.total:ram.total;
        label(dc,x+16,y+11,85,18,c,0,i==0?L"RAM":i==1?L"VRAM":L"Disks");
        label(dc,x+16,y+40,108,25,white,0,L"%ls",number(i==2?maxBusy:100*used/total,0,L"%"));
        if(i==2)label(dc,x+16,y+small-32,width-27,13,dim,0,L"R  %ls    W  %ls",number(totalRead,1,L" MiB/s"),number(totalWrite,1,L" MiB/s"));
        else label(dc,x+16,y+small-32,width-27,14,dim,0,L"%ls / %ls",number(used,1,L""),number(total,1,L" GiB"));
        plot(dc,x+116,y+44,width-134,small-85,i+2,c);
    }
}
static void coreView(HDC dc){
    label(dc,134,85,150,22,white,0,L"CPU details");
    if(!offerSensors())label(dc,284,90,w-510,16,dim,0,L"Package    %ls     /     %ls",number(temp,1,L" °C"),number(watts,1,L" W"));
    label(dc,w-230,88,116,17,mint,1,L"%ls total",number(cpu,0,L"%"));
    if(!coreCount){label(dc,24,150,500,16,dim,0,L"Processor topology unavailable");return;}
    int cw=(w-84)/4,ch=(h-232)/2;
    for(int i=0;i<8&&page*8+i<coreCount;i++){
        int id=page*8+i,x=24+i%4*(cw+12),y=132+i/4*(ch+12),n=cores[id].count;
        card(dc,x,y,cw,ch);
        label(dc,x+14,y+10,95,17,white,0,L"Core %d",id);
        double avg=0;int slot=(ch-70)/n;
        for(int j=0;j<n;j++){
            int k=logical[cores[id].first+j],top=y+60+j*slot;
            COLORREF c=j?blue:mint;
            double v=length?frame(length-1)->load[k]:NAN;avg+=v/n;
            label(dc,x+14,top,100,13,dim,0,L"Thread %d",k);
            label(dc,x+110,top,cw-124,13,c,1,L"%ls",number(v,1,L"%"));
            if(slot>38)plot(dc,x+15,top+24,cw-30,slot-30,k,c);
        }
        label(dc,x+100,y+10,cw-114,17,mint,1,L"%ls",number(avg,1,L"%"));
        label(dc,x+14,y+33,cw-28,14,gold,0,L"%ls",number(length?coreWatts[id]:NAN,2,L" W"));
    }
    label(dc,24,h-80,w-240,14,dim,0,length<2?L"Waiting for the next sample…":L"60 seconds   ·   Each thread shows 0–100%% busy time");
    label(dc,w-225,h-80,201,14,dim,1,L"%d cores   /   %d threads",coreCount,threadCount);
}
static void ramView(HDC dc){
    label(dc,134,86,180,22,white,0,L"RAM details");
    label(dc,230,94,w-254,14,dim,1,L"%ls usable   /   Last 60 seconds",sizeText(ram.total));
    int width=w-48,bar=width-36;
    card(dc,24,132,width,144);
    label(dc,42,144,220,16,white,0,L"Physical memory");
    label(dc,280,146,w-322,14,dim,1,L"Standby memory is ready for reuse");
    double parts[]={ram.active,ram.modified,ram.standby,ram.free};
    COLORREF colors[]={purple,gold,blue,mint};
    const WCHAR *labels[]={L"In use",L"Modified",L"Standby",L"Free + zeroed"};
    int offset=0;double sum=0;
    fill(dc,42,177,bar,17,line);
    for(int i=0;i<4;i++){
        int left=42+i*bar/4;
        if(ram.total>0&&isfinite(parts[i])){
            sum+=parts[i];int edge=(int)(bar*sum/ram.total+.5);
            if(edge>offset)fill(dc,42+offset,177,edge-offset,17,colors[i]);
            offset=edge;
        }
        fill(dc,left,214,8,8,colors[i]);
        label(dc,left+15,207,bar/4-16,14,dim,0,L"%ls",labels[i]);
        label(dc,left,228,bar/4-4,20,white,0,L"%ls",sizeText(parts[i]));
    }
    int half=(w-62)/2,trend=h-486;
    for(int i=0;i<2;i++){
        int x=24+i*(half+14),y=290;COLORREF c=i?blue:mint;
        card(dc,x,y,half,trend);
        label(dc,x+17,y+10,130,17,c,0,i?L"Cached":L"Available");
        label(dc,x+140,y+6,half-157,21,white,1,L"%ls",sizeText(i?ram.standby+ram.modified:ram.available));
        plot(dc,x+18,y+47,half-36,trend-85,i,c);
        label(dc,x+17,y+trend-30,half-30,13,dim,0,i?L"Standby + modified   ·   Includes reusable data":L"Standby + free   ·   Low  %ls",sizeText(ram.low));
    }
    int y=h-182,mid=w/2;
    card(dc,24,y,width,84);fill(dc,mid,y+15,1,54,line);
    label(dc,42,y+10,300,14,dim,0,L"Committed / limit");
    label(dc,42,y+34,half-110,20,white,0,L"%ls / %ls",number(ram.commit,1,L""),number(ram.limit,1,L" GiB"));
    label(dc,mid-105,y+34,85,20,purple,1,L"%ls",number(100*ram.commit/ram.limit,0,L"%"));
    label(dc,mid+20,y+10,half-30,14,dim,0,L"Pages read from storage");
    label(dc,mid+20,y+34,half-30,20,white,0,L"%ls",number(ram.rate,0,L" pages/s"));
    label(dc,24,h-84,width,14,dim,0,L"Watch for low available RAM and sustained page reads together. Games can also read pages when loading assets.");
}

#include "benchmark.h"
#include "sensor_setup.h"
#include "views.h"
static void draw(HDC dc,RECT r){
    SetBkMode(dc,TRANSPARENT);
    fill(dc,r.left,r.top,r.right-r.left,r.bottom-r.top,bg);
    if(r.top<68){
        POINT logo[]={{24,35},{32,35},{37,23},{44,45},{49,35},{57,35}};
        HPEN pen=CreatePen(PS_SOLID,3,mint);HGDIOBJ old=SelectObject(dc,pen);
        Polyline(dc,logo,COUNT(logo));SelectObject(dc,old);DeleteObject(pen);
        label(dc,66,15,80,24,white,0,L"Pulse");fill(dc,0,67,w,1,line);
    }
    if(view==EXEC_PAGE){
        label(dc,134,85,360,22,white,0,L"Execution mode");
        label(dc,30,138,w-60,16,mint,0,L"Active    %ls       •       Main monitoring thread",modeNames[execution]);
        label(dc,30,169,w-60,14,dim,0,lowCount?L"Lowest Windows scheduling class on logical processors %ls. Core rankings do not indicate current load.":L"Windows reports no distinct scheduling classes. Placement modes unavailable.",lowList);
        const WCHAR *details[]={
            L"Let Windows choose placement and priority. Recommended default.",
            L"Yield to higher-priority work while keeping all CPUs available.",
            L"Below normal priority plus the Windows EcoQoS efficiency request.",
            L"Prefer the lowest-ranked CPUs through Windows CPU Sets.",
            L"Restrict the monitoring thread to the lowest rank. Can delay samples on busy cores.",
            L"Below normal priority with a preference for lower-ranked CPUs."};
        for(int i=0;i<MODE_COUNT;i++){
            int y=201+i*51;
            card(dc,24,y,w-48,47);
            label(dc,198,y+11,w-240,14,i==execution?mint:dim,0,L"%ls",details[i]);
        }
        label(dc,30,524,w-60,14,modeFailed||saveFailed?gold:dim,0,modeFailed?L"Windows could not apply the requested mode. Check the active mode above.":saveFailed?L"Could not save your selection.":L"Choose a mode to apply it immediately. Benchmark runs use separate settings.");
    }
    else if(view==BENCH)benchmarkView(dc);
    else if(view==SETTINGS)settingsView(dc);
    else if(view==HISTORY)timelineView(dc);
    else if(view==TASKS){
        label(dc,24,89,90,15,dim,0,L"Filter tasks");
        label(dc,352,89,210,14,dim,0,queryFailed?L"Query failed":L"%d of %d processes",shownCount,current.n);
        label(dc,24,h-80,w-48,14,dim,0,L"RAM %% uses total physical memory. Shared pages can count toward several processes.");
    }else if(!length)label(dc,24,86,w-48,18,dim,0,L"Resume to collect samples.");
    else if(view==OVERVIEW)overview(dc);
    else if(view==RAM)ramView(dc);
    else if(view==DISKS)diskView(dc);
    else coreView(dc);
    fill(dc,0,h-46,w,1,line);
    label(dc,24,h-33,110,14,paused?gold:mint,0,paused?L"●   Paused":recording?L"●   Recording":L"●   Live");
    label(dc,140,h-33,w-164,14,dim,1,L"%ls    |    %ls    |    Total CPU  %ls    Main thread  %ls    RAM  %.1f MiB",
        modeNames[execution],currentPlacement(),cpuText(ownCpu),cpuText(ownThread),ownRam);
}
static HDC offscreen;
static HBITMAP buffer;
static void dropBuffer(void){
    if(offscreen)DeleteDC(offscreen);
    if(buffer)DeleteObject(buffer);
    offscreen=NULL;buffer=NULL;
}
static void paint(HWND hwnd){
    PAINTSTRUCT ps;HDC dc=BeginPaint(hwnd,&ps);
    if(!IsIconic(hwnd)&&w&&h){
        if(!offscreen){
            offscreen=CreateCompatibleDC(dc);buffer=CreateCompatibleBitmap(dc,w,h);
            if(!buffer||!offscreen)dropBuffer();else SelectObject(offscreen,buffer);
        }
        RECT r=ps.rcPaint;
        if(offscreen){
            draw(offscreen,r);
            BitBlt(dc,r.left,r.top,r.right-r.left,r.bottom-r.top,offscreen,r.left,r.top,SRCCOPY);
        }else draw(dc,r);
    }
    EndPaint(hwnd,&ps);
}
static void place(int id,int x,int y,int width,int height,BOOL visible){
    MoveWindow(buttons[id],x,y,width,height,TRUE);
    ShowWindow(buttons[id],visible?SW_SHOWNA:SW_HIDE);
}
static void layout(void){
    if(!grid)return;
    BOOL home=view==OVERVIEW,settings=view==SETTINGS,timeline=view==HISTORY;
    int small=max(120,(h-200)/4),bottom=h-47-small,step=(w-32)/3;
    place(OVERVIEW,152,17,118,34,TRUE);place(TASKS,274,17,73,34,TRUE);
    place(HISTORY,351,17,82,34,TRUE);
    place(GUIDE,w-413,17,104,34,TRUE);place(SETTINGS,w-305,17,89,34,TRUE);
    place(INTERVAL,w-212,17,100,34,TRUE);place(PAUSE,w-108,17,86,34,TRUE);
    place(CORES,24+(w-64)/2-93,147,80,30,home);
    place(RAM,24+step-109,bottom+7,80,30,home);
    place(DISKS,24+3*step-109,bottom+7,80,30,home);
    place(NEXT,w-108,85,84,34,(view==CORES&&coreCount>8)||(view==DISKS&&diskCount>3));
    place(RESCAN,w-211,85,95,34,view==DISKS);
    place(END_TASK,w-124,82,100,34,view==TASKS);
    place(RETURN_VIEW,24,83,98,34,settings||view==EXEC_PAGE||view==BENCH||view==CORES||view==RAM||view==DISKS);
    place(BENCH,view==EXEC_PAGE?w-178:357,81,132,34,settings||view==EXEC_PAGE);
    place(EXEC_PAGE,497,81,115,34,settings);
    for(int i=0;i<MODE_COUNT;i++)place(MODE0+i,35,207+i*51,146,35,view==EXEC_PAGE);
    place(READ_RESULTS,w-145,81,120,34,view==BENCH);
    place(MODE_TEST,w-342,139,130,35,view==BENCH);
    place(RUN_TEST,w-205,139,160,35,view==BENCH);
    for(int i=0;i<3;i++)place(SHORT_TEST+i,186+i*82,139,76,35,view==BENCH);
    place(APPLY,260,169,85,33,settings);
    place(SENSORS,home?24+(w-64)/2-218:settings?w-248:284,home?bottom-61:settings?169:83,
        202,33,offerSensors()&&(home||settings||view==CORES));
    for(int i=0;i<3;i++)place(PRESET1+i,367+i*73,169,66,33,settings);
    place(RECORD,settings?w-183:w-160,settings?265:83,136,35,settings||timeline);
    place(ADAPT,w-183,314,136,33,settings);
    place(BATCH,502,314,114,33,settings);
    place(RANGES,577,126,115,33,timeline);
    place(TRAY,w-183,493,136,35,settings);
    place(LIVE,w-308,83,73,35,timeline);place(CLEAR,w-231,83,67,35,timeline);
    int segment=(w-82)/6;
    for(int i=0;i<6;i++)place(LOG_CPU+i,44+i*segment,380,segment-7,35,settings);
    for(int i=0;i<5;i++){
        place(FREQ1+i,153+i*68,314,62,33,settings);
        place(H_SUM+i,25+i*110,126,103,33,timeline);
    }
    place(H_NEXT,w-150,126,125,33,timeline&&samples&&((detailMode==1&&coreCount>8)||(detailMode==4&&point(selectedPoint())->count>3)));
    MoveWindow(intervalEdit,44,170,114,32,TRUE);
    ShowWindow(intervalEdit,settings?SW_SHOWNA:SW_HIDE);
    MoveWindow(searchBox,115,86,220,28,TRUE);
    MoveWindow(grid,24,128,w-48,max(60,h-218),TRUE);
    ListView_SetColumnWidth(grid,0,max(170,w-680));
}
static UINT_PTR firstTick;
static void armAfter(int delay){
    KillTimer(window,1);KillTimer(window,2);firstTick=0;
    if(!started||paused)return;
    UINT_PTR id=!IsIconic(window)&&!inTray&&liveView()?1:2;
    if(id==2&&!recording)return;
    int ms=captureInterval();
    if(delay>0&&delay<ms){firstTick=id;ms=delay;}
    SetTimer(window,id,ms,NULL);
}
static void arm(void){armAfter(0);}
static void restoreMonitoring(void){
    resetSamples();impactTime=0;ownCpu=ownThread=NAN;
    if(!recording||!sessionAt){sample();arm();return;}

    // Resume from the last real sample, without generating catch-up points.
    double now=seconds(),deadline=sessionAt+interval/1000.;
    BOOL due=now>=deadline;
    if(liveView()){
        // Repaint immediately even for long refresh times. Keep the tray
        // baselines for the next recorded delta, independent of this repaint.
        if(!due)sample();
        if(!historyInterrupted(now,interval)){
            memcpy(prior,recordedTimes,sizeof(prior));
            memcpy(counters,recordedEnergy,sizeof(counters));
            previousPages=recordedPages;pageTime=recordedPageTime;
            if(interval>=250)lastSensors=0;
        }
        if(due)sampleLive(TRUE);
    }else{
        measureSelf(now);
        if(due)recordPoint();
    }
    if(pending)publishBatch(seconds());
    int remaining=(int)ceil((deadline-seconds())*1000.);
    armAfter(due?0:max(1,remaining));
}
static void armHistory(void){
    if(pending)publishBatch(seconds());
    resetHistoryCounters();
    if(recording&&!paused){recordPoint();publishBatch(seconds());}
    arm();
}
static void showInterval(void){
    WCHAR buf[24];swprintf(buf,COUNT(buf),L"%.5g",interval/1000.);
    SetWindowTextW(intervalEdit,buf);SetWindowTextW(buttons[INTERVAL],intervalTitle(interval));
    invalidInterval=FALSE;
}
static void changeView(int next){
    if(next==SETTINGS && view!=SETTINGS&&view!=EXEC_PAGE&&view!=BENCH)returnView=view;
    if(view==HISTORY&&next!=HISTORY)releaseCharts();
    if(view==TASKS&&next!=TASKS)freeRows();
    if(next!=OVERVIEW&&!gpuRecording())releaseGpu();
    if(pending)publishBatch(seconds());
    lastHardware=0;view=next;page=0;resetSamples();
    if(!recording||!(mask&DISK_LOG)){diskStamp=0;for(int i=0;i<diskCount;i++)drives[i].ready=FALSE;}
    if(view==SETTINGS)showInterval();
    if(view==DISKS)scanDrives();
    BOOL tasks=view==TASKS;
    ShowWindow(grid,tasks?SW_SHOWNA:SW_HIDE);ShowWindow(searchBox,tasks?SW_SHOWNA:SW_HIDE);
    layout();
    for(int i=1;i<LAST;i++)InvalidateRect(buttons[i],NULL,FALSE);
    sample();arm();InvalidateRect(window,NULL,FALSE);
}
static void updateOptions(void){
    WCHAR batch[32];swprintf(batch,32,L"Batch   %d s",batchSeconds);
    SetWindowTextW(buttons[BATCH],batch);
    SetWindowTextW(buttons[ADAPT],adaptive?L"Adaptive   On":L"Adaptive   Off");
    SetWindowTextW(buttons[RANGES],rangeView==1?L"Minimum":rangeView==2?L"Maximum":L"Average");
    SetWindowTextW(buttons[RECORD],recording?L"Stop recording":L"Start recording");
    SetWindowTextW(buttons[TRAY],hideToTray?L"On":L"Off");
    for(int i=0;i<6;i++){
        static const WCHAR *groups[]={L"CPU",L"GPU",L"RAM",L"VRAM",L"Disks",L"Cores"};
        WCHAR caption[40];swprintf(caption,40,L"%ls  %ls",(mask&(1<<i))?L"✓":L"–",groups[i]);
        SetWindowTextW(buttons[LOG_CPU+i],caption);
    }
    for(int i=1;i<LAST;i++)InvalidateRect(buttons[i],NULL,FALSE);
}
static void changeRecording(void){
    savePreferences();updateOptions();armHistory();
    if(!gpuRecording()&&view!=OVERVIEW)releaseGpu();
    InvalidateRect(window,NULL,FALSE);
}
static void command(int id){
    if(id>=MODE0&&id<=MODE5){
        if(applyMode(id-MODE0))savePreferences();
        updateOptions();InvalidateRect(window,NULL,FALSE);return;
    }
    if(id>=LOG_CPU&&id<=LOG_CORE){
        int next=mask^(1<<(id-LOG_CPU));emptySelection=next==0;
        if(next){mask=next;changeRecording();}
        InvalidateRect(window,NULL,FALSE);return;
    }
    if(id>=FREQ1&&id<=FREQ30){
        if(period!=periods[id-FREQ1]){period=periods[id-FREQ1];changeRecording();}
        return;
    }
    if(id>=H_SUM&&id<=H_DISK){
        detailMode=id-H_SUM;detailPage=0;layout();updateOptions();
        InvalidateRect(window,NULL,FALSE);return;
    }
    if(id==H_NEXT){
        detailPage++;InvalidateRect(window,NULL,FALSE);return;
    }
    switch(id){
    case SENSORS:enableSensors();break;
    case EXEC_PAGE:changeView(EXEC_PAGE);break;
    case BENCH:
        if(view==EXEC_PAGE&&!bench.modes&&!bench.running)command(MODE_TEST);
        if(view!=BENCH)changeView(BENCH);
        break;
    case READ_RESULTS:if(view==BENCH)showResults();break;
    case MODE_TEST:
        if(!bench.running){
            bench.modes=!bench.modes;bench.cadence=0;bench.status=NULL;bench.row=bench.pass=0;
            memset(bench.results,0,sizeof(bench.results));
            SetWindowTextW(buttons[MODE_TEST],bench.modes?L"Test history":L"Test modes");
        }
        break;
    case RUN_TEST:if(view==BENCH)runBench();break;
    case SHORT_TEST:case MID_TEST:case LONG_TEST:
        if(!bench.running)bench.duration=durations[id-SHORT_TEST];
        break;
    case OVERVIEW:case TASKS:case CORES:case RAM:case DISKS:case HISTORY:case SETTINGS:
        if(view!=id)changeView(id);else if(id==CORES||id==RAM)changeView(OVERVIEW);
        break;
    case GUIDE:
        MessageBoxW(window,L"CPU load is busy time across logical processors. CPU details groups threads by core. Ryzen reports shared package temperature and energy per core. Watts are averages between readings. Dashes indicate missing or warming sensors.\n\n"
        L"Pulse uses one GPU, preferring NVIDIA, then AMD Radeon. Driver support determines available metrics. Fan is a percentage of maximum speed. Component power excludes other parts of the PC.\n\n"
        L"RAM details shows physical memory and commit. Windows can reuse standby pages. Modified pages need a write before reuse. Commit tracks memory promised against the system limit. Page reads include mapped files and game assets.\n\n"
        L"Tasks shows working sets as MiB and as a percentage of usable RAM. Shared pages can count more than once. I/O includes files, devices and networks.\n\n"
        L"Core and Thread show where Pulse ran at the last footer redraw. Windows can move it between updates. Total CPU measures Pulse across all logical processors. Main thread shows monitoring thread time against one processor. No tick means no CPU time was credited. Ctrl+B opens the execution benchmark. Pause suspends live monitoring and history.",L"Pulse  •  Sensor guide",MB_OK);break;
    case INTERVAL:
        changeView(SETTINGS);
        SetFocus(intervalEdit);SendMessageW(intervalEdit,EM_SETSEL,0,-1);break;
    case RETURN_VIEW:changeView((view==BENCH||view==EXEC_PAGE)?SETTINGS:view==SETTINGS?returnView:OVERVIEW);break;
    case APPLY:{
        WCHAR buf[32];GetWindowTextW(intervalEdit,buf,COUNT(buf));
        if(!parseInterval(buf,&interval)){invalidInterval=TRUE;SetFocus(intervalEdit);break;}
        savePreferences();showInterval();changeView(returnView);break;
    }
    case PRESET1:case PRESET2:case PRESET5:
        interval=id==PRESET1?1000:id==PRESET2?2000:5000;
        savePreferences();showInterval();changeView(returnView);break;
    case ADAPT:
        adaptive=!adaptive;publishBatch(seconds());savePreferences();updateOptions();break;
    case BATCH:
        for(int i=0;i<COUNT(periods);i++)if(periods[i]==batchSeconds){
            batchSeconds=periods[(i+1)%COUNT(periods)];break;
        }
        publishBatch(seconds());savePreferences();updateOptions();break;
    case RANGES:rangeView=(rangeView+1)%3;updateOptions();break;
    case RECORD:
        recording=!recording;emptySelection=FALSE;changeRecording();break;
    case TRAY:
        hideToTray=!hideToTray;savePreferences();updateOptions();break;
    case CLEAR:clearHistory();releaseCharts();updateOptions();if(recording)recordPoint();layout();break;
    case LIVE:cursor=0;break;
    case RESCAN:changeView(DISKS);break;
    case PAUSE:
        paused=!paused;SetWindowTextW(buttons[id],paused?L"Resume":L"Pause");
        if(!paused){resetSamples();impactTime=0;ownCpu=ownThread=NAN;snapshotTime=0;current.n=0;sample();}
        arm();armHistory();break;
    case NEXT:page=(page+1)%max(1,view==DISKS?(diskCount+2)/3:(coreCount+7)/8);break;
    case END_TASK:endTask(window);break;
    }
    InvalidateRect(window,NULL,FALSE);
}
static LRESULT CALLBACK listProc(HWND child,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data){
    (void)id;(void)data;
    if(msg==WM_NOTIFY){
        NMHDR *note=(void*)lp;
        if(note->code==NM_CUSTOMDRAW && note->hwndFrom==ListView_GetHeader(child)){
            NMCUSTOMDRAW *cd=(void*)lp;
            if(cd->dwDrawStage==CDDS_PREPAINT)return CDRF_NOTIFYITEMDRAW;
            if(cd->dwDrawStage==CDDS_ITEMPREPAINT && cd->dwItemSpec<COUNT(headers)){
                int col=(int)cd->dwItemSpec;
                RECT r=cd->rc;
                HDC dc=cd->hdc;
                int saved=SaveDC(dc);
                fill(dc,r.left,r.top,r.right-r.left,r.bottom-r.top,line);
                SetBkMode(dc,TRANSPARENT);
                label(dc,r.left+6,r.top+3,r.right-r.left-12,14,white,col!=0,L"%ls%ls",headers[col],
                    col==sortCol?(sortDir>0?L"  ▲":L"  ▼"):L"");
                RestoreDC(dc,saved);
                return CDRF_SKIPDEFAULT;
            }
        }
    }
    return DefSubclassProc(child,msg,wp,lp);
}
static void createControls(HWND owner){
    const WCHAR *names[]={L"",L"Performance",L"Tasks",L"Details  ›",L"Details  ›",L"Sensor guide",L"2 s",L"Pause",L"Next  ›",L"End task",
        L"Details  ›",L"History",L"Settings",L"Apply",L"Start recording",L"Off",L"‹  Back",L"Latest",L"Clear",L"Rescan",L"1 s",L"2 s",L"5 s",
        L"1 s",L"2 s",L"5 s",L"10 s",L"30 s",L"CPU",L"GPU",L"RAM",L"VRAM",L"Disks",L"Cores",
        L"Summary",L"Cores",L"GPU",L"Memory",L"Disks",L"Next  ›",L"Benchmark",L"Run comparison",L"1 min",L"3 min",L"5 min",
        L"Test modes",L"Execution",L"Standard",L"Below normal",L"Eco",L"Prefer low",L"Pinned",L"Gaming",L"Text results",L"Adaptive",L"Batch",L"Average",L"Enable advanced sensors"};
    _Static_assert(COUNT(names)==LAST,"Missing button caption");
    for(int i=1;i<LAST;i++)
        buttons[i]=CreateWindowW(L"BUTTON",names[i],WS_CHILD|WS_TABSTOP|BS_OWNERDRAW|(i<NEXT?WS_VISIBLE:0),0,0,0,0,owner,(HMENU)(INT_PTR)i,NULL,NULL);
    if(!lowCount)for(int i=PREFER;i<MODE_COUNT;i++)EnableWindow(buttons[MODE0+i],FALSE);
    endButton=buttons[END_TASK];EnableWindow(endButton,FALSE);
    panelBrush=CreateSolidBrush(panel);
    trayRestart=RegisterWindowMessageW(L"TaskbarCreated");
    intervalEdit=CreateWindowW(L"EDIT",L"2",WS_CHILD|WS_TABSTOP|WS_BORDER|ES_AUTOHSCROLL,0,0,0,0,owner,(HMENU)100,NULL,NULL);
    SendMessageW(intervalEdit,WM_SETFONT,(WPARAM)font(19,0),0);
    SendMessageW(intervalEdit,EM_SETLIMITTEXT,12,0);
    searchBox=CreateWindowExW(0,L"EDIT",NULL,WS_CHILD|WS_TABSTOP|WS_BORDER|ES_AUTOHSCROLL,0,0,0,0,owner,(HMENU)101,NULL,NULL);
    SendMessageW(searchBox,WM_SETFONT,(WPARAM)font(17,0),0);
    SendMessageW(searchBox,EM_SETLIMITTEXT,259,0);
    grid=CreateWindowW(WC_LISTVIEWW,NULL,WS_CHILD|WS_TABSTOP|LVS_REPORT|LVS_OWNERDATA|LVS_SINGLESEL|LVS_SHOWSELALWAYS,0,0,0,0,owner,(HMENU)102,NULL,NULL);
    ListView_SetExtendedListViewStyle(grid,LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER);
    SetWindowTheme(grid,L"DarkMode_Explorer",NULL);
    ListView_SetBkColor(grid,panel);ListView_SetTextBkColor(grid,panel);ListView_SetTextColor(grid,white);
    SendMessageW(grid,WM_SETFONT,(WPARAM)font(16,0),0);
    int widths[]={280,85,90,118,92,122,98};
    for(int i=0;i<7;i++){
        LVCOLUMNW col={.mask=LVCF_FMT|LVCF_TEXT|LVCF_WIDTH,.fmt=i?LVCFMT_RIGHT:LVCFMT_LEFT,.cx=widths[i],.pszText=(LPWSTR)headers[i]};
        ListView_InsertColumn(grid,i,&col);
    }
    SetWindowSubclass(grid,listProc,1,0);
}
static LRESULT CALLBACK proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp){
    static BOOL minimized;
    if(trayRestart&&msg==trayRestart&&inTray){if(!addTray())restoreTray();return 0;}
    switch(msg){
    case TRAY_EVENT:trayEvent(lp);return 0;
    // Benchmark mode exposes counts only, never the recorded values.
    case WM_APP+10:return temporary?historyReads:0;
    case WM_APP+11:return temporary?liveSamples:0;
    case WM_APP+12:return temporary?inTray:0;
    case WM_APP+14:return temporary&&bench.measuring?bench.pid:0;
    case WM_APP+15:{
        if(!temporary||wp>=(WPARAM)testCount())return 0;
        Result r=bench.results[wp];
        if(!r.valid)return -1;
        switch(lp){
        case 0:return (LRESULT)round(r.ms*10000.);
        case 1:return (LRESULT)r.cycles;
        case 2:return (LRESULT)round(r.elapsed*1000.);
        case 3:return r.points;
        case 4:return (LRESULT)round(r.threadMs*10000.);
        case 5:return r.hits;
        case 6:return (LRESULT)round(r.workMs*1000.);
        case 7:return r.runs;
        case 8:return (LRESULT)round(100*r.ram/r.runs);
        }
        return 0;
    }
    case WM_APP+16:return modeFailed?-1:execution;
    case WM_APP+19:return temporary&&bench.running;
    case WM_APP+13:case WM_APP+17:case WM_APP+18:{
        if(!temporary)return 0;
        int n=0;
        for(int i=0;i<samples+pending;i++){
            UINT_PTR t=(UINT_PTR)(point(i)->at*1000);
            if(t>wp&&t<=(UINT_PTR)lp)n+=msg==WM_APP+13?1:msg==WM_APP+17?point(i)->onLow:(int)round(point(i)->sampleMs*1000);
        }
        return n;
    }
    case WM_DEVICECHANGE:scanned=FALSE;page=0;if(view==DISKS&&!inTray&&!IsIconic(hwnd))PostMessageW(hwnd,WM_COMMAND,RESCAN,0);return 0;
    case WM_MOUSEWHEEL:
        if(view==HISTORY&&samples){
            int steps=-GET_WHEEL_DELTA_WPARAM(wp)/120;
            if(LOWORD(wp)&MK_SHIFT)scrollSamples(steps);
            else if(steps){
                double at=point(selectedPoint())->at+steps*30.;
                cursor=at>=point(samples-1)->at?0:fmax(point(0)->at,at);
                InvalidateRect(hwnd,NULL,FALSE);
            }
            return 0;
        }
        break;
    case WM_LBUTTONDOWN:
        if(view==HISTORY&&samples&&startScrub((short)LOWORD(lp),(short)HIWORD(lp)))return 0;
        break;
    case WM_MOUSEMOVE:if(dragging){selectX((short)LOWORD(lp));return 0;}break;
    case WM_CAPTURECHANGED:dragging=FALSE;break;
    case WM_LBUTTONUP:if(dragging){dragging=FALSE;ReleaseCapture();return 0;}break;
    case WM_CREATE:window=hwnd;createControls(hwnd);return 0;
    case WM_GETMINMAXINFO:{
        MINMAXINFO *mi=(void*)lp;mi->ptMinTrackSize=(POINT){880,650};return 0;
    }
    case WM_SIZE:
        dropBuffer();
        if(wp==SIZE_MINIMIZED){
            releaseCharts();minimized=TRUE;lastHardware=0;if(pending)publishBatch(seconds());KillTimer(hwnd,1);if(!gpuRecording())releaseGpu();if(view==TASKS && !paused)freeRows();
            if(hideToTray&&!inTray&&addTray()){inTray=TRUE;ShowWindow(hwnd,SW_HIDE);}
            arm();
        }else{
            w=LOWORD(lp);h=HIWORD(lp);layout();
            if(minimized&&started&&!paused)restoreMonitoring();
            minimized=FALSE;InvalidateRect(hwnd,NULL,FALSE);
        }
        return 0;
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:paint(hwnd);return 0;
    case WM_TIMER:
        if(wp==4){checkSensorLaunch();return 0;}
        if(wp==3){benchTick();if(view==BENCH&&!inTray)InvalidateRect(hwnd,NULL,FALSE);return 0;}
        // Only the first tick after an early restore has a shortened delay.
        if(firstTick&&wp==firstTick)arm();
        if(wp==1)sampleLive(TRUE);
        if(wp==2&&recording&&!paused){
            double previousBatch=batchAt;recordPoint();
            if(previousBatch!=batchAt&&!inTray&&!IsIconic(hwnd)&&view==HISTORY){measureSelf(seconds());InvalidateRect(hwnd,NULL,FALSE);}
        }
        return 0;
    case WM_CTLCOLOREDIT:SetTextColor((HDC)wp,white);SetBkColor((HDC)wp,panel);return (LRESULT)panelBrush;
    case WM_COMMAND:
        if((HWND)lp==intervalEdit)return 0;
        if((HWND)lp==searchBox&&HIWORD(wp)==EN_CHANGE){filterRows();InvalidateRect(hwnd,NULL,FALSE);}
        else if(HIWORD(wp)==BN_CLICKED)command(LOWORD(wp));
        return 0;
    case WM_NOTIFY:{
        NMHDR *note=(void*)lp;
        if(note->hwndFrom!=grid)break;
        if(note->code==LVN_GETDISPINFOW)cell((void*)lp);
        if(note->code==LVN_ITEMCHANGED)EnableWindow(endButton,selection()!=NULL);
        if(note->code==LVN_COLUMNCLICK){
            int c=((NMLISTVIEW*)lp)->iSubItem;
            if(c<0||c>6)return 0;
            sortDir=sortCol==c?-sortDir:c? -1:1;sortCol=c;
            filterRows();
            InvalidateRect(ListView_GetHeader(grid),NULL,FALSE);
        }
        return 0;
    }
    case WM_DRAWITEM:{
        DRAWITEMSTRUCT *d=(void*)lp;int id=d->CtlID;
        BOOL active=(id==ADAPT&&adaptive)||(id==MODE0+execution)||(id>=SHORT_TEST&&id<=LONG_TEST&&durations[id-SHORT_TEST]==bench.duration)||id==view||(id==OVERVIEW&&(view==RAM||view==CORES||view==DISKS))||(id==TRAY&&hideToTray)||(id==RECORD&&recording)
            ||(id>=FREQ1&&id<=FREQ30&&periods[id-FREQ1]==period)
            ||(id>=LOG_CPU&&id<=LOG_CORE&&(mask&(1<<(id-LOG_CPU))))
            ||(id>=H_SUM&&id<=H_DISK&&id-H_SUM==detailMode);
        COLORREF c=id==RAM?purple:id==DISKS?blue:active||id==CORES?mint:(d->itemState&ODS_DISABLED)?dim:id==END_TASK?RGB(255,152,152):white;
        HDC dc=d->hDC;RECT r=d->rcItem;
        fill(dc,0,0,r.right,r.bottom,active&&id>=FREQ1?RGB(31,68,66):id>=LOG_CPU&&id<=LOG_CORE?bg:active||id>=APPLY||id==RAM||id==DISKS||id==CORES||(d->itemState&ODS_SELECTED)?line:panel);
        WCHAR title[64];GetWindowTextW(d->hwndItem,title,COUNT(title));
        SetBkMode(dc,TRANSPARENT);SetTextColor(dc,c);SelectObject(dc,font(14,1));
        DrawTextW(dc,title,-1,&r,DT_SINGLELINE|DT_CENTER|DT_VCENTER|DT_NOPREFIX);
        if(d->itemState&ODS_FOCUS){InflateRect(&r,-2,-2);DrawFocusRect(dc,&r);}
        return TRUE;
    }
    case WM_DESTROY:if(sensorChild)CloseHandle(sensorChild);releaseCharts();closeTarget();KillTimer(hwnd,1);KillTimer(hwnd,2);removeTray();clearHistory();PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
int WINAPI WinMain(HINSTANCE inst,HINSTANCE prev,LPSTR args,int show){
    (void)prev;
    INITCOMMONCONTROLSEX init={sizeof(init),ICC_LISTVIEW_CLASSES};InitCommonControlsEx(&init);
    topology();findLowCpus();openSensor();
    BOOL install=!strcmp(args,"--install-pawnio");
    if((install||!strcmp(args,"--advanced-sensors"))&&!prepareAdvancedSensors(install))return 3;
    MEMORYSTATUSEX m={.dwLength=sizeof(m)};GlobalMemoryStatusEx(&m);ram.total=m.ullTotalPhys/GIB;
    WNDCLASSW cls={.lpfnWndProc=proc,.hInstance=inst,.lpszClassName=L"PulseMonitor",.hCursor=LoadCursor(NULL,IDC_ARROW),.hIcon=LoadIconW(inst,MAKEINTRESOURCEW(102))};
    if(!RegisterClassW(&cls))return 1;
    RECT r={0,0,1040,712},work;
    AdjustWindowRect(&r,WS_OVERLAPPEDWINDOW,FALSE);
    SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    int width=min(r.right-r.left,work.right-work.left),height=min(r.bottom-r.top,work.bottom-work.top);
    window=CreateWindowW(cls.lpszClassName,L"Pulse  •  Better Task Manager",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        (work.left+work.right-width)/2,(work.top+work.bottom-height)/2,width,height,NULL,NULL,inst,NULL);
    if(!window)return 2;
    SendMessageW(window,WM_SETICON,ICON_SMALL,(LPARAM)LoadImageW(inst,MAKEINTRESOURCEW(102),IMAGE_ICON,16,16,LR_SHARED));
    temporary=strstr(args,"--benchmark")!=NULL;
    if(!temporary)loadPreferences();
    else hideToTray=strstr(args,"--tray")!=NULL;
    const char *modeArg=strstr(args,"--mode=");
    if(temporary&&modeArg)applyMode(atoi(modeArg+7));
    if(strstr(args,"--record"))recording=TRUE;
    if(strstr(args,"--no-history"))recording=FALSE;
    if(strstr(args,"--no-tray"))hideToTray=FALSE;
    const char *groups=strstr(args,"--groups=");
    if(temporary&&groups&&atoi(groups+9)>0&&atoi(groups+9)<=ALL_LOG)mask=atoi(groups+9);
    if(strstr(args,"--full-history"))adaptive=FALSE;
    if(strstr(args,"--light"))mask=CPU_LOG|RAM_LOG;
    const char *cadence=strstr(args,"--history-seconds=");
    if(cadence&&validPeriod(atoi(cadence+18)))period=atoi(cadence+18);
    const char *opt=strstr(args,"--ms=");
    if(opt){
        char *end=NULL;
        long ms=strtol(opt+5,&end,10);
        if(ms>=10&&ms<=60000&&(!*end||*end==' ')){interval=(int)ms;showInterval();}
    }
    showInterval();updateOptions();
    ShowWindow(window,show);
    started=TRUE;
    armHistory();
    changeView(strstr(args,"--tasks")?TASKS:strstr(args,"--cores")?CORES:strstr(args,"--ram")?RAM:strstr(args,"--disks")?DISKS:OVERVIEW);
    if(temporary&&strstr(args,"--probe")){
        SetWindowTextW(window,L"Pulse tray benchmark");
        ShowWindow(window,SW_SHOWMINNOACTIVE);
    }
    MSG msg;
    while(GetMessageW(&msg,NULL,0,0)>0){
        if(msg.message==WM_KEYDOWN&&msg.wParam=='B'&&(GetKeyState(VK_CONTROL)&0x8000)){
            if(!bench.running&&!bench.modes)command(MODE_TEST);
            command(BENCH);SetFocus(buttons[RUN_TEST]);continue;
        }
        if(msg.message==WM_KEYDOWN&&view==SETTINGS&&msg.wParam==VK_RETURN&&msg.hwnd==intervalEdit){command(APPLY);continue;}
        if(msg.message==WM_KEYDOWN&&msg.wParam==VK_ESCAPE){command(RETURN_VIEW);continue;}
        if(msg.message==WM_KEYDOWN&&view==HISTORY&&(msg.wParam==VK_LEFT||msg.wParam==VK_RIGHT)){
            scrollSamples(msg.wParam==VK_RIGHT?1:-1);continue;
        }
        if(msg.message==WM_KEYDOWN&&msg.wParam==VK_TAB){
            SetFocus(GetNextDlgTabItem(window,GetFocus(),GetKeyState(VK_SHIFT)<0));continue;
        }
        TranslateMessage(&msg);DispatchMessageW(&msg);
    }
    releaseGpu();
    if(sensor!=INVALID_HANDLE_VALUE)CloseHandle(sensor);
    dropBuffer();DeleteObject(panelBrush);
    for(int i=0;i<32;i++)for(int j=0;j<2;j++)if(fonts[i][j])DeleteObject(fonts[i][j]);
    free(snapshotData);free(shown);free(current.rows);free(spare.rows);
    return 0;
}
