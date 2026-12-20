using System;
using System.Collections.Generic;
using System.Diagnostics;

using System.Runtime.InteropServices;
using System.Text;
using Microsoft.Win32;

class Sensors {
    [DllImport("kernel32")] static extern bool GetSystemTimes(out long idle,out long kernel,out long user);
    [StructLayout(LayoutKind.Sequential)]
    struct Memory { public uint Size,Load; public ulong Total,Free,Page,FreePage,Virtual,FreeVirtual,Extended; }
    [DllImport("kernel32")] static extern bool GlobalMemoryStatusEx(ref Memory m);
    public string CpuName = ((string)Registry.GetValue(@"HKEY_LOCAL_MACHINE\HARDWARE\DESCRIPTION\System\CentralProcessor\0","ProcessorNameString","CPU")).Trim();
    public string GpuName="NVIDIA sensor unavailable";
    public double Cpu=double.NaN, Ram, RamMax, Gpu, GTemp, GWatts, Vram, VramMax, Clock, Fan;
    public const double GB=1073741824d;
    long idle,total;
    IntPtr gpu;
    const string NV=@"C:\Windows\System32\nvml.dll";
    [DllImport(NV)] static extern int nvmlInit_v2();
    [DllImport(NV)] static extern int nvmlShutdown();
    [DllImport(NV)] static extern int nvmlDeviceGetHandleByIndex_v2(uint i,out IntPtr d);
    [DllImport(NV)] static extern int nvmlDeviceGetName(IntPtr d,StringBuilder b,uint n);
    struct Use {public uint Load,Memory;}
    struct Video {public ulong Total,Free,Used;}
    [DllImport(NV)] static extern int nvmlDeviceGetUtilizationRates(IntPtr d,out Use u);
    [DllImport(NV)] static extern int nvmlDeviceGetMemoryInfo(IntPtr d,out Video v);
    [DllImport(NV)] static extern int nvmlDeviceGetTemperature(IntPtr d,uint i,out uint t);
    [DllImport(NV)] static extern int nvmlDeviceGetPowerUsage(IntPtr d,out uint w);
    [DllImport(NV)] static extern int nvmlDeviceGetClockInfo(IntPtr d,uint i,out uint c);
    [DllImport(NV)] static extern int nvmlDeviceGetFanSpeed(IntPtr d,out uint f);
    bool initialized;
    public Sensors(){
        try{
            initialized=nvmlInit_v2()==0;
            if(initialized && nvmlDeviceGetHandleByIndex_v2(0,out gpu)==0){
                var b=new StringBuilder(128);
                if(nvmlDeviceGetName(gpu,b,128)==0) GpuName=b.ToString();
            }else gpu=IntPtr.Zero;
        }catch(DllNotFoundException){}catch(EntryPointNotFoundException){}
    }
    public void Close(){if(initialized)nvmlShutdown();}
    public void Read(){
        long a,b,c;
        Cpu=Gpu=GTemp=GWatts=Vram=VramMax=Clock=Fan=double.NaN;
        if(GetSystemTimes(out a,out b,out c)){
            long dt=b+c-total;
            if(total>0 && dt>0)Cpu=Math.Max(0,Math.Min(100,100d*(dt-a+idle)/dt));
            idle=a;total=b+c;
        }
        Memory m=new Memory{Size=64};
        if(GlobalMemoryStatusEx(ref m)){Ram=(m.Total-m.Free)/GB; RamMax=m.Total/GB;}
        if(gpu!=IntPtr.Zero){
            uint n;Use u;Video v;
            if(nvmlDeviceGetUtilizationRates(gpu,out u)==0)Gpu=u.Load;
            if(nvmlDeviceGetTemperature(gpu,0,out n)==0)GTemp=n;
            if(nvmlDeviceGetPowerUsage(gpu,out n)==0)GWatts=n/1000d;
            if(nvmlDeviceGetMemoryInfo(gpu,out v)==0){Vram=v.Used/GB;VramMax=v.Total/GB;}
            if(nvmlDeviceGetClockInfo(gpu,0,out n)==0)Clock=n;
            if(nvmlDeviceGetFanSpeed(gpu,out n)==0)Fan=n;
        }
    }
}

