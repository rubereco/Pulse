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
static double busy(Times t,int id,Times *previous){
    Times p=previous[id];previous[id]=t;
    uint64_t elapsed=t.kernel+t.user-p.kernel-p.user, idle=t.idle-p.idle;
    return !p.kernel||!elapsed ? NAN : idle>=elapsed?0:100.0*(elapsed-idle)/elapsed;
}
static double cpuUsage(Times *previous){
    FILETIME i,k,u;
    if(!GetSystemTimes(&i,&k,&u))return NAN;
    return busy((Times){.idle=ticks(i),.kernel=ticks(k),.user=ticks(u)},64,previous);
}
static struct {int first,count;} cores[64];
static int coreCount,threadCount,logical[64],physicalCore[64];
static BOOL multipleGroups;
static WCHAR model[128]=L"CPU";
static void topology(void){
    multipleGroups=GetActiveProcessorGroupCount()>1;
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
            if(entries[i].ProcessorMask&(1ull<<j)){logical[pos++]=j;physicalCore[j]=coreCount;}
        cores[coreCount].count=pos-cores[coreCount].first;
        if(cores[coreCount].count)coreCount++;
    }
    if(pos!=threadCount)coreCount=0;
}
// The UI and sensor work run on this thread. Windows can move it between frames.
static const WCHAR *currentPlacement(void){
    static WCHAR location[64];
    PROCESSOR_NUMBER cpu;
    GetCurrentProcessorNumberEx(&cpu);
    if(multipleGroups)swprintf(location,COUNT(location),L"Group %u · Thread %u",(unsigned)cpu.Group,(unsigned)cpu.Number);
    else if(coreCount&&cpu.Number<threadCount)
        swprintf(location,COUNT(location),L"Core %d · Thread %u",physicalCore[cpu.Number],(unsigned)cpu.Number);
    else swprintf(location,COUNT(location),L"Thread %u",(unsigned)cpu.Number);
    return location;
}
// Signed PawnIO AMD Family 17 module, fixed read-only requests.
static HANDLE sensor=INVALID_HANDLE_VALUE;
typedef enum {SENSOR_UNSUPPORTED,SENSOR_MISSING,SENSOR_DENIED,SENSOR_ERROR,SENSOR_READY} SensorState;
static SensorState sensorState;
static const WCHAR *sensorStatus=L"Unsupported CPU";
static double energyUnit;
typedef struct {DWORD energy; double at;} Energy;
static Energy counters[65];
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
#include <cpuid.h>
static unsigned amdFamily(unsigned ebx,unsigned edx,unsigned ecx,unsigned signature){
    if(ebx!=0x68747541||edx!=0x69746e65||ecx!=0x444d4163)return 0;
    unsigned base=(signature>>8)&15;
    return base==15?base+((signature>>20)&255):base;
}
static double thermalOffset(unsigned family,const WCHAR *brand){
    if(family!=0x17)return 0;
    if(wcsstr(brand,L"Ryzen 5 1600X")||wcsstr(brand,L"Ryzen 7 1700X")||wcsstr(brand,L"Ryzen 7 1800X"))return 20;
    if(wcsstr(brand,L"Ryzen 7 2700X"))return 10;
    if(wcsstr(brand,L"Threadripper 19")||wcsstr(brand,L"Threadripper 29"))return 27;
    return 0;
}
static double tctlOffset;
static void openSensor(void){
    unsigned maxLeaf,b,c,d,signature,x,y,z;
    __cpuid(0,maxLeaf,b,c,d);
    if(!maxLeaf)return;
    __cpuid(1,signature,x,y,z);
    unsigned family=amdFamily(b,d,c,signature);
    if(family!=0x17&&family!=0x19&&family!=0x1a)return;
    tctlOffset=thermalOffset(family,model);
    sensor=CreateFileW(L"\\\\?\\GLOBALROOT\\Device\\PawnIO",3,3,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    if(sensor==INVALID_HANDLE_VALUE){
        DWORD error=GetLastError();
        sensorState=error==ERROR_ACCESS_DENIED?SENSOR_DENIED:
            error==ERROR_FILE_NOT_FOUND||error==ERROR_PATH_NOT_FOUND?SENSOR_MISSING:SENSOR_ERROR;
        sensorStatus=sensorState==SENSOR_DENIED?L"Restart Pulse as administrator":L"PawnIO driver unavailable";return;
    }
    HRSRC res=FindResourceW(NULL,MAKEINTRESOURCEW(101),RT_RCDATA);
    DWORD n,unit;
    if(!res||!DeviceIoControl(sensor,(41394u<<16)|(0x821<<2),LockResource(LoadResource(NULL,res)),
        SizeofResource(NULL,res),NULL,0,&n,NULL)){
        CloseHandle(sensor);sensor=INVALID_HANDLE_VALUE;sensorState=SENSOR_ERROR;sensorStatus=L"Sensor module unavailable";return;
    }
    sensorState=SENSOR_READY;sensorStatus=L"CPU package";
    if(readSensor(UNIT,&unit))energyUnit=1.0/(1u<<((unit>>8)&31));
}
static double temperature(void){
    DWORD raw;
    if(!readSensor(TEMP,&raw))return NAN;
    double t=(raw>>21)*0.125-((raw&0x80000)||(raw&0x30000)==0x30000?49:0);
    t-=tctlOffset;
    return t>0&&t<125?t:NAN;
}
static double power(int i,double now,Energy *energy){
    DWORD val;
    if(!energyUnit||!readSensor(i==64?PACKAGE:CORE,&val))return NAN;
    double elapsed=now-energy[i].at;
    DWORD diff=val-energy[i].energy;
    BOOL valid=energy[i].at>0&&elapsed>=0.25&&elapsed<=90;
    energy[i].at=now;energy[i].energy=val;
    if(!valid)return NAN;
    double watts=diff*energyUnit/elapsed;
    return watts<1000?watts:NAN;
}
static double coreWatts[64];
static void sampleCores(double *loads,double now,BOOL hardware,Times *previous,Energy *energy,double *values){
    Times times[64];ULONG n;
    BOOL ok=NtQuerySystemInformation(8,times,sizeof(times),&n)==0 && n==threadCount*sizeof(Times);
    for(int j=0;j<threadCount && j<64;j++)loads[j]=ok?busy(times[j],j,previous):NAN;
    if(!hardware)return;
    for(int i=0;i<coreCount;i++){
        values[i]=NAN;
        if(!energyUnit)continue;
        DWORD_PTR prev=SetThreadAffinityMask(GetCurrentThread(),1ull<<logical[cores[i].first]);
        if(prev){values[i]=power(i,now,energy);SetThreadAffinityMask(GetCurrentThread(),prev);}
    }
}
#include "gpu.h"
typedef struct {double total,available,standby,free,modified,active,commit,limit,rate,low;} MemoryData;
static MemoryData ram;
static DWORD previousPages;
static double pageTime;
static void queryMemory(double now,MemoryData *out,DWORD *last,double *stamp){
    PERFORMANCE_INFORMATION p;
    out->total=out->available=out->standby=out->free=out->modified=out->active=out->commit=out->limit=out->rate=NAN;
    if(!GetPerformanceInfo(&p,sizeof(p))||!p.PhysicalTotal)return;
    double unit=p.PageSize/GIB;
    out->total=p.PhysicalTotal*unit;out->available=p.PhysicalAvailable*unit;
    out->commit=p.CommitTotal*unit;out->limit=p.CommitLimit*unit;
    // SYSTEM_MEMORY_LIST_INFORMATION, including all eight standby priorities.
    uint64_t list[22]; ULONG n;
    if(!NtQuerySystemInformation(80,list,sizeof(list),&n)&&n>=104){
        double standby=0;
        for(int i=5;i<=12;i++)standby+=list[i]*unit;
        double freePages=(list[0]+list[1])*unit,modified=(list[2]+list[3])*unit;
        if(standby+freePages+modified<=out->total){
            out->free=freePages;out->modified=modified;out->standby=standby;
            out->available=standby+freePages;out->active=out->total-out->available-modified;
        }
    }
    DWORD perf[128]; // SYSTEM_PERFORMANCE_INFORMATION.PageReadCount
    if(!NtQuerySystemInformation(2,perf,sizeof(perf),&n)&&n>=84){
        if((*stamp)&&now>(*stamp))out->rate=(perf[20]-(*last))/(now-(*stamp));
        (*last)=perf[20];(*stamp)=now;
    }else (*stamp)=0;
}
static void memoryDetails(double now){queryMemory(now,&ram,&previousPages,&pageTime);}
static double ownCpu=NAN,ownThread=NAN,ownRam,impactTime;
static uint64_t ownTicks,threadTicks;
static void measureSelf(double now){
    PROCESS_MEMORY_COUNTERS mem;
    if(GetProcessMemoryInfo(GetCurrentProcess(),&mem,sizeof(mem)))ownRam=mem.WorkingSetSize/MIB;
    if(impactTime && now-impactTime<5)return;
    FILETIME start,end,k,u;
    if(!GetProcessTimes(GetCurrentProcess(),&start,&end,&k,&u))return;
    uint64_t t=ticks(k)+ticks(u);
    if(!GetThreadTimes(GetCurrentThread(),&start,&end,&k,&u))return;
    uint64_t main=ticks(k)+ticks(u);
    if(impactTime){
        ownCpu=(t-ownTicks)/1e5/(now-impactTime)/threadCount;
        ownThread=(main-threadTicks)/1e5/(now-impactTime);
    }
    threadTicks=main;
    ownTicks=t;impactTime=now;
}
