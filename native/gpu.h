#pragma once
#include <dxgi.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <shlobj.h>
typedef struct {unsigned load,mem;} Util;
typedef struct {uint64_t total,free,used;} Video;
typedef int (*GetUint)(void*,unsigned*);
typedef int (*GetIndexed)(void*,unsigned,unsigned*);
typedef struct {
    BOOL tried; HMODULE dll; void *gpu; int (*shutdown)(void);
    int (*util)(void*,Util*);int (*memory)(void*,Video*);
    GetUint watts,fan; GetIndexed temp,clock;
    WCHAR name[128];double load,used,total,power,tempC,mhz,rpmPct;
} GpuData;
static GpuData nv;
// AMD Display Library ABI, dynamically bound to the installed x64 display driver.
typedef struct {
    int size,index;char id[256];int bus,device,function,vendor;
    char name[256],display[256];int present,exists;
    char path[256],extended[256],pnp[256];int osIndex;
} AdlAdapter;
typedef struct {int size;struct {int supported,value;} sensor[256];} AdlLog;
typedef struct {int size,clock,memClock,voltage,percent,level,speed,lanes,maxLanes,reserved;} AdlActivity;
typedef struct {int size,type,speed,flags;} AdlFan;
typedef struct {int size,milliC;} AdlTemp;
typedef struct {long long bytes;char type[256];long long bandwidth;} AdlMemory;
static struct {
    HMODULE dll;void *ctx;int index;double total;
    int (*destroy)(void*);
    int (*log)(void*,int,AdlLog*);
    int (*activity)(void*,int,AdlActivity*);
    int (*fan)(void*,int,int,AdlFan*);
    int (*temp)(void*,int,int,AdlTemp*);
    int (*power)(void*,int,int,int*);
    int (*usage)(void*,int,int*);
} adl;
static void *adlAlloc(int size){return size>0?malloc(size):NULL;}
static BOOL initRadeon(void){
    adl.dll=LoadLibraryExW(L"atiadlxx.dll",NULL,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!adl.dll)return FALSE;
    #define ADL(fn) (void*)GetProcAddress(adl.dll,"ADL2_" fn)
    int (*create)(void*(*)(int),int,void**)=ADL("Main_Control_Create");
    adl.destroy=ADL("Main_Control_Destroy");
    int (*count)(void*,int*)=ADL("Adapter_NumberOfAdapters_Get");
    int (*info)(void*,AdlAdapter*,int)=ADL("Adapter_AdapterInfo_Get");
    int (*memory)(void*,int,AdlMemory*)=ADL("Adapter_MemoryInfo_Get");
    if(!create||!adl.destroy||!count||!info||create(adlAlloc,1,&adl.ctx))return FALSE;
    int n=0;
    if(count(adl.ctx,&n)||n<1||n>256)return FALSE;
    AdlAdapter *list=calloc(n,sizeof(*list));
    if(!list)return FALSE;
    for(int i=0;i<n;i++)list[i].size=sizeof(*list);
    adl.index=-1;
    if(!info(adl.ctx,list,n*sizeof(*list)))for(int i=0;i<n;i++){
        AdlAdapter *a=list+i;
        if(!a->present||(a->vendor!=1002&&a->vendor!=0x1002))continue;
        AdlMemory m={0};
        double capacity=memory&&!memory(adl.ctx,a->index,&m)&&m.bytes>0?m.bytes/GIB:0;
        if(adl.index>=0&&capacity<=adl.total)continue;
        adl.index=a->index;adl.total=capacity;
        a->name[127]=0;
        MultiByteToWideChar(CP_ACP,0,a->name,-1,nv.name,128);
    }
    free(list);
    if(adl.index<0)return FALSE;
    adl.log=ADL("New_QueryPMLogData_Get");
    adl.activity=ADL("Overdrive5_CurrentActivity_Get");
    adl.fan=ADL("Overdrive5_FanSpeed_Get");
    adl.temp=ADL("Overdrive5_Temperature_Get");
    adl.power=ADL("Overdrive6_CurrentPower_Get");
    adl.usage=ADL("Adapter_DedicatedVRAMUsage_Get");
    #undef ADL
    return TRUE;
}
static double adlValue(const AdlLog *log,int field,int limit){
    int v=log->sensor[field].value;
    return log->sensor[field].supported&&v>=0&&v<=limit?v:NAN;
}
static void decodeRadeon(const AdlLog *log,GpuData *r){
    r->mhz=adlValue(log,1,10000);
    r->tempC=adlValue(log,8,150);
    r->rpmPct=adlValue(log,15,100);
    r->load=adlValue(log,19,100);
    r->power=adlValue(log,73,3000); // Board power, then ASIC power.
    if(!isfinite(r->power))r->power=adlValue(log,23,3000);
}
static void queryRadeon(BOOL gpu,BOOL memory,GpuData *r){
    void *ctx=adl.ctx;int i=adl.index,v;
    if(memory&&adl.total>0&&adl.usage&&!adl.usage(ctx,i,&v)&&v>=0){
        r->used=v/1024.;r->total=adl.total;
    }
    if(!gpu)return;
    AdlLog log={.size=sizeof(log)};
    if(adl.log&&!adl.log(ctx,i,&log))decodeRadeon(&log,r);
    AdlActivity a={.size=sizeof(a)};
    if((!isfinite(r->load)||!isfinite(r->mhz))&&adl.activity&&!adl.activity(ctx,i,&a)){
        if(!isfinite(r->load)&&a.percent>=0&&a.percent<=100)r->load=a.percent;
        if(!isfinite(r->mhz)&&a.clock>=0)r->mhz=a.clock/100.;
    }
    AdlTemp t={.size=sizeof(t)};
    if(!isfinite(r->tempC)&&adl.temp&&!adl.temp(ctx,i,0,&t)&&t.milliC>0&&t.milliC<=150000)r->tempC=t.milliC/1000.;
    AdlFan f={.size=sizeof(f),.type=1};
    if(!isfinite(r->rpmPct)&&adl.fan&&!adl.fan(ctx,i,0,&f)&&f.speed>=0&&f.speed<=100)r->rpmPct=f.speed;
    if(!isfinite(r->power)&&adl.power&&!adl.power(ctx,i,0,&v)&&v>=0)r->power=v/256.;
}

