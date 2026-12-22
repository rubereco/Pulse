#pragma once
// Each graph spans the same session. Cache only the visible page's pixel
// columns, so moving the time cursor does not scan the whole buffer again.
#define FIELD(name) ((int)((offsetof(PointSample,name)-offsetof(PointSample,cpu))/sizeof(float)))
enum { THREAD_LOAD=100,CORE_POWER,DISK_ACTIVE,DISK_READ,DISK_WRITE,DISK_QUEUE,MEAN_LOAD,PEAK_LOAD };
typedef struct {float low,high,last;int state;} Column;
typedef struct {
    int field,key,width,range,first,last;
    unsigned revision;
    Column *bins;
    float peak;
    RECT rect;
} HistoryGraph;
static HistoryGraph charts[72];
static int chartCount,dragLeft,dragWidth;
static void releaseCharts(void){
    for(int i=0;i<COUNT(charts);i++)free(charts[i].bins);
    memset(charts,0,sizeof(charts));chartCount=0;
}
static PointSample *displayPoint(PointSample *s){
    static DisplayScratch scratch;
    return summarize(s,&scratch);
}
static double rawValue(PointSample *s,int field,int key){
    if(field<COUNT(s->values))return s->values[field];
    if(field==THREAD_LOAD||field==CORE_POWER)
        return s->cores?s->cores[(field==THREAD_LOAD?0:threadCount)+key]:NAN;
    if(field==MEAN_LOAD||field==PEAK_LOAD){
        if(!s->cores||!threadCount)return NAN;
        double v=0;
        for(int i=0;i<threadCount;i++){
            if(!isfinite(s->cores[i]))return NAN;
            v=field==PEAK_LOAD?fmax(v,s->cores[i]):v+s->cores[i]/threadCount;
        }
        return v;
    }
    for(int i=0;i<s->count;i++){
        DiskReading *d=s->drives+i;
        if(d->id==key)return field==DISK_ACTIVE?d->busy:field==DISK_READ?d->read:field==DISK_WRITE?d->write:d->queue;
    }
    return NAN;
}
static double traceValue(PointSample *s,int field,int key){
    if(s->high&&!s->low)return pairValue(rawValue(s,field,key),rawValue(s->high,field,key));
    if(s->low&&rangeView)s=rangeView==1?s->low:s->high;
    return rawValue(s,field,key);
}
static int graphTop(void){return 204;}
static int graphHeight(void){return max(34,min(112,(h-508)/3));}
static const int spans[]={30,60,300,900,3600,0};
static int zoom=1,firstVisible,lastVisible;
static double dragStart,dragEnd,windowEnd;
static int windowZoom=-1;
static void visibleRange(void){
    firstVisible=0;lastVisible=chartSamples()-1;
    if(!chartSamples()||!spans[zoom]){windowZoom=-1;return;}
    // Keep an older selection visible when stepping outside the latest window.
    double span=spans[zoom],end=point(chartSamples()-1)->at;
    double at=point(selectedPoint())->at;
    if(cursor&&windowZoom==zoom&&at>=windowEnd-span&&at<=windowEnd)end=fmin(end,windowEnd);
    else if(at<end-span)end=fmax(point(0)->at+span,at+span*.5);
    windowEnd=end;windowZoom=zoom;
    int a=0,b=chartSamples()-1;
    while(a<b){
        int mid=(a+b)/2;
        if(point(mid)->at<end-span)a=mid+1;else b=mid;
    }
    firstVisible=a;b=chartSamples()-1;
    while(a<b){
        int mid=(a+b+1)/2;
        if(point(mid)->at>end)b=mid-1;else a=mid;
    }
    lastVisible=a;
}
static double fractionAt(double at){
    double left=point(firstVisible)->at,span=point(lastVisible)->at-left;
    return span>0?(at-left)/span:1;
}
static void selectX(int x){
    if(chartSamples()<2)return;
    int width=dragging?dragWidth:w-104,left=dragging?dragLeft:52;
    double f=fmin(1,fmax(0,(x-left)/(double)max(1,width)));
    double a=dragging?dragStart:point(0)->at,b=dragging?dragEnd:point(chartSamples()-1)->at;
    double at=a+f*(b-a);
    cursor=at>=point(chartSamples()-1)->at?0:fmax(point(0)->at,at);
    InvalidateRect(window,NULL,FALSE);
}
static BOOL startScrub(int x,int y){
    if(!recording||chartSamples()<2)return FALSE;
    for(int i=0;i<chartCount;i++){
        RECT r=charts[i].rect;
        if(x>=r.left-3&&x<=r.right+3&&y>=r.top-4&&y<=r.bottom+4){
            dragLeft=r.left;dragWidth=r.right-r.left;
            visibleRange();
            dragStart=point(firstVisible)->at;dragEnd=point(lastVisible)->at;
            dragging=TRUE;SetCapture(window);selectX(x);return TRUE;
        }
    }
    return FALSE;
}
static void scrollSamples(int offset){
    if(!chartSamples())return;
    int index=selectedPoint()+offset;
    cursor=index>=chartSamples()-1?0:point(max(0,index))->at;
    InvalidateRect(window,NULL,FALSE);
}
static void prepareChart(HistoryGraph *g,int field,int key,int width){
    if(g->bins&&g->width==width&&g->revision==historyRevision&&g->first==firstVisible&&g->last==lastVisible&&g->range==rangeView&&g->field==field&&g->key==key)return;
    if(g->width!=width){free(g->bins);g->bins=NULL;}
    g->first=firstVisible;g->last=lastVisible;g->width=width;g->range=rangeView;g->revision=historyRevision;g->field=field;g->key=key;
    if(!g->bins)g->bins=malloc((width+1)*sizeof(Column));
    if(!g->bins)return;
    memset(g->bins,0,(width+1)*sizeof(Column));
    g->peak=0;BOOL gap=TRUE;
    for(int i=firstVisible;i<=lastVisible;i++){
        PointSample *s=point(i);
        float v=traceValue(s,field,key);
        if(!isfinite(v)){gap=TRUE;continue;}
        Column *b=g->bins+(int)(fractionAt(s->at)*width+.5);
        if(!b->state||gap||s->gap){
            b->low=b->high=v;b->state=gap||s->gap?1:2;
        }else{b->low=fminf(b->low,v);b->high=fmaxf(b->high,v);}
        b->last=v;gap=FALSE;g->peak=fmaxf(g->peak,v);
    }
}
static int chartY(int top,int height,double value,double scale){
    return top+height-(int)(height*fmin(1,fmax(0,value/scale))+.5);
}
static void trace(HDC dc,int x,int y,int width,int height,int field,int key,double scale,COLORREF color,BOOL overlay){
    if(width<2||height<3||chartCount>=COUNT(charts))return;
    HistoryGraph *g=charts+chartCount++;
    g->rect=(RECT){x,y,x+width,y+height};
    if(!recording){
        // Live graphs draw directly from the short display ring, without history bins.
        POINT pts[1024];int n=0;
        double start=frame(0)->data.at,span=frame(length-1)->data.at-start;
        if(!(scale>0)){
            scale=.001;
            for(int i=0;i<length;i++)scale=fmax(scale,rawValue(&frame(i)->data,field,key)*1.05);
        }
        if(!overlay){
            fill(dc,x,y+height,width,1,line);
            if(height>25)fill(dc,x,y+height/2,width,1,line);
            for(int i=0;i<=4;i++)fill(dc,x+i*width/4,y,1,height,line);
        }
        SelectObject(dc,GetStockObject(DC_PEN));SetDCPenColor(dc,color);
        for(int i=0;i<length;i++){
            PointSample *p=&frame(i)->data;
            double v=rawValue(p,field,key);
            if(isfinite(v))pts[n++]=(POINT){x+(int)(width*(span>0?(p->at-start)/span:1)+.5),chartY(y,height,v,scale)};
            if(!isfinite(v)||i==length-1){
                if(n>1)Polyline(dc,pts,n);
                if(n==1)SetPixelV(dc,pts[0].x,pts[0].y,color);
                n=0;
            }
        }
        return;
    }
    int steps=min(width,2048);
    prepareChart(g,field,key,steps);
    if(!g->bins)return;
    if(!(scale>0))scale=fmax(.001,g->peak*1.05);
    int index=selectedPoint();
    int mark=x+(int)(fractionAt(point(index)->at)*width+.5);
    if(!overlay){
        fill(dc,x,y+height,width,1,line);
        if(height>25)fill(dc,x,y+height/2,width,1,line);
        for(int i=0;i<=4;i++)fill(dc,x+i*width/4,y,1,height,line);
        fill(dc,mark,y,1,height+1,dim);
    }
    SelectObject(dc,GetStockObject(DC_PEN));SelectObject(dc,GetStockObject(DC_BRUSH));
    SetDCPenColor(dc,color);SetDCBrushColor(dc,color);
    for(int i=0;i<=steps;i++){
        Column *b=g->bins+i;
        if(!b->state)continue;
        int left=x+i*width/steps,end=chartY(y,height,b->last,scale);
        if(b->state==1){MoveToEx(dc,left,end,NULL);SetPixelV(dc,left,end,color);}
        else LineTo(dc,left,end);
        if(b->low!=b->high){
            MoveToEx(dc,left,chartY(y,height,b->high,scale),NULL);
            LineTo(dc,left,chartY(y,height,b->low,scale)+1);
            MoveToEx(dc,left,end,NULL);
        }
    }
    double v=traceValue(point(index),field,key);
    if(isfinite(v)){int end=chartY(y,height,v,scale);Ellipse(dc,mark-2,end-2,mark+3,end+3);}
}
static const WCHAR *timeLabel(SYSTEMTIME t){
    static WCHAR slots[4][20];static unsigned slot;
    WCHAR *p=slots[slot++%4];
    swprintf(p,20,L"%02d:%02d:%02d.%03d",t.wHour,t.wMinute,t.wSecond,t.wMilliseconds);return p;
}
static void headerGraph(HDC dc,PointSample *s){
    int a=FIELD(temp),b=FIELD(gtemp);double scale=125;
    const WCHAR *left=L"CPU",*right=L"GPU",*unit=L" °C";
    switch(detailMode){
        case 1:a=MEAN_LOAD;b=PEAK_LOAD;scale=100;left=L"Mean";right=L"Peak thread";unit=L"%";break;
        case 2:a=FIELD(gpu);b=FIELD(fan);scale=100;left=L"Load";right=L"Fan";unit=L"%";break;
        case 3:a=FIELD(ram);b=FIELD(standby);scale=s->physical;left=L"RAM used";right=L"Standby";unit=L" GiB";break;
        case 4:a=FIELD(busy);b=-1;scale=100;left=L"Busiest disk";unit=L"%";break;
    }
    int y=graphTop(),gh=graphHeight();
    card(dc,24,y-34,w-48,gh+64);
    label(dc,42,y-29,185,15,mint,0,L"●  %ls   %ls",left,number(rawValue(s,a,0),1,unit));
    if(b>=0)label(dc,230,y-29,205,15,blue,0,L"●  %ls   %ls",right,number(rawValue(s,b,0),1,unit));
    BOOL live=!recording;
    if(detailMode==3){
        static unsigned revision;static double low;static int first,last;
        if(live||historyRevision!=revision||first!=firstVisible||last!=lastVisible){
            first=firstVisible;last=lastVisible;
            low=NAN;revision=live?historyRevision-1:historyRevision;
            for(int i=live?0:firstVisible;i<=(live?length-1:lastVisible);i++){
                PointSample *v=live?&frame(i)->data:point(i);
                low=fmin(low,v->low?v->low->available:v->available);
                if(v->high&&!v->low)low=fmin(low,v->high->available);
            }
        }
        label(dc,430,y-29,w-470,14,dim,1,L"Available low   %ls     Usable   %ls",sizeText(low),sizeText(s->physical));
    }else if(detailMode==1)
        label(dc,430,y-29,w-470,14,dim,1,L"Package   %ls    %ls    %ls",number(s->cpu,1,L"%"),number(s->temp,1,L" °C"),number(s->power,1,L" W"));
    else if(live)label(dc,430,y-29,w-470,14,dim,1,L"%ls",L"Current readings");
    else label(dc,430,y-29,w-470,14,dim,1,L"%d points   ·   %ls",lastVisible-firstVisible+1,budgetReached?L"Memory limit reached":L"Drag any graph to rewind");
    trace(dc,43,y,w-86,gh,a,0,scale,mint,FALSE);
    if(b>=0)trace(dc,43,y,w-86,gh,b,0,scale,blue,TRUE);
    label(dc,42,y+gh+4,130,13,dim,0,L"%ls",timeLabel(live?frame(0)->data.time:point(firstVisible)->time));
    label(dc,w-172,y+gh+4,130,13,dim,1,L"%ls",timeLabel(live?frame(length-1)->data.time:point(lastVisible)->time));
    if(live){
        label(dc,w/2-85,y+gh+4,200,13,dim,0,L"0–%ls   ·   %.1f s",number(scale,0,unit),s->at-frame(0)->data.at);return;
    }
    int weight=point(selectedPoint())->weight;
    label(dc,w/2-95,y+gh+4,240,13,dim,0,L"0–%ls   ·   %d %ls",number(scale,0,unit),weight,weight==1?L"reading":L"readings");
}
static void historyCores(HDC dc,PointSample *s,int top,int height){
    if(!coreCount||!s->cores){
        label(dc,30,top+15,w-60,16,dim,0,!recording?L"Core data unavailable.":L"No cores recorded here. Enable Cores in Settings or choose another time.");return;
    }
    int first=8*(detailPage%((coreCount+7)/8)),cw=(w-84)/4,ch=(height-10)/2;
    for(int i=0;i<8&&first+i<coreCount;i++){
        int id=first+i,x=24+i%4*(cw+12),y=top+i/4*(ch+10),n=cores[id].count;
        card(dc,x,y,cw,ch);
        double avg=0;
        for(int j=0;j<n;j++)avg+=s->cores[logical[cores[id].first+j]]/n;
        label(dc,x+12,y+4,84,16,white,0,L"Core %d",id);
        label(dc,x+90,y+4,cw-102,16,mint,1,L"%ls",number(avg,1,L"%"));
        label(dc,x+12,y+25,88,14,gold,0,L"%ls",number(s->cores[threadCount+id],2,L" W"));
        trace(dc,x+101,y+30,cw-115,10,CORE_POWER,id,0,gold,FALSE);
        int row=(ch-49)/n;
        for(int j=0;j<n;j++){
            int k=logical[cores[id].first+j],ty=y+45+j*row;
            COLORREF c=j?blue:mint;
            label(dc,x+12,ty,cw-88,13,dim,0,L"Thread %d",k);
            label(dc,x+cw-85,ty,73,13,c,1,L"%ls",number(s->cores[k],1,L"%"));
            trace(dc,x+13,ty+22,cw-26,row-26,THREAD_LOAD,k,100,c,FALSE);
        }
    }
}
static void historyDisks(HDC dc,PointSample *s,int top,int height){
    if(!s->count){
        label(dc,30,top+15,w-60,16,dim,0,!recording?L"No physical disks accessible. Check permissions and rescan.":L"No disks recorded here. Enable Disks in Settings or choose another time.");return;
    }
    int first=3*(detailPage%((s->count+2)/3)),ch=(height-16)/3;
    const WCHAR *names[]={L"Active",L"Read",L"Write",L"Queue"};
    COLORREF colors[]={blue,mint,gold,purple};
    for(int i=0;i<3&&first+i<s->count;i++){
        int y=top+i*(ch+8),col=(w-78)/4;
        DiskReading d=s->drives[first+i];int key=d.id;
        DriveLabel *l=key>=0&&key<labelCount?driveLabels+key:NULL;
        card(dc,24,y,w-48,ch);
        label(dc,40,y+4,215,16,white,0,L"Disk %d    %ls",l?l->number:key<0?-1-key:key,l?l->letters:L"");
        if(l){
            label(dc,246,y+6,w-445,14,dim,0,L"%ls",l->name);
            label(dc,w-195,y+5,154,14,dim,1,L"%ls",sizeText(l->size));
        }
        for(int j=0;j<4;j++){
            int x=40+j*col,field=DISK_ACTIVE+j;
            label(dc,x,y+29,54,13,colors[j],0,L"%ls",names[j]);
            label(dc,x+54,y+28,col-68,14,white,1,L"%ls",number(rawValue(s,field,key),j==3?0:1,j==0?L"%":j==3?L"":L" MiB/s"));
            trace(dc,x+1,y+54,col-16,ch-64,field,key,j?0:100,colors[j],FALSE);
        }
    }
}
static void historyOverview(HDC dc,PointSample *s,int top,int height){
    int cw=(w-60)/2,ch=height*56/100;
    for(int i=0;i<2;i++){
        int x=24+i*(cw+12);COLORREF c=i?blue:mint;
        card(dc,x,top,cw,ch);
        label(dc,x+15,top+7,70,18,c,0,i?L"GPU":L"CPU");
        label(dc,x+80,top+10,cw-95,13,dim,1,L"%ls",i?nv.name:model);
        label(dc,x+15,top+34,cw-30,16,white,0,L"%ls     ·     %ls     ·     %ls",
            number(i?s->gpu:s->cpu,1,L"%"),number(i?s->gtemp:s->temp,1,L" °C"),number(i?s->gpower:s->power,1,L" W"));
        trace(dc,x+16,top+65,cw-32,ch-102,i?FIELD(gpu):FIELD(cpu),0,100,c,FALSE);
        if(i)label(dc,x+15,top+ch-29,cw-30,13,dim,0,L"Clock  %ls     Fan  %ls",number(s->clock,0,L" MHz"),number(s->fan,0,L"%"));
        else label(dc,x+15,top+ch-29,cw-30,13,dim,0,L"%d cores   ·   %d threads   ·   %ls",coreCount,threadCount,sensorStatus);
    }
    int y=top+ch+10,bh=height-ch-10,col=(w-72)/3;
    for(int i=0;i<3;i++){
        int x=24+i*(col+12);COLORREF c=i==0?purple:i==1?gold:blue;
        double used=i?s->vram:s->ram,total=i?s->videoTotal:s->physical;
        card(dc,x,y,col,bh);
        label(dc,x+14,y+6,90,16,c,0,i==0?L"RAM":i==1?L"VRAM":L"Disks");
        label(dc,x+90,y+6,col-105,16,white,1,L"%ls",number(i==2?s->busy:total>0?100*used/total:NAN,1,L"%"));
        trace(dc,x+15,y+35,col-30,bh-71,i==2?FIELD(busy):i?FIELD(vram):FIELD(ram),0,i==2?100:total,c,FALSE);
        if(i==2)label(dc,x+13,y+bh-29,col-26,13,dim,0,L"R %ls     W %ls",number(s->read,1,L" MiB/s"),number(s->write,1,L" MiB/s"));
        else label(dc,x+13,y+bh-29,col-26,14,dim,0,L"%ls / %ls",sizeText(used),sizeText(total));
    }
}
typedef struct {const WCHAR *name;int field;const WCHAR *unit;int digits;double scale;} Metric;
static void historyMetrics(HDC dc,PointSample *s,int top,int height,BOOL gpu){
    double total=s->physical;
    Metric graphics[]={
        {L"GPU load",FIELD(gpu),L"%",1,100},{L"Temperature",FIELD(gtemp),L" °C",1,125},
        {L"GPU power",FIELD(gpower),L" W",1,0},{L"Clock",FIELD(clock),L" MHz",0,0},
        {L"Fan",FIELD(fan),L"%",0,100},{L"VRAM used",FIELD(vram),NULL,0,s->videoTotal}};
    Metric memory[]={
        {L"In use",FIELD(active),NULL,0,total},{L"Modified",FIELD(modified),NULL,0,total},
        {L"Standby",FIELD(standby),NULL,0,total},{L"Free + zeroed",FIELD(free),NULL,0,total},
        {L"Available",FIELD(available),NULL,0,total},{L"Cached",FIELD(cached),NULL,0,total},
        {L"RAM used",FIELD(ram),NULL,0,total},{L"Usable",FIELD(physical),NULL,0,total},
        {L"Committed",FIELD(commit),NULL,0,s->limit},{L"Commit limit",FIELD(limit),NULL,0,0},
        {L"Commit used",FIELD(committedPct),L"%",1,100},{L"Pages read",FIELD(rate),L" /s",0,0}};
    int cols=gpu?3:4,rows=gpu?2:3,cw=(w-48-(cols-1)*10)/cols,ch=(height-(rows-1)*8)/rows;
    COLORREF colors[]={mint,blue,gold,purple};
    for(int i=0;i<cols*rows;i++){
        Metric m=(gpu?graphics:memory)[i];
        int x=24+(i%cols)*(cw+10),y=top+(i/cols)*(ch+8);
        double value=rawValue(s,m.field,0);
        card(dc,x,y,cw,ch);
        label(dc,x+12,y+4,cw-24,14,colors[i%4],0,L"%ls",m.name);
        const WCHAR *v=m.unit?number(value,m.digits,m.unit):sizeText(value);
        if(gpu&&i==5)label(dc,x+12,y+24,cw-24,17,white,0,L"%ls / %ls",v,sizeText(s->videoTotal));
        else label(dc,x+12,y+24,cw-24,gpu?20:16,white,0,L"%ls",v);
        trace(dc,x+13,y+53,cw-26,ch-64,m.field,0,m.scale,colors[i%4],FALSE);
    }
}
static void timelineView(HDC dc){
    chartCount=0;
    BOOL live=!recording;
    if(live)label(dc,24,86,w-200,19,paused?gold:mint,0,L"%ls",paused?L"Paused":L"System overview");
    if(live?!length:!chartSamples()){
        if(IsWindowVisible(buttons[H_NEXT]))ShowWindow(buttons[H_NEXT],SW_HIDE);
        label(dc,30,195,w-60,18,dim,0,paused?L"Resume to collect samples.":L"Waiting for the first reading…");return;
    }
    if(!live){
        visibleRange();
        static BOOL following=TRUE;
        if(following!=!cursor){following=!cursor;InvalidateRect(buttons[LATEST],NULL,FALSE);}
    }
    PointSample *entry=live?&frame(length-1)->data:point(selectedPoint()),*s=live?entry:displayPoint(entry);
    // A user may opt out of recording groups still visible in Performance.
    // Use current values only at the newest edge, never at a historical cursor.
    if(!live&&!cursor&&length&&mask!=ALL_LOG&&frame(length-1)->data.at>=entry->at)
        s=&frame(length-1)->data;
    if(!live)label(dc,510,89,w-750,16,cursor?gold:mint,1,L"%ls",timeLabel(entry->time));
    int pages=detailMode==1?(coreCount+7)/8:detailMode==4?(s->count+2)/3:0;
    if((pages>1)!=!!IsWindowVisible(buttons[H_NEXT]))ShowWindow(buttons[H_NEXT],pages>1?SW_SHOWNA:SW_HIDE);
    headerGraph(dc,s);
    int top=graphTop()+graphHeight()+40,height=h-77-top;
    switch(detailMode){
        case 1:historyCores(dc,s,top,height);break;
        case 2:case 3:historyMetrics(dc,s,top,height,detailMode==2);break;
        case 4:historyDisks(dc,s,top,height);break;
        default:historyOverview(dc,s,top,height);break;
    }
    int room=w-52-((view==OVERVIEW||view==CORES)&&offerSensors()?213:0);
    if(live)label(dc,26,h-70,room,13,dim,0,L"%d ms refresh   ·   Last 60 seconds   ·   Start recording to rewind.",interval);
    else label(dc,26,h-70,room,13,dim,0,L"%d ms refresh   ·   %.2f MiB   ·   %ls",interval,(historyBytes+INDEX_BYTES)/MIB,
        cursor?L"Arrows step through readings. Select Latest to follow new readings.":
        mask!=ALL_LOG?L"Only enabled groups have recorded graphs.":L"Drag a graph to rewind. Arrow keys step through readings.");
}
#undef FIELD
