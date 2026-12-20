using System;
using System.IO;
using System.Text;
using System.Diagnostics;
using System.Runtime.InteropServices;
using Microsoft.Win32.SafeHandles;

// Read-only telemetry for Matisse. Only the embedded signed module and these
// four fixed sensor requests are used. No caller-supplied driver commands.
sealed class Ryzen : IDisposable {
    [DllImport("kernel32",CharSet=CharSet.Unicode,SetLastError=true)]
    static extern SafeFileHandle CreateFile(string path,uint access,uint share,IntPtr security,uint mode,uint flags,IntPtr template);
    [DllImport("kernel32",SetLastError=true)]
    static extern bool DeviceIoControl(SafeFileHandle h,uint code,byte[] input,int size,[Out] byte[] output,int length,out int returned,IntPtr overlapped);
    [DllImport("kernel32")] static extern IntPtr GetCurrentThread();
    [DllImport("kernel32")] static extern UIntPtr SetThreadAffinityMask(IntPtr thread,UIntPtr mask);
    const uint Device=41394u<<16;
    static byte[] Request(string name,uint sensor){
        byte[] bytes=new byte[40];
        Encoding.ASCII.GetBytes(name).CopyTo(bytes,0);
        BitConverter.GetBytes(sensor).CopyTo(bytes,32);
        return bytes;
    }
    readonly byte[] units=Request("ioctl_read_msr",0xC0010299),package=Request("ioctl_read_msr",0xC001029B),
        core=Request("ioctl_read_msr",0xC001029A),thermal=Request("ioctl_read_smn",0x59800),output=new byte[8];
    SafeFileHandle device;
    readonly CoreMonitor topology;
    readonly uint[] prior;
    readonly double[] times;
    double joules;
    public readonly double[] Power;
    public double Temperature=double.NaN,Watts=double.NaN;
    public string Status="Unsupported CPU";
    public Ryzen(string model,CoreMonitor map){
        topology=map;
        Power=new double[map.Cores.Count];prior=new uint[Power.Length+1];times=new double[prior.Length];
        Reset();
        if(!System.Text.RegularExpressions.Regex.IsMatch(model,@"AMD Ryzen [3579] (3500|3600|3700|3800|3900|3950)"))return;
        device=CreateFile(@"\\?\GLOBALROOT\Device\PawnIO",3,3,IntPtr.Zero,3,128,IntPtr.Zero);
        if(device.IsInvalid){Status=Marshal.GetLastWin32Error()==5?"Restart Pulse as administrator":"PawnIO driver unavailable";return;}
        using(Stream stream=typeof(Ryzen).Assembly.GetManifestResourceStream("AMDFamily17.bin")){
            if(stream==null){Status="Missing sensor module";return;}
            byte[] data=new BinaryReader(stream).ReadBytes((int)stream.Length);
            int bytes;
            if(!DeviceIoControl(device,Device|(0x821<<2),data,data.Length,null,0,out bytes,IntPtr.Zero)){
                Status="Sensor module unavailable ("+Marshal.GetLastWin32Error()+")";return;
            }
        }
        Status="Ryzen package";
        uint raw;
        if(Read(units,out raw))joules=Math.Pow(2,-(int)((raw>>8)&31));
    }
    bool Read(byte[] request,out uint value){
        int count;value=0;
        if(!DeviceIoControl(device,Device|(0x841<<2),request,40,output,8,out count,IntPtr.Zero)||count!=8)return false;
        value=BitConverter.ToUInt32(output,0);return true;
    }
    public static double DecodeTemp(uint raw){
        double t=(raw>>21)*0.125-(((raw&0x80000)!=0||(raw&0x30000)==0x30000)?49:0);
        return t>0 && t<125?t:double.NaN;
    }
    public static double AveragePower(uint first,uint last,double seconds,double unit){
        if(seconds<0.25||seconds>30||unit<=0)return double.NaN;
        double w=unchecked(last-first)*unit/seconds;
        return w>=0&&w<1000?w:double.NaN;
    }
    double Measure(int index,byte[] request){
        uint value;
        if(joules==0||!Read(request,out value)){times[index]=0;return double.NaN;}
        double now=Stopwatch.GetTimestamp()/(double)Stopwatch.Frequency;
        double w=times[index]==0?double.NaN:AveragePower(prior[index],value,now-times[index],joules);
        prior[index]=value;times[index]=now;return w;
    }
    public void Reset(){
        Array.Clear(times,0,times.Length);
        for(int i=0;i<Power.Length;i++)Power[i]=double.NaN;
        Temperature=Watts=double.NaN;
    }
    public void Sample(bool details){
        if(Status!="Ryzen package")return;
        uint raw;
        Temperature=Read(thermal,out raw)?DecodeTemp(raw):double.NaN;
        Watts=Measure(Power.Length,package);
        if(!details)return;
        IntPtr thread=GetCurrentThread();
        for(int i=0;i<Power.Length;i++){
            UIntPtr old=SetThreadAffinityMask(thread,new UIntPtr(1UL<<topology.Cores[i][0]));
            if(old==UIntPtr.Zero){Power[i]=double.NaN;continue;}
            try{Power[i]=Measure(i,core);}
            finally{SetThreadAffinityMask(thread,old);}
        }
    }
    public void Dispose(){if(device!=null)device.Dispose();}
}
