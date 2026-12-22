#pragma once
// The newest queue also holds an unpublished tail. Batching advances a boundary,
// never a second copy of the readings. Older queues hold 500 ms and 1 s buckets.
#define SPAN 7200
#define HISTORY_BUDGET (16u*1024*1024)
#define RAW_CAP 98304
#define TIER_CAP 8192
// A session-local key separates drives even when Windows reuses a disk number.
typedef struct {int number;WCHAR name[128],letters[84];double size;} DriveLabel;
static DriveLabel driveLabels[128];
static int labelCount;
static unsigned historyRevision;
typedef struct {float busy,read,write,queue;int id;} DiskReading;
typedef struct PointSample PointSample;
struct PointSample {
    double at;
    SYSTEMTIME time;
    int groups,cadence,count,weight;
    BOOL gap,onLow;
    float sampleMs;
    union {
        struct {float cpu,gpu,temp,gtemp,power,gpower,ram,vram,read,write,busy,clock,fan;
                float available,standby,modified,free,commit,limit,rate;
                float active,cached,physical,videoTotal,committedPct;};
        float values[25];
    };
    float *cores;
    DiskReading *drives;
    PointSample *low,*high;
};
typedef struct {PointSample **data;int head,n,cap;} Queue;
static PointSample *recent[RAW_CAP],*middle[TIER_CAP],*older[TIER_CAP];
static Queue tiers[]={{older,0,0,TIER_CAP},{middle,0,0,TIER_CAP},{recent,0,0,RAW_CAP}};
static int samples,pending,detailPage,detailMode,rangeView;
static double cursor,sessionAt,batchAt;
static unsigned historyReads;
static BOOL budgetReached;
static size_t historyBytes;
#define INDEX_BYTES (sizeof(recent)+sizeof(middle)+sizeof(older)+sizeof(driveLabels))
static PointSample *atIndex(Queue *q,int i){return q->data[(q->head+i)%q->cap];}
static PointSample *point(int i){
    for(int k=0;k<3;k++){
        if(i<tiers[k].n)return atIndex(&tiers[k],i);
        i-=tiers[k].n;
    }
    return NULL;
}
// The pending tail is already in the same queue and safe to read on the UI thread.
static int chartSamples(void){return samples+pending;}
static int selectedPoint(void){
    int n=chartSamples();
    if(!cursor||n<2)return n-1;
    int a=0,b=n-1;
    while(a<b){
        int mid=(a+b)/2;
        if(point(mid)->at<cursor)a=mid+1;else b=mid;
    }
    return a>0&&cursor-point(a-1)->at<point(a)->at-cursor?a-1:a;
}
// One allocation per point, including only enabled details. Reuse blocks for
// steady state sampling. The budget includes the index and recycled blocks.
typedef struct Block {struct Block *next;size_t bytes;} Block;
static Block *freeBlocks;
static int spareCount;
static void releaseSpare(void){
    while(freeBlocks){Block *b=freeBlocks;freeBlocks=b->next;historyBytes-=b->bytes;free(b);}
    spareCount=0;
}
static void disposePoint(PointSample *s){
    if(!s)return;
    if(s->low)disposePoint(s->low);
    if(s->high)disposePoint(s->high);
    Block *b=(Block*)s-1;
    if(spareCount<128){b->next=freeBlocks;freeBlocks=b;spareCount++;}
    else{historyBytes-=b->bytes;free(b);}
}
static PointSample *popFront(Queue *q){
    PointSample *s=atIndex(q,0);
    q->head=(q->head+1)%q->cap;q->n--;return s;
}
static void discardFirst(void){
    historyRevision++;
    for(int k=0;k<3;k++)if(tiers[k].n){
        disposePoint(popFront(&tiers[k]));
        if(samples)samples--;else pending--;
        break;
    }
}
static PointSample *allocatePoint(int groups,int disks,BOOL allowEvict){
    int n=(groups&CORE_LOG)&&coreCount?threadCount+coreCount:0;
    size_t bytes=sizeof(Block)+sizeof(PointSample)+n*sizeof(float)+disks*sizeof(DiskReading);
    Block *b;
    if(freeBlocks&&freeBlocks->bytes==bytes){b=freeBlocks;freeBlocks=b->next;spareCount--;}
    else{
        while(INDEX_BYTES+historyBytes+bytes>HISTORY_BUDGET){
            if(freeBlocks){releaseSpare();continue;}
            if(!allowEvict||!(samples+pending))return NULL;
            budgetReached=TRUE;discardFirst();
        }
        b=malloc(bytes);if(!b)return NULL;
        b->bytes=bytes;historyBytes+=bytes;
    }
    PointSample *s=(PointSample*)(b+1);
    *s=(PointSample){.groups=groups,.count=disks,.weight=1};
    for(int j=0;j<COUNT(s->values);j++)s->values[j]=NAN;
    if(n)s->cores=(float*)(s+1);
    if(disks)s->drives=(DiskReading*)((float*)(s+1)+n);
    return s;
}
static PointSample *cloneValues(PointSample *src){
    PointSample *p=allocatePoint(src->groups,src->count,FALSE);
    if(!p)return NULL;
    memcpy(p->values,src->values,sizeof(p->values));
    if(p->cores)memcpy(p->cores,src->cores,(threadCount+coreCount)*sizeof(float));
    if(p->drives)memcpy(p->drives,src->drives,src->count*sizeof(DiskReading));
    return p;
}
static void combine(float *avg,float *lo,float *hi,float b,float lower,float upper,double fraction){
    *lo=fminf(*lo,lower);*hi=fmaxf(*hi,upper);
    if(isfinite(b))*avg=isfinite(*avg)?*avg+(b-*avg)*fraction:b;
}
static BOOL mergePoint(PointSample *a,PointSample *b){
    if(b->gap||a->groups!=b->groups||a->count!=b->count||a->cadence!=b->cadence)return FALSE;
    for(int i=0;i<a->count;i++)if(a->drives[i].id!=b->drives[i].id)return FALSE;
    if(!a->low&&a->high)return FALSE; // Already a two-reading bucket.
    if(!a->low){
        PointSample *lo=cloneValues(a),*hi=cloneValues(a);
        if(!lo||!hi){disposePoint(lo);disposePoint(hi);return FALSE;}
        a->low=lo;a->high=hi;
    }
    PointSample *lo=b->low?b->low:b,*hi=b->high?b->high:b;
    double f=(double)b->weight/(a->weight+b->weight);
#define COMBINE_FIELD(member) combine(&a->member,&a->low->member,&a->high->member,b->member,lo->member,hi->member,f)
    for(int i=0;i<COUNT(a->values);i++)COMBINE_FIELD(values[i]);
    if(a->cores)for(int i=0;i<threadCount+coreCount;i++)COMBINE_FIELD(cores[i]);
    for(int i=0;i<a->count;i++){
        COMBINE_FIELD(drives[i].busy);COMBINE_FIELD(drives[i].read);
        COMBINE_FIELD(drives[i].write);COMBINE_FIELD(drives[i].queue);
    }
#undef COMBINE_FIELD
    a->weight+=b->weight;return TRUE;
}
// Two raw readings are smaller than three materialized summaries. Keep the
// pair intact in the final tier and calculate its displayed statistic on demand.
static BOOL canPair(PointSample *a,PointSample *b){
    if(a->weight!=1||b->weight!=1||a->cadence<500||b->gap||a->groups!=b->groups||
       a->count!=b->count||a->cadence!=b->cadence)return FALSE;
    for(int i=0;i<a->count;i++)if(a->drives[i].id!=b->drives[i].id)return FALSE;
    return TRUE;
}
static float pairValue(float x,float y){
    if(!isfinite(x))return y;
    if(!isfinite(y))return x;
    return rangeView==1?fminf(x,y):rangeView==2?fmaxf(x,y):.5*((double)x+y);
}
typedef struct {PointSample data;float cores[128];DiskReading disks[DISK_LIMIT];} DisplayScratch;
static PointSample *summarize(PointSample *s,DisplayScratch *scratch){
    if(!s->high)return s;
    if(s->low)return rangeView==1?s->low:rangeView==2?s->high:s;
    PointSample *t=&scratch->data,*b=s->high;
    *t=*s;
#define PAIR_FIELD(member) t->member=pairValue(s->member,b->member)
    for(int i=0;i<COUNT(t->values);i++)PAIR_FIELD(values[i]);
    if(s->cores){
        t->cores=scratch->cores;
        for(int i=0;i<threadCount+coreCount;i++)PAIR_FIELD(cores[i]);
    }
    t->drives=scratch->disks;
    for(int i=0;i<s->count;i++){
        t->drives[i].id=s->drives[i].id;
        PAIR_FIELD(drives[i].busy);PAIR_FIELD(drives[i].queue);
        PAIR_FIELD(drives[i].read);PAIR_FIELD(drives[i].write);
    }
#undef PAIR_FIELD
    return t;
}
static void ageTier(int from,double cutoff,int hz){
    Queue *src=tiers+from,*dst=src-1;
    while(src->n&&atIndex(src,0)->at<cutoff){
        PointSample *s=popFront(src);
        PointSample *tail=dst->n?atIndex(dst,dst->n-1):NULL;
        if(tail&&floor(tail->at*hz)==floor(s->at*hz)){
            if(from==1&&canPair(tail,s)){tail->weight=2;tail->high=s;samples--;continue;}
            if(mergePoint(tail,s)){disposePoint(s);samples--;continue;}
        }
        // Advance a full tier before admitting a new bucket.
        if(dst->n==dst->cap){
            if(from==2)ageTier(1,atIndex(dst,0)->at+.000001,1);
            else{disposePoint(popFront(dst));samples--;budgetReached=TRUE;}
        }
        dst->data[(dst->head+dst->n++)%dst->cap]=s;
    }
}
static void publishBatch(double now){
    historyRevision++;
    samples+=pending;pending=0;batchAt=now;
    while(samples&&now-point(0)->at>SPAN)discardFirst();
    if(adaptive){
        ageTier(2,now-300,2);
        ageTier(1,now-1800,1);
    }
}
static PointSample *pushPoint(double now){
    Queue *q=tiers+2;
    if(q->n==q->cap){budgetReached=TRUE;discardFirst();}
    PointSample *s=allocatePoint(mask,(mask&DISK_LOG)?diskCount:0,TRUE);
    if(!s)return NULL;
    s->at=now;GetLocalTime(&s->time);
    q->data[(q->head+q->n++)%q->cap]=s;
    pending++;historyReads++;
    return s;
}
static void emptyQueues(void){
    while(samples+pending)discardFirst();
    releaseSpare();
    for(int k=0;k<3;k++)tiers[k].head=0;
    historyRevision++;labelCount=0;memset(driveLabels,0,sizeof(driveLabels));
    budgetReached=FALSE;cursor=batchAt=0;detailPage=rangeView=0;
}
