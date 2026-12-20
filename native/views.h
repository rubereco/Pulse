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
    label(dc,617,91,w-642,14,saveFailed?gold:dim,1,saveFailed?L"Could not save your settings":temporary?L"Temporary settings":L"Preferences saved on this PC");
    card(dc,24,128,w-48,115);
    label(dc,44,138,w-90,17,mint,0,L"Live refresh");
    label(dc,170,176,85,15,dim,0,L"seconds");
    label(dc,44,212,w-88,14,invalidInterval?gold:dim,0,invalidInterval?
        L"Enter 0.01 to 60 seconds with up to three decimal places.":L"History follows live refresh. Hardware readings can repeat below 0.25 s. Batches stay in RAM.");
    card(dc,24,254,w-48,208);
    label(dc,44,267,w-230,18,blue,0,L"Session history");
    label(dc,44,291,w-230,13,dim,0,recording?L"Up to 2 hours or 16 MiB. Adaptive groups older readings after 5 and 30 minutes.":L"Recording disabled. Start recording to enable automatic recording on launch.");
    label(dc,44,320,106,15,white,0,L"In tray every");
    label(dc,44,355,w-90,14,dim,0,L"Include in history");
    label(dc,44,426,w-88,14,emptySelection?gold:dim,0,emptySelection?
        L"Keep at least one group or stop recording.":L"Batch sets when readings appear in History. Adaptive keeps averages, minima and maxima.");
    card(dc,24,474,w-48,75);
    label(dc,44,485,w-230,17,purple,0,L"Minimize to tray");
    label(dc,44,513,w-230,14,dim,0,L"Click the tray icon to restore. Right-click for Exit. Closing the window always clears history.");
}
static int graphTop(void){return 187;}
static int graphHeight(void){return h-490;}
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
static double chartValue(PointSample *s,int chart,int k){
    switch(chart){
    case 1:{
        if(!s->cores)return NAN;
        double peak=0,sum=0;
        for(int i=0;i<threadCount;i++){
            double load=s->cores[i];if(!isfinite(load))return NAN;
            peak=fmax(peak,load);sum+=load;
        }
        return k?peak:sum/threadCount;
    }
    case 2:return k?s->fan:s->gpu;
    case 3:return 100.*(k?s->standby:s->ram)/ram.total;
    case 4:return k?NAN:s->busy;
    case 5:return k?s->busy:100.*s->ram/ram.total;
    case 6:return k?NAN:s->vram;
    default:return k?s->gtemp:s->temp;
    }
}
static PointSample *displayPoint(PointSample *s){
    static DisplayScratch scratch;
    return summarize(s,&scratch);
}
static void timelineView(HDC dc){
    label(dc,24,84,255,23,white,0,L"Session history");
    label(dc,260,92,w-580,14,dim,0,recording?(paused?L"Paused":L"%d ms  ·  Batch %d s"):L"Recording off",interval,batchSeconds);
    if(!samples){
        card(dc,24,135,w-48,175);
        label(dc,50,160,w-100,20,white,0,L"No samples yet");
        label(dc,50,201,w-100,15,dim,0,L"Turn recording on to keep up to two hours, including tray time. Pause stops all recording.");
        label(dc,50,231,w-100,15,dim,0,L"History stays in memory and disappears when you exit Pulse.");
        return;
    }
    int selected=selectedPoint(),top=graphTop(),gh=graphHeight();
    DisplayScratch selectedData;
    PointSample *entry=point(selected),*s=summarize(entry,&selectedData);
    card(dc,24,135,w-48,gh+100);
    int chart=detailMode;
    if(!chart&&!(s->groups&(CPU_LOG|GPU_LOG)))
        chart=s->groups&(RAM_LOG|DISK_LOG)?5:s->groups&CORE_LOG?1:6;
    const WCHAR *series[][2]={{L"CPU",L"GPU"},{L"Mean",L"Peak thread"},{L"Load",L"Fan"},
        {L"RAM",L"Standby"},{L"Busiest disk",L""},{L"RAM",L"Disk"},{L"VRAM",L""}};
    double scale=chart==6?fmax(nv.total,1):chart?100:125;
    if(chart==6)for(int i=0;i<samples;i++)scale=fmax(scale,displayPoint(point(i))->vram);
    for(int k=0;k<2;k++)if(*series[chart][k])
        label(dc,46+k*206,149,205,16,k?blue:mint,0,L"●  %ls   %ls",series[chart][k],
            number(chartValue(s,chart,k),1,chart==6?L" GiB":chart?L"%":L" °C"));
    label(dc,462,149,w-506,17,white,1,L"%ls   %02d:%02d:%02d.%03d",cursor?L"Selected":L"Latest",entry->time.wHour,entry->time.wMinute,entry->time.wSecond,entry->time.wMilliseconds);
    for(int i=0;i<=4;i++)fill(dc,52,top+i*gh/4,w-104,1,line);
    for(int i=0;i<=8;i++)fill(dc,52+i*(w-104)/8,top,1,gh,line);
    SelectObject(dc,GetStockObject(DC_PEN));SelectObject(dc,GetStockObject(DC_BRUSH));
    int marker=mapX(entry->at);
    fill(dc,marker,top,2,gh,dim);
    for(int k=0;k<2;k++){
        COLORREF c=k?blue:mint;SetDCPenColor(dc,c);SetDCBrushColor(dc,c);
        BOOL connected=FALSE;
        for(int i=0;i<samples;i++){
            PointSample *v=point(i);
            double t=chartValue(displayPoint(v),chart,k);
            if(!isfinite(t)){connected=FALSE;continue;}

            int x=mapX(v->at),y=top+gh-(int)(gh*fmin(scale,fmax(t,0))/scale);
            if(connected&&!v->gap)LineTo(dc,x,y);else MoveToEx(dc,x,y,NULL);
            if(i==selected)Ellipse(dc,x-4,y-4,x+5,y+5);
            connected=TRUE;
        }
    }
    SYSTEMTIME a=point(0)->time,b=point(samples-1)->time;
    label(dc,48,top+gh+9,140,13,dim,0,L"%02d:%02d:%02d",a.wHour,a.wMinute,a.wSecond);
    label(dc,w-195,top+gh+9,147,13,dim,1,L"%02d:%02d:%02d",b.wHour,b.wMinute,b.wSecond);
    label(dc,w/2-102,top+gh+9,245,13,dim,0,chart==6?L"VRAM   /   0–%.1f GiB":chart?L"Utilization   /   0–100%%":L"Temperature   /   0–125 °C",scale);
    card(dc,24,h-205,w-48,132);
    if(detailMode==1){
        if(!s->cores||!coreCount)label(dc,46,h-163,w-92,16,dim,0,L"No core data for this sample. Enable Cores in Settings.");
        else{
            int base=detailPage%((coreCount+3)/4)*4,col=(w-48)/4;
            for(int i=base;i<base+4&&i<coreCount;i++){
                int x=44+(i-base)*col;
                label(dc,x,h-190,col-25,17,mint,0,L"Core %d    %ls",i,number(s->cores[threadCount+i],2,L" W"));
                for(int j=0;j<cores[i].count&&j<3;j++){
                    int k=logical[cores[i].first+j];
                    label(dc,x,h-159+24*j,col-25,15,white,0,L"Thread %d    %ls",k,number(s->cores[k],1,L"%"));
                }
            }
        }
    }else if(detailMode==4){
        if(!s->count)label(dc,46,h-163,w-92,16,dim,0,L"No disks recorded for this sample.");
        else{
            int base=detailPage%((s->count+2)/3)*3;
            for(int i=base;i<base+3&&i<s->count;i++){
                DiskReading *d=s->drives+i;
                int y=h-188+(i-base)*37,col=(w-80)/5;
                label(dc,44,y,col,16,blue,0,L"Disk %d",d->id);
                label(dc,44+col,y,col,15,white,0,L"Active  %ls",number(d->busy,1,L"%"));
                label(dc,44+2*col,y,col,15,white,0,L"R  %ls",number(d->read,1,L" MiB/s"));
                label(dc,44+3*col,y,col,15,white,0,L"W  %ls",number(d->write,1,L" MiB/s"));
                label(dc,44+4*col,y,col,15,white,0,L"Queue  %ls",number(d->queue,0,L""));
            }
        }
    }else if(detailMode==2||detailMode==3){
        const WCHAR *gpuLabels[]={L"Load",L"Temperature",L"Power",L"VRAM",L"Clock",L"Fan"};
        const WCHAR *memoryLabels[]={L"RAM used",L"Available",L"Standby",L"Free + zeroed",L"Modified",L"Committed",L"Limit",L"Pages in"};
        const WCHAR *units[]={L"%",L" °C",L" W",L" GiB",L" MHz",L"%"};
        double gpuVals[]={s->gpu,s->gtemp,s->gpower,s->vram,s->clock,s->fan};
        double ramVals[]={s->ram,s->available,s->standby,s->free,s->modified,s->commit,s->limit,s->rate};
        BOOL gpu=detailMode==2;
        int col=(w-48)/4;
        for(int i=0;i<(gpu?6:8);i++){
            int x=46+col*(i%4),y=h-196+i/4*60;
            label(dc,x,y,col-24,13,dim,0,L"%ls",gpu?gpuLabels[i]:memoryLabels[i]);
            label(dc,x,y+20,col-24,17,white,0,L"%ls",gpu?number(gpuVals[i],i>=4?0:1,units[i]):i==7?number(s->rate,0,L" /s"):sizeText(ramVals[i]));
        }
    }else{
    const WCHAR *titles[]={L"CPU load",L"GPU load",L"RAM used",L"Disk read",L"CPU power",L"GPU power",L"VRAM used",L"Disk write"};
    double values[]={s->cpu,s->gpu,s->ram,s->read,s->power,s->gpower,s->vram,s->write};
    int col=(w-48)/4;
    for(int i=0;i<8;i++){
        int x=46+col*(i%4),y=h-196+i/4*60;
        label(dc,x,y,col-24,13,dim,0,L"%ls",titles[i]);
        label(dc,x,y+20,col-24,17,white,0,L"%ls",number(values[i],1,i<2?L"%":i==3||i==7?L" MiB/s":i==2||i==6?L" GiB":L" W"));
    }
    }
    label(dc,28,h-68,w-50,13,dim,0,L"%d points   ·   %d reading(s) here   ·   %.2f MiB   ·   %ls",samples,entry->weight,(historyBytes+INDEX_BYTES)/MIB,budgetReached?L"Memory limit reached. Oldest points expire first.":L"Shift + scroll steps through points. Click Average to see extremes.");
}