// Pay for Windows counters only when a requested driver reading is missing.
// Avoid combining different cards on systems with ambiguous adapter names.
static struct {
    BOOL tried;PDH_HQUERY query;PDH_HCOUNTER engine,memory;
    WCHAR key[64];double total,load,used,stamp;
    PDH_FMT_COUNTERVALUE_ITEM_W *items;DWORD bytes;
} fallback;
static BOOL radeon;
static void initCounters(void){
    fallback.tried=TRUE;
    fallback.load=fallback.used=NAN;
    IDXGIFactory1 *factory=NULL;
    if(FAILED(CreateDXGIFactory1(&IID_IDXGIFactory1,(void**)&factory)))return;
    UINT vendor=nv.gpu?0x10de:radeon?0x1002:0;
    DXGI_ADAPTER_DESC1 card={0};
    int candidates=0,matches=0;
    for(UINT i=0;;i++){
        IDXGIAdapter1 *a;DXGI_ADAPTER_DESC1 d;
        if(FAILED(IDXGIFactory1_EnumAdapters1(factory,i,&a)))break;
        HRESULT hr=IDXGIAdapter1_GetDesc1(a,&d);
        IDXGIAdapter1_Release(a);
        if(FAILED(hr)||(d.Flags&DXGI_ADAPTER_FLAG_SOFTWARE))continue;
        if(vendor?d.VendorId!=vendor:(d.VendorId!=0x10de&&d.VendorId!=0x1002))continue;
        candidates++;
        if(vendor&&!_wcsicmp(nv.name,d.Description)){matches++;card=d;}
        else if(!matches&&(!card.VendorId||d.DedicatedVideoMemory>card.DedicatedVideoMemory))card=d;
    }
    IDXGIFactory1_Release(factory);
    if(!candidates||(vendor&&candidates>1&&matches!=1))return;
    if(!vendor){wcsncpy(nv.name,card.Description,127);nv.name[127]=0;}
    fallback.total=card.DedicatedVideoMemory/GIB;
    swprintf(fallback.key,64,L"luid_0x%08x_0x%08x_phys_",(unsigned)card.AdapterLuid.HighPart,(unsigned)card.AdapterLuid.LowPart);
    if(PdhOpenQueryW(NULL,0,&fallback.query)!=ERROR_SUCCESS)return;
    PdhAddEnglishCounterW(fallback.query,L"\\GPU Engine(*)\\Utilization Percentage",0,&fallback.engine);
    PdhAddEnglishCounterW(fallback.query,L"\\GPU Adapter Memory(*)\\Dedicated Usage",0,&fallback.memory);
}
static double counterValue(PDH_HCOUNTER counter,BOOL engines){
    if(!counter)return NAN;
    DWORD size=fallback.bytes,n=0;
    PDH_STATUS status=PdhGetFormattedCounterArrayW(counter,PDH_FMT_DOUBLE,&size,&n,fallback.items);
    if((DWORD)status==PDH_MORE_DATA&&size&&size<16*MIB){
        void *items=realloc(fallback.items,size);
        if(!items)return NAN;
        fallback.items=items;fallback.bytes=size;
        status=PdhGetFormattedCounterArrayW(counter,PDH_FMT_DOUBLE,&size,&n,items);
    }
    if(status)return NAN;
    double sums[256]={0},value=0;BOOL found=FALSE;
    for(DWORD i=0;i<n;i++){
        PDH_FMT_COUNTERVALUE_ITEM_W *item=fallback.items+i;
        double v=item->FmtValue.doubleValue;
        if(item->FmtValue.CStatus>1||!isfinite(v)||v<0||!StrStrIW(item->szName,fallback.key))continue;
        if(engines){
            WCHAR *p=wcsstr(item->szName,L"_eng_");
            if(!p)continue;
            unsigned long id=wcstoul(p+5,NULL,10);
            if(id>=256)continue;
            sums[id]+=v;value=fmax(value,sums[id]);
        }else value+=v/GIB;
        found=TRUE;
    }
    return !found?NAN:engines?fmin(100,value):value;
}
static void windowsGpu(BOOL gpu,BOOL memory,GpuData *r){
    if(!fallback.tried)initCounters();
    if(!fallback.query)return;
    double now=seconds();
    if(!fallback.stamp||now-fallback.stamp>=.95){
        fallback.stamp=now;fallback.load=fallback.used=NAN;
        if(!PdhCollectQueryData(fallback.query)){
            fallback.load=counterValue(fallback.engine,TRUE);
            fallback.used=counterValue(fallback.memory,FALSE);
        }
    }
    if(gpu)r->load=fallback.load;
    if(memory&&fallback.total>0){r->used=fallback.used;r->total=fallback.total;}
}

