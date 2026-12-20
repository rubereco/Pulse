#pragma once
static void diskView(HDC dc){
    label(dc,134,85,220,22,white,0,L"Physical disks");
    label(dc,340,91,w-590,14,dim,0,L"Active time   ·   Last 60 seconds");
    if(!diskCount)label(dc,24,150,w-48,16,dim,0,L"No physical disks accessible. Check permissions and rescan.");
    int height=(h-230)/3;
    for(int i=0;i<3 && page*3+i<diskCount;i++){
        int id=page*3+i,y=132+i*(height+10);
        Drive *d=drives+id;
        card(dc,24,y,w-48,height);
        label(dc,42,y+10,235,17,blue,0,L"Disk %d   %ls",d->id,d->letters);
        label(dc,282,y+12,w-496,14,dim,0,L"%ls",d->name);
        label(dc,w-200,y+11,156,15,white,1,L"%ls",sizeText(d->size));
        const WCHAR *fields[]={L"Active",L"Read",L"Write",L"Queue"};
        int col=(w-80)/6;
        for(int k=0;k<4;k++){
            int left=42+k*col;
            label(dc,left,y+height/2-17,col,14,dim,0,L"%ls",fields[k]);
            const WCHAR *v=k==0?number(d->busy,1,L"%"):k==1?number(d->read,1,L" MiB/s"):
                k==2?number(d->write,1,L" MiB/s"):number(d->valid?d->queue:NAN,0,L"");
            label(dc,left,y+height/2+5,col,16,k==0?mint:white,0,L"%ls",v);
        }
        plot(dc,42+4*col,y+44,w-86-4*col,height-62,id,blue);
    }
    label(dc,24,h-80,w-48,14,dim,0,L"Queue counts outstanding requests. Overview shows the busiest disk and combined transfer rates.");
}
static void settingsView(HDC dc){
    label(dc,134,85,320,22,white,0,L"Monitoring settings");
    label(dc,w-345,91,320,14,dim,1,L"Settings last until Pulse closes");
    card(dc,24,134,w-48,156);
    label(dc,44,149,w-90,18,mint,0,L"Refresh interval");
    label(dc,182,193,90,15,dim,0,L"seconds");
    label(dc,44,240,w-88,14,invalidInterval?gold:dim,0,invalidInterval?
        L"Enter 0.01 to 60 seconds, with up to three decimal places.":L"0.01–60 seconds. Faster updates use more CPU. Hardware sensors refresh at most four times a second.");
    card(dc,24,306,w-48,102);
    label(dc,44,320,w-230,18,blue,0,L"Session history");
    label(dc,44,352,w-230,14,dim,0,L"Keep two hours in RAM, sampling every two seconds across tabs and while minimized.");
    label(dc,44,374,w-230,14,dim,0,L"Leaving it off saves work. Closing Pulse discards all readings.");
    card(dc,24,424,w-48,98);
    label(dc,44,439,w-230,18,purple,0,L"Minimize to tray");
    label(dc,44,472,w-230,14,dim,0,L"Click the tray icon to restore Pulse. Right-click for Exit. The window close button always exits.");
    label(dc,44,535,w-88,14,dim,0,L"CPU load follows your interval. Windows timer precision can limit very short intervals. Pause stops all sampling.");
}
static int graphTop(void){return 195;}
static int graphHeight(void){return h-463;}
static int mapX(double at){
    if(samples<2)return w-52;
    double span=point(samples-1)->at-point(0)->at;
    return 52+(int)((at-point(0)->at)*(w-104)/fmax(.001,span));
}
static void selectX(int x){
    if(samples<2)return;
    double frac=fmin(1,fmax(0,(x-52.)/(w-104)));
    cursor=frac==1?0:point(0)->at+frac*(point(samples-1)->at-point(0)->at);
    InvalidateRect(window,NULL,FALSE);
}
static void scrollSamples(int offset){
    if(!samples)return;
    int index=selectedPoint()+offset;
    cursor=index>=samples-1?0:point(max(0,index))->at;
    InvalidateRect(window,NULL,FALSE);
}
static void timelineView(HDC dc){
    label(dc,24,84,255,23,white,0,L"Session history");
    label(dc,260,92,w-580,14,dim,0,recording?(paused?L"Paused":L"Recording every 2 s"):L"Recording off");
    if(!samples){
        card(dc,24,135,w-48,175);
        label(dc,50,160,w-100,20,white,0,L"No samples yet");
        label(dc,50,201,w-100,15,dim,0,L"Turn recording on to keep the last two hours, even in the tray. Pause stops all recording.");
        label(dc,50,231,w-100,15,dim,0,L"History stays in memory and disappears when you exit Pulse.");
        return;
    }
    int selected=selectedPoint(),top=graphTop(),gh=graphHeight();
    PointSample *s=point(selected);
    card(dc,24,135,w-48,gh+110);
    label(dc,46,149,170,17,mint,0,L"●  CPU   %ls",number(s->temp,1,L" °C"));
    label(dc,220,149,170,17,blue,0,L"●  GPU   %ls",number(s->gtemp,1,L" °C"));
    label(dc,384,149,w-428,17,white,1,L"%ls   %02d:%02d:%02d",cursor?L"Selected":L"Latest",s->time.wHour,s->time.wMinute,s->time.wSecond);
    for(int i=0;i<=4;i++)fill(dc,52,top+i*gh/4,w-104,1,line);
    for(int i=0;i<=8;i++)fill(dc,52+i*(w-104)/8,top,1,gh,line);
    SelectObject(dc,GetStockObject(DC_PEN));SelectObject(dc,GetStockObject(DC_BRUSH));
    int marker=mapX(s->at);
    fill(dc,marker,top,2,gh,dim);
    for(int k=0;k<2;k++){
        COLORREF c=k?blue:mint;SetDCPenColor(dc,c);SetDCBrushColor(dc,c);
        BOOL connected=FALSE;
        for(int i=0;i<samples;i++){
            PointSample *v=point(i);
            double t=k?v->gtemp:v->temp;
            if(!isfinite(t)){connected=FALSE;continue;}
            int x=mapX(v->at),y=top+gh-(int)(gh*fmin(125,fmax(t,0))/125);
            if(connected&&v->at-point(i-1)->at<5)LineTo(dc,x,y);else MoveToEx(dc,x,y,NULL);
            if(i==selected)Ellipse(dc,x-4,y-4,x+5,y+5);
            connected=TRUE;
        }
    }
    SYSTEMTIME a=point(0)->time,b=point(samples-1)->time;
    label(dc,48,top+gh+9,140,13,dim,0,L"%02d:%02d:%02d",a.wHour,a.wMinute,a.wSecond);
    label(dc,w-195,top+gh+9,147,13,dim,1,L"%02d:%02d:%02d",b.wHour,b.wMinute,b.wSecond);
    label(dc,w/2-86,top+gh+9,200,13,dim,0,L"Temperature   /   0–125 °C");
    const WCHAR *titles[]={L"CPU load",L"GPU load",L"RAM used",L"Disk read",L"CPU power",L"GPU power",L"VRAM used",L"Disk write"};
    double values[]={s->cpu,s->gpu,s->ram,s->read,s->power,s->gpower,s->vram,s->write};
    int col=(w-48)/4;
    card(dc,24,h-205,w-48,132);
    for(int i=0;i<8;i++){
        int x=46+col*(i%4),y=h-196+i/4*60;
        label(dc,x,y,col-24,13,dim,0,L"%ls",titles[i]);
        label(dc,x,y+20,col-24,17,white,0,L"%ls",number(values[i],1,i<2?L"%":i==3||i==7?L" MiB/s":i==2||i==6?L" GiB":L" W"));
    }
    label(dc,28,h-68,w-50,13,dim,0,L"Drag on the graph or scroll to inspect readings. Hold Shift to step one sample. Latest returns to live tracking.");
}