class TaskRow {
    public string Name;
    public int Id,Threads;
    public long Start,Time,Bytes,Io;
    public double Cpu=-1,Rate=-1;
    public double RamPercent(double totalGiB){return totalGiB>0 ? Bytes*100d/(totalGiB*Sensors.GB) : double.NaN;}
}
class Tasks : IDisposable {
    [DllImport("ntdll")] static extern int NtQuerySystemInformation(int type,IntPtr data,int size,out int needed);
    int capacity=1024*1024;
    IntPtr data=IntPtr.Zero;
    Dictionary<int,TaskRow> last=new Dictionary<int,TaskRow>();
    long tick;
    public void Dispose(){if(data!=IntPtr.Zero)Marshal.FreeHGlobal(data); data=IntPtr.Zero;last.Clear();}
    public List<TaskRow> Read(){
        int needed;
        while(true){
            if(data==IntPtr.Zero)data=Marshal.AllocHGlobal(capacity);
            int status=NtQuerySystemInformation(5,data,capacity,out needed);
            if(status==0)break;
            if(status!=unchecked((int)0xc0000004)||capacity>=67108864)throw new InvalidOperationException("Windows process query failed");
            Dispose();capacity=Math.Max(needed+65536,capacity*2);
        }
        long now=Stopwatch.GetTimestamp();
        double seconds=(now-tick)/(double)Stopwatch.Frequency;
        tick=now;
        var rows=new Dictionary<int,TaskRow>();
        // x64 SYSTEM_PROCESS_INFORMATION, one snapshot including all process counters.
        for(int off=0;off+256<=needed;){
            IntPtr p=IntPtr.Add(data,off);
            int id=Marshal.ReadInt32(p,80);
            if(id!=0){
                TaskRow r=new TaskRow{Id=id,Threads=Marshal.ReadInt32(p,4),Start=Marshal.ReadInt64(p,32),
                    Time=Marshal.ReadInt64(p,40)+Marshal.ReadInt64(p,48),Bytes=Marshal.ReadInt64(p,144),
                    Io=Marshal.ReadInt64(p,232)+Marshal.ReadInt64(p,240)};
                TaskRow prev;
                if(last.TryGetValue(id,out prev)&&prev.Start==r.Start && seconds>0){
                    r.Name=prev.Name;
                    r.Cpu=Math.Max(0,Math.Min(100,(r.Time-prev.Time)/1e5/seconds/Environment.ProcessorCount));
                    r.Rate=Math.Max(0,(r.Io-prev.Io)/seconds/1048576);
                }else r.Name=Marshal.PtrToStringUni(Marshal.ReadIntPtr(p,64),Marshal.ReadInt16(p,56)/2)??"System";
                rows[id]=r;
            }
            int next=Marshal.ReadInt32(p);
            if(next<256)break;
            off+=next;
        }
        last=rows;
        return new List<TaskRow>(rows.Values);
    }
}


// Single processor group, x64 Windows. Read topology once and times only on request.
class CoreMonitor {
    [DllImport("kernel32")] static extern bool GetLogicalProcessorInformation([Out] byte[] records,ref int length);
    [StructLayout(LayoutKind.Sequential)]
    struct Times { public long Idle,Kernel,User,Dpc,Interrupt; public uint Interrupts; }
    [DllImport("ntdll")] static extern int NtQuerySystemInformation(int type,[Out] Times[] data,int size,out int needed);
    public readonly List<int[]> Cores=new List<int[]>();
    public readonly int Count=Environment.ProcessorCount;
    public readonly List<double[]> History=new List<double[]>();
    Times[] previous,current;
    bool ready;
    public CoreMonitor(){
        int length=0;
        GetLogicalProcessorInformation(null,ref length);
        if(length<=0||Count>64)return;
        byte[] records=new byte[length];
        if(!GetLogicalProcessorInformation(records,ref length))return;
        int found=0;
        for(int i=0;i+32<=length;i+=32){
            if(BitConverter.ToInt32(records,i+8)!=0)continue;
            ulong mask=BitConverter.ToUInt64(records,i);
            var ids=new List<int>();
            for(int j=0;j<Count;j++)if((mask&(1UL<<j))!=0)ids.Add(j);
            if(ids.Count>0)Cores.Add(ids.ToArray());
            found+=ids.Count;
        }
        if(found!=Count){Cores.Clear();return;}
        previous=new Times[Count];current=new Times[Count];
    }
    public void Reset(){ready=false;History.Clear();}
    public void Read(double now){
        int n;
        if(current==null || NtQuerySystemInformation(8,current,Count*48,out n)!=0 || n!=Count*48){Reset();return;}
        if(ready){
            var loads=new double[Count+1];loads[0]=now;
            for(int i=0;i<Count;i++){
                Times a=current[i],b=previous[i];
                long total=a.Kernel-b.Kernel+a.User-b.User;
                loads[i+1]=total>0?Math.Min(100,Math.Max(0,100d*(total-a.Idle+b.Idle)/total)):double.NaN;
            }
            History.Add(loads);
            History.RemoveAll(row=>now-row[0]>60);
        }
        Times[] tmp=previous;previous=current;current=tmp;ready=true;
    }
}