static void initNvidia(void){
    HMODULE h=LoadLibraryExW(L"nvml.dll",NULL,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!h){
        WCHAR path[MAX_PATH];
        if(SUCCEEDED(SHGetFolderPathW(NULL,CSIDL_PROGRAM_FILES,NULL,0,path))&&
            PathAppendW(path,L"NVIDIA Corporation\\NVSMI\\nvml.dll"))
            h=LoadLibraryExW(path,NULL,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
    }
    if(!h)return;
    nv.dll=h;
    #define NV(name) (void*)GetProcAddress(h,"nvml" name)
    int (*init)(void)=NV("Init_v2");
    int (*get)(unsigned,void**)=NV("DeviceGetHandleByIndex_v2");
    int (*name)(void*,char*,unsigned)=NV("DeviceGetName");
    if(!init)init=NV("Init");
    int (*count)(unsigned*)=NV("DeviceGetCount_v2");
    if(!get||!count){get=NV("DeviceGetHandleByIndex");count=NV("DeviceGetCount");}
    if(!init||!get||init())return;
    nv.shutdown=NV("Shutdown");
    unsigned n=1;
    if(count&&count(&n))n=1;
    for(unsigned i=0;i<n&&i<256;i++){
        void *device=NULL;
        if(!get(i,&device)&&device){nv.gpu=device;break;}
    }
    if(!nv.gpu)return;
    wcscpy(nv.name,L"NVIDIA GPU");
    char buf[128]={0};
    if(name&&!name(nv.gpu,buf,128))MultiByteToWideChar(CP_UTF8,0,buf,-1,nv.name,128);
    nv.util=NV("DeviceGetUtilizationRates");nv.memory=NV("DeviceGetMemoryInfo");
    nv.watts=NV("DeviceGetPowerUsage");nv.temp=NV("DeviceGetTemperature");
    nv.clock=NV("DeviceGetClockInfo");nv.fan=NV("DeviceGetFanSpeed");
    #undef NV
}
static void queryNvidia(BOOL gpu,BOOL memory,GpuData *result){
    Util u; Video v; unsigned x;
    if(gpu&&nv.util&&!nv.util(nv.gpu,&u)&&u.load<=100)result->load=u.load;
    if(memory&&nv.memory&&!nv.memory(nv.gpu,&v)&&v.total&&v.used<=v.total){result->used=v.used/GIB;result->total=v.total/GIB;}
    if(!gpu)return;
    if(nv.watts&&!nv.watts(nv.gpu,&x))result->power=x/1000.;
    if(nv.temp&&!nv.temp(nv.gpu,0,&x))result->tempC=x;
    if(nv.clock&&!nv.clock(nv.gpu,0,&x))result->mhz=x;
    if(nv.fan&&!nv.fan(nv.gpu,&x))result->rpmPct=x;
}
static void queryGpu(BOOL gpu,BOOL memory,GpuData *result){
    result->load=result->used=result->total=result->power=result->tempC=result->mhz=result->rpmPct=NAN;
    if(!gpu&&!memory)return;
    if(!nv.tried){
        nv.tried=TRUE;
        wcscpy(nv.name,L"GPU sensors unavailable");
        initNvidia();
        if(!nv.gpu)radeon=initRadeon();
    }
    if(nv.gpu)queryNvidia(gpu,memory,result);
    else if(radeon)queryRadeon(gpu,memory,result);
    BOOL needLoad=gpu&&!isfinite(result->load),needMemory=memory&&!isfinite(result->used);
    if(needLoad||needMemory)windowsGpu(needLoad,needMemory,result);
}
static void releaseGpu(void){
    if(fallback.query)PdhCloseQuery(fallback.query);
    free(fallback.items);
    memset(&fallback,0,sizeof(fallback));
    if(adl.ctx&&adl.destroy)adl.destroy(adl.ctx);
    if(adl.dll)FreeLibrary(adl.dll);
    memset(&adl,0,sizeof(adl));radeon=FALSE;
    if(nv.shutdown)nv.shutdown();
    if(nv.dll)FreeLibrary(nv.dll);
    // Keep display values when minimized while paused.
    memset(&nv,0,offsetof(GpuData,name));
}
static void readGpu(void){queryGpu(TRUE,TRUE,&nv);}
