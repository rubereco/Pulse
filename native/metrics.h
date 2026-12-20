// Pulse telemetry. All state belongs to the window thread.
#pragma once
#include <psapi.h>
#include <stdint.h>
#include <math.h>
#define MIB 1048576.0
#define GIB 1073741824.0
#define COUNT(a) (int)(sizeof(a)/sizeof((a)[0]))
NTSYSAPI LONG NTAPI NtQuerySystemInformation(ULONG,void*,ULONG,ULONG*);
static double seconds(void){
    static LARGE_INTEGER freq;
    LARGE_INTEGER t;
    if(!freq.QuadPart) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart/freq.QuadPart;
}
static uint64_t ticks(FILETIME t){return ((uint64_t)t.dwHighDateTime<<32)|t.dwLowDateTime;}
typedef struct {uint64_t idle,kernel,user,dpc,interrupt; DWORD count,padding;} Times;
static Times prior[65];
static double busy(Times t,int id){
    Times p=prior[id]; prior[id]=t;
    uint64_t elapsed=t.kernel+t.user-p.kernel-p.user, idle=t.idle-p.idle;
    return !p.kernel||!elapsed ? NAN : idle>=elapsed?0:100.0*(elapsed-idle)/elapsed;
}
static double cpuUsage(void){
    FILETIME i,k,u;
    if(!GetSystemTimes(&i,&k,&u))return NAN;
    return busy((Times){.idle=ticks(i),.kernel=ticks(k),.user=ticks(u)},64);
}
static struct {int first,count;} cores[64];
static int coreCount,threadCount,logical[64];
static WCHAR model[128]=L"CPU";
static void topology(void){
    SYSTEM_INFO info; GetSystemInfo(&info); threadCount=info.dwNumberOfProcessors;
    DWORD size=sizeof(model);
    RegGetValueW(HKEY_LOCAL_MACHINE,L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",L"ProcessorNameString",RRF_RT_REG_SZ,NULL,model,&size);
    int end=lstrlenW(model);while(end && model[end-1]==' ')model[--end]=0;
    SYSTEM_LOGICAL_PROCESSOR_INFORMATION entries[512];
    size=sizeof(entries);
    if(!GetLogicalProcessorInformation(entries,&size)||threadCount>64)return;
    int pos=0;
    for(unsigned i=0;i<size/sizeof(*entries);i++){
        if(entries[i].Relationship!=RelationProcessorCore)continue;
        if(coreCount>=64){coreCount=0;return;}
        cores[coreCount].first=pos;
        for(int j=0;j<threadCount && pos<64;j++)
            if(entries[i].ProcessorMask&(1ull<<j))logical[pos++]=j;
        cores[coreCount].count=pos-cores[coreCount].first;
        if(cores[coreCount].count)coreCount++;
    }
    if(pos!=threadCount)coreCount=0;
}
// Signed PawnIO AMD Family 17 module, fixed read-only requests.
static HANDLE sensor=INVALID_HANDLE_VALUE;
static const WCHAR *sensorStatus=L"Unsupported CPU";
static double energyUnit;
static struct {DWORD energy; double at;} counters[65];
typedef enum {UNIT,PACKAGE,CORE,TEMP} Reading;
static BOOL readSensor(Reading id,DWORD *value){
    static const struct {char fn[32];uint64_t address;} requests[]={
        {"ioctl_read_msr",0xC0010299},{"ioctl_read_msr",0xC001029B},
        {"ioctl_read_msr",0xC001029A},{"ioctl_read_smn",0x59800}
    };
    uint64_t raw=0;DWORD n;
    if(sensor==INVALID_HANDLE_VALUE || !DeviceIoControl(sensor,(41394u<<16)|(0x841<<2),
        (void*)&requests[id],sizeof(requests[0]),&raw,sizeof(raw),&n,NULL)||n!=8)return FALSE;
    *value=(DWORD)raw;return TRUE;
}
static void openSensor(void){
    if(!wcsstr(model,L"AMD Ryzen "))return;
    const WCHAR *allowed[]={L" 3500",L" 3600",L" 3700",L" 3800",L" 3900",L" 3950"};
    int i=0;while(i<COUNT(allowed)&&!wcsstr(model,allowed[i]))i++;
    if(i==COUNT(allowed))return;
    sensor=CreateFileW(L"\\\\?\\GLOBALROOT\\Device\\PawnIO",3,3,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    if(sensor==INVALID_HANDLE_VALUE){
        sensorStatus=GetLastError()==ERROR_ACCESS_DENIED?L"Restart Pulse as administrator":L"PawnIO driver unavailable";return;
    }
    HRSRC res=FindResourceW(NULL,MAKEINTRESOURCEW(101),RT_RCDATA);
    DWORD n,unit;
    if(!res||!DeviceIoControl(sensor,(41394u<<16)|(0x821<<2),LockResource(LoadResource(NULL,res)),
        SizeofResource(NULL,res),NULL,0,&n,NULL)){
        CloseHandle(sensor);sensor=INVALID_HANDLE_VALUE;sensorStatus=L"Sensor module unavailable";return;
    }
    sensorStatus=L"CPU package";
    if(readSensor(UNIT,&unit))energyUnit=1.0/(1u<<((unit>>8)&31));
}
static double temperature(void){
    DWORD raw;
    if(!readSensor(TEMP,&raw))return NAN;
    double t=(raw>>21)*0.125-((raw&0x80000)||(raw&0x30000)==0x30000?49:0);
    return t>0&&t<125?t:NAN;
}
static double power(int i,double now){
    DWORD val;
    if(!energyUnit||!readSensor(i==64?PACKAGE:CORE,&val))return NAN;
    double elapsed=now-counters[i].at;
    DWORD diff=val-counters[i].energy;
    BOOL valid=counters[i].at>0&&elapsed>=0.25&&elapsed<=90;
    counters[i].at=now;counters[i].energy=val;
    if(!valid)return NAN;
    double watts=diff*energyUnit/elapsed;
    return watts<1000?watts:NAN;
}
static double coreWatts[64];
static void sampleCores(double *loads,double now,BOOL hardware){
    Times times[64];ULONG n;
    BOOL ok=NtQuerySystemInformation(8,times,sizeof(times),&n)==0 && n==threadCount*sizeof(Times);
    for(int j=0;j<threadCount && j<64;j++)loads[j]=ok?busy(times[j],j):NAN;
    if(!hardware)return;
    for(int i=0;i<coreCount;i++){
        coreWatts[i]=NAN;
        if(!energyUnit)continue;
        DWORD_PTR prev=SetThreadAffinityMask(GetCurrentThread(),1ull<<logical[cores[i].first]);
        if(prev){coreWatts[i]=power(i,now);SetThreadAffinityMask(GetCurrentThread(),prev);}
    }
}
// Bind NVML only when the overview is first requested.
typedef struct {unsigned load,mem;} Util;
typedef struct {uint64_t total,free,used;} Video;
typedef int (*GetUint)(void*,unsigned*);
typedef int (*GetIndexed)(void*,unsigned,unsigned*);
static struct {
    BOOL tried; HMODULE dll; void *gpu; int (*shutdown)(void);
    int (*util)(void*,Util*);int (*memory)(void*,Video*);
    GetUint watts,fan; GetIndexed temp,clock;
    WCHAR name[128];double load,used,total,power,tempC,mhz,rpmPct;
} nv;
static void initGpu(void){
    nv.tried=TRUE;
    wcscpy(nv.name,L"NVIDIA sensor unavailable");
    HMODULE h=LoadLibraryExW(L"nvml.dll",NULL,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!h)return;
    nv.dll=h;
    #define NV(name) (void*)GetProcAddress(h,"nvml" name)
    int (*init)(void)=NV("Init_v2");
    int (*get)(unsigned,void**)=NV("DeviceGetHandleByIndex_v2");
    int (*name)(void*,char*,unsigned)=NV("DeviceGetName");
    if(!init||!get||init())return;
    nv.shutdown=NV("Shutdown");
    if(get(0,&nv.gpu)){nv.gpu=NULL;return;}
    char buf[128]={0};
    if(name&&!name(nv.gpu,buf,128))MultiByteToWideChar(CP_UTF8,0,buf,-1,nv.name,128);
    nv.util=NV("DeviceGetUtilizationRates");nv.memory=NV("DeviceGetMemoryInfo");
    nv.watts=NV("DeviceGetPowerUsage");nv.temp=NV("DeviceGetTemperature");
    nv.clock=NV("DeviceGetClockInfo");nv.fan=NV("DeviceGetFanSpeed");
    #undef NV
}
static void readGpu(void){
    if(!nv.tried)initGpu();
    nv.load=nv.used=nv.total=nv.power=nv.tempC=nv.mhz=nv.rpmPct=NAN;
    if(!nv.gpu)return;
    Util u; Video v; unsigned x;
    if(nv.util&&!nv.util(nv.gpu,&u))nv.load=u.load;
    if(nv.memory&&!nv.memory(nv.gpu,&v)&&v.total){nv.used=v.used/GIB;nv.total=v.total/GIB;}
    if(nv.watts&&!nv.watts(nv.gpu,&x))nv.power=x/1000.;
    if(nv.temp&&!nv.temp(nv.gpu,0,&x))nv.tempC=x;
    if(nv.clock&&!nv.clock(nv.gpu,0,&x))nv.mhz=x;
    if(nv.fan&&!nv.fan(nv.gpu,&x))nv.rpmPct=x;
}
static struct {double total,available,standby,free,modified,active,commit,limit,rate,low;} ram;
static DWORD previousPages;
static double pageTime;
static void memoryDetails(double now){
    PERFORMANCE_INFORMATION p;
    ram.total=ram.available=ram.standby=ram.free=ram.modified=ram.active=ram.commit=ram.limit=ram.rate=NAN;
    if(!GetPerformanceInfo(&p,sizeof(p))||!p.PhysicalTotal)return;
    double unit=p.PageSize/GIB;
    ram.total=p.PhysicalTotal*unit;ram.available=p.PhysicalAvailable*unit;
    ram.commit=p.CommitTotal*unit;ram.limit=p.CommitLimit*unit;
    // SYSTEM_MEMORY_LIST_INFORMATION, including all eight standby priorities.
    uint64_t list[22]; ULONG n;
    if(!NtQuerySystemInformation(80,list,sizeof(list),&n)&&n>=104){
        double standby=0;
        for(int i=5;i<=12;i++)standby+=list[i]*unit;
        double freePages=(list[0]+list[1])*unit,modified=(list[2]+list[3])*unit;
        if(standby+freePages+modified<=ram.total){
            ram.free=freePages;ram.modified=modified;ram.standby=standby;
            ram.available=standby+freePages;ram.active=ram.total-ram.available-modified;
        }
    }
    DWORD perf[128]; // SYSTEM_PERFORMANCE_INFORMATION.PageReadCount
    if(!NtQuerySystemInformation(2,perf,sizeof(perf),&n)&&n>=84){
        if(pageTime&&now>pageTime)ram.rate=(perf[20]-previousPages)/(now-pageTime);
        previousPages=perf[20];pageTime=now;
    }else pageTime=0;
}
static double ownCpu=NAN,ownRam,impactTime;
static uint64_t ownTicks;
static void measureSelf(double now){
    PROCESS_MEMORY_COUNTERS mem;
    if(GetProcessMemoryInfo(GetCurrentProcess(),&mem,sizeof(mem)))ownRam=mem.WorkingSetSize/MIB;
    if(impactTime && now-impactTime<5)return;
    FILETIME start,end,k,u;
    if(!GetProcessTimes(GetCurrentProcess(),&start,&end,&k,&u))return;
    uint64_t t=ticks(k)+ticks(u);
    if(impactTime)ownCpu=(t-ownTicks)/1e5/(now-impactTime)/threadCount;
    ownTicks=t;impactTime=now;
}

static void releaseGpu(void){
    if(nv.shutdown)nv.shutdown();
    if(nv.dll)FreeLibrary(nv.dll);
    // Keep the last display values when minimized while paused.
    nv.dll=NULL;nv.shutdown=NULL;nv.gpu=NULL;nv.tried=FALSE;
}



