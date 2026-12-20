using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Windows.Forms;
using System.Linq;

class Grid : ListView {public Grid(){DoubleBuffered=true;}}
class Pulse : Form {
    static Color Hex(int n){return Color.FromArgb(255,n>>16,n>>8&255,n&255);}
    static readonly Color bg=Hex(0x0C1017),panel=Hex(0x151C26),line=Hex(0x283241),dim=Hex(0xA1B0C4),
        white=Hex(0xEEF4FF),mint=Hex(0x56E0BA),blue=Hex(0x77B4FF),purple=Hex(0xBC9AFF),gold=Hex(0xF5C475);
    readonly Sensors s=new Sensors();
    readonly Tasks tasks=new Tasks();
    readonly Timer timer=new Timer{Interval=2000};
    readonly Stopwatch watch=Stopwatch.StartNew();
    readonly Process self=Process.GetCurrentProcess();
    readonly Grid grid=new Grid();
    readonly TextBox search=new TextBox();
    readonly List<TaskRow> empty=new List<TaskRow>();
    List<TaskRow> rows=new List<TaskRow>(),visibleRows=new List<TaskRow>();
    ListViewItem[] cache=new ListViewItem[0];
    TaskRow Selection(){
        if(grid.SelectedIndices.Count==0)return null;
        int idx=grid.SelectedIndices[0];
        return idx>=0 && idx<visibleRows.Count?visibleRows[idx]:null;
    }
    readonly Ryzen chip;
    readonly CoreMonitor cores=new CoreMonitor();
    bool details,ramDetails;
    readonly RamMonitor ramStats=new RamMonitor();
    Button ramButton;
    int page;
    Button detailButton,nextPage;
    Button performance,processes,pause,interval,help,end;
    bool taskMode,paused,descending=true;
    int sort=2;
    double ownCpu,ownRam,priorCpu,priorTime;
    readonly List<double[]> history=new List<double[]>();
    readonly Dictionary<int,Font> fonts=new Dictionary<int,Font>();
    Font Face(int size,bool bold=false){
        Font f;int key=bold?-size:size;
        if(!fonts.TryGetValue(key,out f))fonts[key]=f=new Font(bold?"Segoe UI Semibold":"Segoe UI",size,FontStyle.Regular,GraphicsUnit.Pixel);
        return f;
    }
    Button ActionButton(string name,int width,Action run){
        Button b=new Button{Text=name,FlatStyle=FlatStyle.Flat,Width=width,Height=34,ForeColor=white,BackColor=panel,Font=Face(14,true),Cursor=Cursors.Hand};
        b.FlatAppearance.BorderSize=0;
        b.FlatAppearance.MouseOverBackColor=line;
        b.Click+=delegate{run();};
        Controls.Add(b);return b;
    }
    Pulse(bool showTasks,bool showDetails,bool showRam){
        chip=new Ryzen(s.CpuName,cores);
        Text="Pulse  •  Better Task Manager"; Font=Face(14);BackColor=bg;ForeColor=white;
        DoubleBuffered=true;ResizeRedraw=true;StartPosition=FormStartPosition.CenterScreen;
        MinimumSize=new Size(880,650);ClientSize=new Size(1040,712);
        performance=ActionButton("Performance",126,()=>Switch(false));
        processes=ActionButton("Tasks",80,()=>Switch(true));
        detailButton=ActionButton("CPU details  ›",128,()=>Switch(false,!details));
        detailButton.ForeColor=mint;
        ramButton=ActionButton("RAM details",100,()=>Switch(false,false,!ramDetails));
        ramButton.ForeColor=purple;
        nextPage=ActionButton("Next  ›",84,()=>{page=(page+1)%((cores.Cores.Count+7)/8);Invalidate();});
        help=ActionButton("Sensor guide",116,Guide);
        pause=ActionButton("Pause",80,()=>{
            paused=!paused;pause.Text=paused?"Resume":"Pause";
            if(!paused){Reset();Sample();}else timer.Stop();
            Invalidate();
        });
        interval=ActionButton("2 sec",72,()=>{
            timer.Interval=timer.Interval==2000?5000:timer.Interval==5000?1000:2000;
            interval.Text=timer.Interval/1000+" sec";Invalidate();
        });
        end=ActionButton("End task",100,EndTask);end.ForeColor=Hex(0xFF9898);
        search.BackColor=panel;search.ForeColor=white;search.BorderStyle=BorderStyle.FixedSingle;search.Font=Face(17);
        search.TextChanged+=delegate{RenderRows();};Controls.Add(search);
        grid.VirtualMode=true;
        grid.RetrieveVirtualItem+=(o,e)=>{
            int i=e.ItemIndex;
            if(i<0||i>=cache.Length){e.Item=new ListViewItem(new string[7]);return;}
            if(cache[i]==null){
                TaskRow r=visibleRows[i];
                cache[i]=new ListViewItem(new[]{r.Name,r.Id.ToString(),r.Cpu<0?"—":r.Cpu.ToString("0.0")+"%",(r.Bytes/1048576d).ToString("N1"),Value(r.RamPercent(s.RamMax),"%","0.00"),r.Rate<0?"—":r.Rate.ToString("0.00"),r.Threads.ToString()});
            }
            e.Item=cache[i];
        };
        grid.View=View.Details;grid.FullRowSelect=true;grid.MultiSelect=false;grid.HideSelection=false;
        grid.BackColor=panel;grid.ForeColor=white;grid.Font=Face(16);grid.BorderStyle=BorderStyle.None;
        grid.OwnerDraw=true;
        grid.DrawColumnHeader+=(o,e)=>{
            Fill(e.Graphics,line,e.Bounds.X,e.Bounds.Y,e.Bounds.Width,e.Bounds.Height);
            LabelAt(e.Graphics,e.Header.Text+(e.ColumnIndex==sort?(descending?"  ▼":"  ▲"):""),e.Bounds.X+6,e.Bounds.Y+3,14,white,e.Bounds.Width-12,e.ColumnIndex!=0,true);
        };
        grid.DrawItem+=(o,e)=>e.DrawDefault=true;
        grid.DrawSubItem+=(o,e)=>e.DrawDefault=true;
        string[] titles={"Process","PID","CPU","RAM (MiB)","RAM %","I/O (MiB/s)","Threads"};
        for(int i=0;i<titles.Length;i++)grid.Columns.Add(titles[i],new[]{280,85,90,118,92,122,98}[i],i==0?HorizontalAlignment.Left:HorizontalAlignment.Right);
        grid.ColumnClick+=(o,e)=>{descending=sort==e.Column?!descending:e.Column!=0;sort=e.Column;RenderRows();grid.Invalidate(true);};
        grid.SelectedIndexChanged+=delegate{end.Enabled=grid.SelectedIndices.Count>0;};
        Controls.Add(grid);
        timer.Tick+=delegate{Sample();};
        Resize+=delegate{Arrange();if(WindowState==FormWindowState.Minimized)timer.Stop();else if(!paused && !timer.Enabled){Reset();Sample();}};
        Shown+=delegate{Switch(showTasks,showDetails,showRam);};
        FormClosed+=delegate{timer.Dispose();chip.Dispose();s.Close();tasks.Dispose();self.Dispose();foreach(var f in fonts.Values)f.Dispose();};
        Arrange();
    }
    void Arrange(){
        int w=ClientSize.Width;
        int tabWidth=Math.Max(90,Math.Min(112,(w-680)/2));
        detailButton.SetBounds(366,17,tabWidth,34);
        ramButton.SetBounds(370+tabWidth,17,tabWidth,34);nextPage.Location=new Point(w-108,85);
        performance.Location=new Point(152,17);processes.Location=new Point(282,17);
        help.Location=new Point(w-306,17);interval.Location=new Point(w-182,17);pause.Location=new Point(w-102,17);
        search.SetBounds(115,86,220,28);end.Location=new Point(w-124,82);
        grid.SetBounds(24,128,w-48,Math.Max(60,ClientSize.Height-218));
        grid.Columns[0].Width=Math.Max(200,w-680);
    }
    void Reset(){ramStats.Reset();cores.Reset();chip.Reset();history.Clear();tasks.Dispose();priorCpu=self.TotalProcessorTime.TotalSeconds;priorTime=watch.Elapsed.TotalSeconds;s.Read();}
    void Switch(bool active,bool expanded=false,bool memory=false){
        ramDetails=memory && !active && !expanded;
        ramStats.Reset();
        ramButton.Visible=!active;
        ramButton.Text=ramDetails?"‹  Overview":"RAM details";
        details=expanded && !active;
        cores.Reset();chip.Reset();page=0;
        detailButton.Visible=!active;
        detailButton.Text=details?"‹  Overview":"CPU details";
        nextPage.Visible=details && cores.Cores.Count>8;
        taskMode=active;
        grid.Visible=end.Visible=search.Visible=active;
        performance.ForeColor=active?dim:mint;processes.ForeColor=active?mint:dim;
        performance.BackColor=active?bg:line;processes.BackColor=active?line:bg;
        if(!active)tasks.Dispose();
        if(paused && active && rows.Count==0){rows=tasks.Read();RenderRows();}
        if(!paused)Sample();
        Invalidate();
    }
    void Sample(){
        if(WindowState==FormWindowState.Minimized)return;
        s.Read();
        double now=watch.Elapsed.TotalSeconds;
        if(details)cores.Read(now);
        if(ramDetails)ramStats.Read(now);
        if(!taskMode && !ramDetails)chip.Sample(details);
        history.Add(new[]{now,s.Cpu,s.Gpu,100*s.Ram/s.RamMax,100*s.Vram/s.VramMax});
        history.RemoveAll(h=>now-h[0]>60);
        if(taskMode){
            try{rows=tasks.Read();}catch(InvalidOperationException){rows=empty;}
            RenderRows();
        }
        self.Refresh();ownRam=self.WorkingSet64/1048576d;
        double used=self.TotalProcessorTime.TotalSeconds;
        if(now-priorTime>=5){ownCpu=(used-priorCpu)*100/(now-priorTime)/Environment.ProcessorCount;priorCpu=used;priorTime=now;}
        if(!timer.Enabled)timer.Start();
        Invalidate();
    }
    void RenderRows(){
        if(!taskMode)return;
        string q=search.Text.Trim();
        var result=rows.Where(r=>q.Length==0||r.Name.IndexOf(q,StringComparison.OrdinalIgnoreCase)>=0||r.Id.ToString().Contains(q)).ToList();
        result.Sort((a,b)=>{
            int n=sort==0?StringComparer.OrdinalIgnoreCase.Compare(a.Name,b.Name):sort==1?a.Id.CompareTo(b.Id):sort==2?a.Cpu.CompareTo(b.Cpu):sort==3||sort==4?a.Bytes.CompareTo(b.Bytes):sort==5?a.Rate.CompareTo(b.Rate):a.Threads.CompareTo(b.Threads);
            return n==0?a.Id.CompareTo(b.Id):descending?-n:n;
        });
        var selected=Selection();
        grid.BeginUpdate();
        grid.SelectedIndices.Clear();
        visibleRows=result;
        cache=new ListViewItem[result.Count];
        if(grid.VirtualListSize!=result.Count)grid.VirtualListSize=result.Count;
        if(selected!=null){
            int index=result.FindIndex(r=>r.Id==selected.Id&&r.Start==selected.Start);
            if(index>=0){grid.SelectedIndices.Add(index);grid.Items[index].Focused=true;}
        }
        grid.EndUpdate();grid.Invalidate();end.Enabled=Selection()!=null;Invalidate();
    }
    void EndTask(){
        TaskRow r=Selection();
        if(r==null)return;
        if(r.Id<=4||r.Id==self.Id||r.Start==0){MessageBox.Show(this,"This task is protected.");return;}
        if(MessageBox.Show(this,"Force close "+r.Name+" (PID "+r.Id+")? Unsaved work may be lost.","End task",MessageBoxButtons.YesNo,MessageBoxIcon.Warning,MessageBoxDefaultButton.Button2)!=DialogResult.Yes)return;
        try{
            using(var target=Process.GetProcessById(r.Id)){
                var handle=target.Handle;
                if(target.StartTime.ToFileTimeUtc()!=r.Start)throw new InvalidOperationException("The selected process has exited.");
                target.Kill();
            }
        }catch(Exception e){MessageBox.Show(this,e.Message,"Could not end task");}
    }
    void Guide(){
        MessageBox.Show(this,"CPU load is the share of processor time spent working across all logical processors.\n\nCPU details groups logical processors by physical core. Each chart shows busy time over 60 seconds. Core load averages its logical processors. Sampling stops when you leave details.\n\nThe Ryzen 3800X reports a shared package temperature. Watts are calculated from energy consumed over each interval. Both threads share core power. Core watts exclude other parts of the CPU.\n\nCPU sensor status: "+chip.Status+". If access is denied, restart Pulse as administrator. Dashes indicate missing or warming sensors.\n\nGPU load shows how often the first NVIDIA GPU was executing work. Temperature, board power, graphics clock and fan speed come from its driver. Fan % is the requested speed.\n\nWatts measure power at the component, excluding other parts and power supply losses. Neither reading represents wall power.\n\nRAM details shows physical memory and system commit. Windows can reuse standby pages. Modified pages need a write before reuse. Committed memory is the amount Windows has promised against its limit. Page-ins include mapped files and game assets. A spike alone does not prove a RAM shortage.\n\nRAM % is the process working set divided by total usable physical memory. VRAM is memory on the graphics card. A process working set can include shared pages. I/O includes file, device and network reads and writes.\n\nPulse CPU averages roughly five seconds across the whole machine. Its RAM figure is the working set. Both exclude external sensor apps. Click the seconds button to cycle 1, 2 and 5 seconds.","Pulse  •  Sensor guide");
    }
    void LabelAt(Graphics g,string text,int x,int y,int size,Color color,int width=500,bool right=false,bool bold=false){
        TextRenderer.DrawText(g,text,Face(size,bold),new Rectangle(x,y,Math.Max(1,width),size+12),color,TextFormatFlags.NoPadding|TextFormatFlags.SingleLine|TextFormatFlags.EndEllipsis|TextFormatFlags.NoPrefix|(right?TextFormatFlags.Right:TextFormatFlags.Left));
    }
    static string Value(double n,string unit,string format="0"){return double.IsNaN(n)?"—":n.ToString(format)+unit;}
    static void Fill(Graphics g,Color c,int x,int y,int w,int h){using(var b=new SolidBrush(c))g.FillRectangle(b,x,y,w,h);}
    void Card(Graphics g,int x,int y,int w,int h){
        using(var path=new GraphicsPath()){
            path.AddArc(x,y,22,22,180,90);path.AddArc(x+w-22,y,22,22,270,90);path.AddArc(x+w-22,y+h-22,22,22,0,90);path.AddArc(x,y+h-22,22,22,90,90);path.CloseFigure();
            using(var brush=new SolidBrush(panel))g.FillPath(brush,path);
        }
    }
    void Plot(Graphics g,int x,int y,int w,int h,int index,Color accent,List<double[]> series=null){
        if(series==null)series=history;
        for(int i=0;i<=4;i++)Fill(g,line,x,y+i*h/4,w,1);
        for(int i=0;i<=6;i++)Fill(g,line,x+i*w/6,y,1,h);
        if(series.Count==0)return;
        double now=series.Last()[0];var pts=new List<PointF>();
        foreach(var a in series){
            if(double.IsNaN(a[index])){pts.Clear();continue;}
            pts.Add(new PointF(x+w*(float)(1-(now-a[0])/60),y+h*(float)(1-a[index]/100)));
        }
        if(pts.Count==0)return;
        PointF p=pts.Last();
        if(pts.Count>1){
            var area=new List<PointF>(pts){new PointF(p.X,y+h),new PointF(pts[0].X,y+h)};
            using(var b=new LinearGradientBrush(new Rectangle(x,y,w,h+1),Color.FromArgb(100,accent),Color.FromArgb(14,accent),90f))g.FillPolygon(b,area.ToArray());
            using(var pen=new Pen(accent,2))g.DrawLines(pen,pts.ToArray());
        }
        using(var b=new SolidBrush(accent))g.FillEllipse(b,p.X-3,p.Y-3,6,6);
    }
    void Processor(Graphics g,int x,int y,int w,int h,bool cpu){
        Color c=cpu?mint:blue;
        Card(g,x,y,w,h);
        LabelAt(g,cpu?"CPU":"GPU",x+20,y+14,21,c,65,false,true);
        LabelAt(g,cpu?s.CpuName:s.GpuName,x+82,y+20,14,dim,w-102,true);
        int part=(w-40)/3;
        for(int i=0;i<3;i++){
            int left=x+20+i*part;
            LabelAt(g,new[]{"Load","Temperature","Power"}[i],left,y+58,14,dim);
            string value=i==0?Value(cpu?s.Cpu:s.Gpu,"%"):i==1?Value(cpu?chip.Temperature:s.GTemp," °C"):Value(cpu?chip.Watts:s.GWatts," W","0.0");
            LabelAt(g,value,left,y+76,w<450?24:28,i==0?c:white,part,false,true);
        }
        Plot(g,x+21,y+132,w-42,h-205,cpu?1:2,c);
        LabelAt(g,"60 sec ago",x+20,y+h-68,12,dim);
        LabelAt(g,"Load   •   0–100%",x+20,y+h-68,12,dim,w-40,true);
        LabelAt(g,cpu?(chip.Status=="Ryzen package"?cores.Cores.Count+" cores   ·   "+cores.Count+" threads   ·   CPU package":chip.Status):"Clock  "+Value(s.Clock," MHz")+"       Fan  "+Value(s.Fan,"%"),x+20,y+h-37,14,dim,w-40);
    }
    void Memory(Graphics g,int x,int y,int w,int h,bool ram){
        Card(g,x,y,w,h); Color c=ram?purple:gold;
        double used=ram?s.Ram:s.Vram,max=ram?s.RamMax:s.VramMax;
        LabelAt(g,ram?"RAM":"VRAM",x+20,y+14,18,c,80,false,true);
        LabelAt(g,Value(100*used/max,"%"),x+20,y+42,30,white,130,false,true);
        LabelAt(g,Value(used,"","0.0")+" / "+Value(max," GiB","0.0"),x+20,y+h-36,14,dim,165);
        Plot(g,x+180,y+24,w-202,h-48,ram?3:4,c);
    }
    static string SizeText(double gib){
        return gib>0 && gib<1 ? Value(gib*1024," MiB") : Value(gib," GiB","0.00");
    }
    void MemoryTrend(Graphics g,int x,int y,int w,int h,bool available){
        var m=ramStats;
        Color accent=available?mint:blue;
        Card(g,x,y,w,h);
        LabelAt(g,available?"Available":"Cached",x+17,y+10,17,accent,130,false,true);
        LabelAt(g,SizeText(available?m.Available:m.Cached),x+140,y+6,21,white,w-157,true,true);
        Plot(g,x+18,y+47,w-36,h-85,available?1:2,accent,m.History);
        LabelAt(g,available?"Standby + free   ·   Low  "+SizeText(m.MinAvailable):"Standby + modified   ·   Includes reusable data",x+17,y+h-30,13,dim,w-30);
    }
    void DrawRam(Graphics g,int w,int h){
        var m=ramStats;
        LabelAt(g,"RAM details",24,86,23,white,200,false,true);
        LabelAt(g,SizeText(m.Total)+" usable   /   Last 60 seconds",230,94,14,dim,w-254,true);
        int width=w-48,bar=width-36;
        Card(g,24,132,width,144);
        LabelAt(g,"Physical memory",42,144,16,white,220,false,true);
        LabelAt(g,"Standby memory is ready for reuse",280,146,14,dim,w-322,true);
        double[] parts={m.Active,m.Modified,m.Standby,m.Free};
        Color[] colors={purple,gold,blue,mint};
        string[] labels={"In use","Modified","Standby","Free + zeroed"};
        int offset=0;
        double sum=0;
        Fill(g,line,42,177,bar,17);
        for(int i=0;i<4;i++){
            int left=42+i*bar/4;
            if(m.Total>0 && !double.IsNaN(parts[i])){
                sum+=parts[i];
                int edge=(int)Math.Round(bar*sum/m.Total);
                if(edge>offset)Fill(g,colors[i],42+offset,177,edge-offset,17);
                offset=edge;
            }
            Fill(g,colors[i],left,214,8,8);
            LabelAt(g,labels[i],left+15,207,14,dim,bar/4-16);
            LabelAt(g,SizeText(parts[i]),left,228,20,white,bar/4-4,false,true);
        }
        int half=(w-62)/2,trend=h-486;
        MemoryTrend(g,24,290,half,trend,true);
        MemoryTrend(g,38+half,290,half,trend,false);
        int y=h-182;
        Card(g,24,y,width,84);
        int middle=w/2;
        Fill(g,line,middle,y+15,1,54);
        LabelAt(g,"Committed / limit",42,y+10,14,dim);
        LabelAt(g,Value(m.Commit,"","0.0")+" / "+Value(m.Limit," GiB","0.0"),42,y+34,20,white,half-120,false,true);
        LabelAt(g,Value(100*m.Commit/m.Limit,"%"),middle-105,y+34,20,purple,85,true,true);
        LabelAt(g,"Pages read from storage",middle+20,y+10,14,dim);
        LabelAt(g,Value(m.PagesIn," pages/s","N0"),middle+20,y+34,20,white,half-30,false,true);
        string hint=paused?"Paused   ·   Resume to collect RAM details.":m.History.Count==0?"Memory counters unavailable.":"Watch for low available RAM and sustained page reads together. Games can also read pages when loading assets.";
        LabelAt(g,hint,24,h-84,14,dim,width);
    }
    void DrawCores(Graphics g,int w,int h){
        LabelAt(g,"CPU details",24,84,23,white,165,false,true);
        LabelAt(g,"Package    "+Value(chip.Temperature," °C","0.0")+"     /     "+Value(chip.Watts," W","0.0"),190,90,16,dim,w-410);
        LabelAt(g,Value(s.Cpu,"%")+" total",w-230,88,17,mint,116,true,true);
        if(cores.Cores.Count==0){LabelAt(g,"Processor topology unavailable",24,150,16,dim);return;}
        int cw=(w-84)/4,ch=(h-232)/2;
        double[] latest=cores.History.LastOrDefault();
        for(int i=0;i<8 && page*8+i<cores.Cores.Count;i++){
            int id=page*8+i,x=24+(i%4)*(cw+12),y=132+(i/4)*(ch+12);
            int[] group=cores.Cores[id];
            Card(g,x,y,cw,ch);
            LabelAt(g,"Core "+id,x+14,y+10,17,white,95,false,true);
            double average=latest==null?double.NaN:group.Average(k=>latest[k+1]);
            LabelAt(g,Value(average,"%","0.0"),x+100,y+10,17,mint,cw-114,true,true);
            LabelAt(g,Value(chip.Power[id]," W","0.00"),x+14,y+33,14,gold,cw-28,false,true);
            int slot=(ch-70)/group.Length;
            for(int j=0;j<group.Length;j++){
                int k=group[j],top=y+60+j*slot;
                Color c=j==0?mint:blue;
                LabelAt(g,"Thread "+k,x+14,top,13,dim,100);
                LabelAt(g,latest==null?"—":Value(latest[k+1],"%","0.0"),x+110,top,13,c,cw-124,true,true);
                if(slot>38)Plot(g,x+15,top+24,cw-30,slot-30,k+1,c,cores.History);
            }
        }
        string msg=paused?"Sampling paused":latest==null?"Waiting for the next sample…":"60 seconds   ·   Each thread shows 0–100% busy time";
        LabelAt(g,msg,24,h-80,14,dim,w-240);
        LabelAt(g,cores.Cores.Count+" cores   /   "+cores.Count+" threads",w-225,h-80,14,dim,201,true);
    }
    protected override void OnPaint(PaintEventArgs e){
        Graphics g=e.Graphics;g.SmoothingMode=SmoothingMode.AntiAlias;
        int w=ClientSize.Width,h=ClientSize.Height;
        using(var p=new Pen(mint,3))g.DrawLines(p,new[]{new Point(24,35),new Point(32,35),new Point(37,23),new Point(44,45),new Point(49,35),new Point(57,35)});
        LabelAt(g,"Pulse",66,15,24,white,80,false,true);
        Fill(g,line,0,67,w,1);
        if(ramDetails)DrawRam(g,w,h);
        else if(details)DrawCores(g,w,h);
        else if(!taskMode){
            LabelAt(g,"System overview",24,86,23,white,300,false,true);
            LabelAt(g,"Last 60 seconds   /   "+interval.Text+" refresh",330,95,14,dim,w-354,true);
            int half=(w-64)/2,small=Math.Max(122,(h-200)/4),large=h-199-small;
            Processor(g,24,136,half,large,true);Processor(g,40+half,136,half,large,false);
            Memory(g,24,152+large,half,small,true);Memory(g,40+half,152+large,half,small,false);
        }else{
            LabelAt(g,"Filter tasks",24,89,15,dim,90);
            LabelAt(g,rows.Count==0?"Query failed":grid.Items.Count+" of "+rows.Count+" processes",352,89,14,dim,210);
            LabelAt(g,"RAM % uses total physical memory. Shared pages can count toward several processes.",24,h-80,14,dim,w-48);
        }
        Fill(g,line,0,h-46,w,1);
        LabelAt(g,paused?"●   Paused":"●   Live",24,h-33,14,paused?gold:mint,110,false,true);
        LabelAt(g,"Pulse impact      CPU  "+(watch.Elapsed.TotalSeconds<5?"…":ownCpu.ToString("0.00")+"%")+"       RAM  "+ownRam.ToString("0.0")+" MiB",140,h-33,14,dim,w-164,true);
    }
    [STAThread] static void Main(string[] args){
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);
        Application.Run(new Pulse(args.Contains("--tasks"),args.Contains("--cores"),args.Contains("--ram")));
    }
}