class RamMonitor {
    [StructLayout(LayoutKind.Sequential)]
    struct Performance {
        public uint Size;
        public ulong Commit,Limit,Peak,Total,Available,Cache,Kernel,Paged,Nonpaged,PageSize;
        public uint Handles,Processes,Threads;
    }
    [DllImport("psapi.dll")] static extern bool GetPerformanceInfo(out Performance data,int size);
    [DllImport("ntdll")] static extern int NtQuerySystemInformation(int type,[Out] byte[] buffer,int length,out int returned);
    readonly byte[] lists=new byte[176], perf=new byte[512];
    public readonly List<double[]> History=new List<double[]>();
    public double Total,Available,Standby,Free,Modified,Active,Commit,Limit,PagesIn,MinAvailable;
    public double Cached {get{return Standby+Modified;}}
    double lastTime;
    uint lastPages;
    public RamMonitor(){Reset();}
    public void Reset(){
        History.Clear();lastTime=double.NaN;
        Total=Available=Standby=Free=Modified=Active=Commit=Limit=PagesIn=MinAvailable=double.NaN;
    }
    ulong Pages(int slot){return BitConverter.ToUInt64(lists,slot*8);}
    public void Read(double now){
        Performance p;
        if(!GetPerformanceInfo(out p,Marshal.SizeOf(typeof(Performance)))||p.Total==0||p.PageSize==0){Reset();return;}
        double unit=p.PageSize/Sensors.GB;
        Total=p.Total*unit;Available=p.Available*unit;
        Commit=p.Commit*unit;Limit=p.Limit*unit;
        Standby=Free=Modified=Active=PagesIn=double.NaN;
        int n;
        // x64 SYSTEM_MEMORY_LIST_INFORMATION. Standby spans all eight priorities.
        if(NtQuerySystemInformation(80,lists,lists.Length,out n)==0 && n>=104){
            double standby=0;
            for(int i=5;i<=12;i++)standby+=Pages(i)*unit;
            double free=(Pages(0)+Pages(1))*unit,modified=(Pages(2)+Pages(3))*unit;
            if(standby+free+modified<=Total){
                Free=free;Standby=standby;Modified=modified;
                Available=Free+Standby;Active=Total-Available-Modified;
            }
        }
        // SYSTEM_PERFORMANCE_INFORMATION.PageReadCount counts pages, not I/O requests.
        if(NtQuerySystemInformation(2,perf,perf.Length,out n)==0 && n>=84){
            uint pages=BitConverter.ToUInt32(perf,80);
            if(now>lastTime)PagesIn=unchecked(pages-lastPages)/(now-lastTime);
            lastTime=now;lastPages=pages;
        }else lastTime=double.NaN;
        History.Add(new[]{now,100*Available/Total,100*Cached/Total});
        History.RemoveAll(row=>now-row[0]>60);
        MinAvailable=Available;
        foreach(var row in History)MinAvailable=Math.Min(MinAvailable,row[1]*Total/100);
    }
}
