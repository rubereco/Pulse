using System;
using System.Linq;
using System.Diagnostics;
using System.Threading;
using System.Text;
class Test{
    static void Check(bool ok,string key){if(!ok)throw new Exception(key);}
    static void Main(){
        Sensors s=new Sensors();s.Read();
        var ram=new RamMonitor();ram.Read(0);
        using(var t=new Tasks()){
            var cores=new CoreMonitor();cores.Read(0);t.Read();Thread.Sleep(1100);s.Read();
            var list=t.Read();
            ram.Read(1.1);
            Console.WriteLine("GiB total {0:F3}, active {1:F3}, modified {2:F3}, standby {3:F3}, free {4:F3}, available {5:F3}, cached {6:F3}, commit {7:F3}/{8:F3}, pages in/s {9:F1}",ram.Total,ram.Active,ram.Modified,ram.Standby,ram.Free,ram.Available,ram.Cached,ram.Commit,ram.Limit,ram.PagesIn);
            Check(Math.Abs(ram.Total-s.RamMax)<0.01 && ram.Active>=0 && ram.Free>=0 && ram.Standby>=0 && ram.Modified>=0,"memory lists");
            Check(Math.Abs(ram.Total-ram.Active-ram.Modified-ram.Standby-ram.Free)<1e-6 && ram.Available==ram.Free+ram.Standby && ram.Cached==ram.Modified+ram.Standby,"RAM accounting");
            Check(ram.Commit>0&&ram.Limit>=ram.Commit&&ram.PagesIn>=0&&ram.MinAvailable<=ram.Available,"commit and page reads");
            ram.Read(62);Check(ram.History.Count==1,"rolling window");
            ram.Reset();Check(ram.History.Count==0&&double.IsNaN(ram.PagesIn),"RAM reset");
            var p=Process.GetCurrentProcess();
            var r=list.Find(x=>x.Id==p.Id);
            Console.WriteLine("{0} processes. Self {1} {2} vs {3}",list.Count,r.Name,r.Bytes,p.WorkingSet64);
            Console.WriteLine("{0} {1}% RAM {2}/{3} GPU {4} {5}% {6} W {7} C VRAM {8}/{9}",s.CpuName,s.Cpu,s.Ram,s.RamMax,s.GpuName,s.Gpu,s.GWatts,s.GTemp,s.Vram,s.VramMax);
            Check(r.Start==p.StartTime.ToFileTimeUtc()&&r.Cpu>=0&&r.Bytes>0,"process counters");
            Check(s.Cpu>=0&&s.Cpu<=100&&s.Ram>0,"system counters");
            Check(r.RamPercent(s.RamMax)>0 && new TaskRow{Bytes=1073741824}.RamPercent(4)==25,"RAM percent");
            cores.Read(1.1);
            Console.WriteLine("{0} cores, {1} logical processors",cores.Cores.Count,cores.Count);
            Check(cores.Cores.SelectMany(x=>x).Distinct().Count()==cores.Count,"topology");
            Check(cores.History.Single().Skip(1).All(x=>x>=0&&x<=100),"loads");
            foreach(var group in cores.Cores)Console.WriteLine(string.Join("  ",group.Select(i=>"LP "+i+" = "+cores.History[0][i+1].ToString("0.0")+"%")));
            Check(Ryzen.DecodeTemp(400u<<21)==50 && Ryzen.DecodeTemp((800u<<21)|0x80000)==51,"temperature");
            Check(Ryzen.AveragePower(uint.MaxValue-9,10,2,0.5)==5,"energy wrap");
            using(var chip=new Ryzen(s.CpuName,cores)){
                chip.Sample(true);Thread.Sleep(1200);chip.Sample(true);
                Console.WriteLine("{0} {1} C {2} W. Cores (W) {3}",chip.Status,chip.Temperature,chip.Watts,string.Join(", ",chip.Power.Select(x=>x.ToString("0.00"))));
            }
            cores.Reset();Check(cores.History.Count==0,"reset");
        }
        s.Close();Console.WriteLine("Passed");
    }
}


